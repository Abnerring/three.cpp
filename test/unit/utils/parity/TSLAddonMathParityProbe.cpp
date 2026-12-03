#include "tsl/display/BleachBypass.h"
#include "tsl/display/Sepia.h"
#include "tsl/math/curlNoise.h"
#include "tsl/math/Bayer.h"
#include "tsl/math/voronoiNoise.h"
#include "tsl/utils/SpecularHelpers.h"
#include "nodes/core/StackNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace TSLFunctionRuntime;
using Array = JsonValue::Array;
using Object = JsonValue::Object;

struct StackScope {
    JSValue previous = nativeGetCurrentStack();
    JSValue current = nativeStackNodeConstructor().construct();
    StackScope() { nativeSetCurrentStack(current); }
    ~StackScope() { nativeSetCurrentStack(previous); }
};

class Probe {
    struct Shader {
        const char* module;
        std::string name;
        JSValue node;
    };
    std::vector<Shader> shaders;
    Args visited;
    Array objects;
    bool expandSpecular = false;
    static JSValue vector(const char* type, const Args& args) {
        return nativeTSLBaseBinding(type).call({}, args);
    }

    static JSValue specularInputs(const std::string& name, const JSValue& layout) {
        auto inputs = JSValue::array();
        if (name == "ggxReflectionSample") {
            for (const auto& node : Args{vector("vec3", {0, 0, 1}), vector("vec3", {.6, .8, 0}),
                     vector("float", {.25}), vector("float", {.875}), vector("vec3", {.1, .5, .9}),
                     vector("vec2", {.125, .625})})
                invoke(inputs, "push")({node});
        } else {
            const auto parameters = layout.get("inputs");
            for (unsigned i = 0; i < parameters.length(); ++i) {
                const auto type = parameters.get(JSValue(i)).get("type").string();
                Args values{.125 + .25 * i};
                if (type == "vec2" || type == "vec3") values.emplace_back(.375);
                if (type == "vec3") values.emplace_back(.625);
                invoke(inputs, "push")({vector(type.c_str(), values)});
            }
        }
        return inputs;
    }

    // Shared subexpressions occur throughout snoise. Serialize each object once.
    JsonValue graph(const JSValue& value) {
        if (value.isNull() || value.isUndefined()) return nullptr;
        if (!value.isObject()) return value.toJSON().value_or(JsonValue());
        for (const auto& shader : shaders) {
            if (value.strictEquals(shader.node)) return shader.name;
        }
        for (std::size_t i = 0; i < visited.size(); ++i) {
            if (value.strictEquals(visited[i])) return Object{{"ref", i}};
        }
        const auto index = visited.size();
        visited.push_back(value);
        objects.emplace_back();
        if (value.type() == JSValue::Type::Array) {
            Array result;
            for (unsigned i = 0; i < value.length(); ++i) result.push_back(graph(value.get(JSValue(i))));
            objects[index] = std::move(result);
        } else if (!value.get("isNode").toBoolean()) {
            Array components;
            for (const auto* key : {"x", "y", "z", "w"}) {
                const auto component = value.get(key);
                if (!component.isUndefined()) components.push_back(graph(component));
            }
            objects[index] = std::move(components);
        } else {
            objects[index] = nodeFields(value);
        }
        return Object{{"ref", index}};
    }

    Object nodeFields(const JSValue& value) {
        Object result;
        for (const auto* key : {"nodeType", "method", "op", "components", "convertTo", "readOnly", "node",
                                "nodes", "aNode", "bNode", "cNode", "targetNode", "sourceNode", "value",
                                "rawInputs", "shaderNode", "scope", "uvNode", "sampler", "condNode",
                                "ifNode", "elseNode"}) {
            if (!value.hasOwn(key)) continue;
            const auto field = value.get(key);
            if (!field.isUndefined()) result[key] = graph(field);
        }
        if (expandSpecular) {
            if (value.get("isStructNode").toBoolean()) {
                Array members;
                const auto layout = value.get("structTypeNode").get("membersLayout");
                for (unsigned i = 0; i < layout.length(); ++i) {
                    const auto member = layout.get(JSValue(i));
                    const auto name = member.get("name").string();
                    members.emplace_back(Array{name, member.get("type").string(),
                        member.get("atomic").toBoolean(), graph(value.get("values").get(name))});
                }
                result["members"] = std::move(members);
            }
            if (value.get("isShaderCallNodeInternal").toBoolean()) {
                const auto shader = value.get("shaderNode");
                if (std::none_of(shaders.begin(), shaders.end(), [&](const Shader& entry) {
                        return entry.node.sameValue(shader);
                    })) {
                    StackScope nested;
                    const auto output = shader.get("jsFunc").call({}, {value.get("rawInputs")});
                    result["body"] = Array{graph(output), graph(nested.current.get("nodes"))};
                }
            }
            const auto branch = value.get("ifNode");
            if (value.hasOwn("ifNode") && branch.isObject() && branch.get("jsFunc").isCallable()) {
                StackScope nested;
                branch.get("jsFunc").call({});
                result["branch"] = graph(nested.current.get("nodes"));
            }
        }
        if (!value.hasOwn("params")) return result;
        const auto params = value.get("params");
        if (params.length() == 2 && params.get("1").isCallable()) {
            const auto config = params.get("0");
            auto inputs = JSValue::object();
            const auto name = config.get("name").string();
            const auto index = name == "x" ? -1 : name == "y" ? 0 : 1;
            StackScope nested;
            inputs.set(name, vector("int", {index}));
            params.get("1").call({}, {inputs});
            result["loop"] = Array{graph(config.get("start")), graph(config.get("end")), name,
                graph(config.get("condition")), graph(nested.current.get("nodes"))};
        }
        return result;
    }

  public:
    JsonValue run() {
        Array modules;
        Object constants;
        const std::pair<const char*, JSValue(*)()> addonModules[] = {
            {"curlNoise", nativeCurlNoiseModule}, {"voronoiNoise", nativeVoronoiNoiseModule},
            {"Sepia", nativeSepiaModule}, {"BleachBypass", nativeBleachBypassModule}, {"Bayer", nativeBayerModule},
            {"SpecularHelpers", nativeSpecularHelpersModule}
        };
        for (const auto& [moduleName, load] : addonModules) {
            try {
                const auto module = load();
                Array keys;
                for (const auto& name : module.ownPropertyNames()) {
                    keys.emplace_back(name);
                    const auto value = module.get(name);
                    if (value.type() == JSValue::Type::Number) constants[name] = value.toNumber();
                    else shaders.push_back({moduleName, name, value.get("shaderNode")});
                }
                modules.emplace_back(keys);
            } catch (const std::exception& error) {
                throw std::runtime_error(std::string(moduleName) + " initialization: " + error.what());
            }
        }

        Array rows;
        for (const auto& [module, name, shader] : shaders) {
            const char* stage = "case setup";
            unsigned trial = 0;
            try {
                auto inputs = JSValue::array();
                const auto input = name == "permute" || name == "sepia" || name == "bleach"
                    ? vector("vec4", {0.125, 0.25, 0.5, 0.75})
                    : name == "bayer16" ? vector("vec2", {17.25, -4.75})
                    : name == "hash2d" || name == "voronoi2d" ? vector("vec2", {0.125, 0.25})
                    : vector("vec3", {0.125, 0.25, 0.5});
                invoke(inputs, "push")({input});
                if (name == "voronoi2d" || name == "voronoi3d")
                    invoke(inputs, "push")({vector("float", {1.5})});
                const auto callback = shader.get("jsFunc");
                const auto source = invoke(callback, "toString")().string();
                const auto layout = shader.get("layout");
                expandSpecular = std::string_view(module) == "SpecularHelpers";
                if (expandSpecular) inputs = specularInputs(name, layout);
                for (; trial < (name == "bleach" || name == "bayerDither" ? 2u : 1u); ++trial) {
                    stage = "trial setup";
                    if (trial) invoke(inputs, "push")({vector("float", {0.25})});
                    StackScope stack;
                    stage = "shader callback";
                    const auto output = callback.call({}, {inputs});
                    stage = "graph serialization";
                    auto encodedOutput = graph(output);
                    auto statements = graph(stack.current.get("nodes"));
                    rows.emplace_back(Object{{"name", name}, {"source", source},
                        {"layout", layout.toJSON().value_or(JsonValue())}, {"output", std::move(encodedOutput)},
                        {"statements", std::move(statements)}, {"objects", std::move(objects)}});
                    objects.clear();
                    visited.clear();
                }
            } catch (const std::exception& error) {
                throw std::runtime_error(std::string(module) + "." + name + " trial " +
                    std::to_string(trial) + " during " + stage + ": " + error.what());
            }
        }
        return Object{{"modules", modules}, {"constants", constants}, {"rows", rows}};
    }
};
}

int main() {
    try {
        std::cout << Probe().run().dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
