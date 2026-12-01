#include "tsl/display/BleachBypass.h"
#include "tsl/display/Sepia.h"
#include "tsl/math/curlNoise.h"
#include "tsl/math/voronoiNoise.h"
#include "nodes/core/StackNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include <iostream>
#include <stdexcept>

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
    static JSValue vector(const char* type, const Args& args) {
        return nativeTSLBaseBinding(type).call({}, args);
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
                                "rawInputs", "shaderNode"}) {
            if (!value.hasOwn(key)) continue;
            const auto field = value.get(key);
            if (!field.isUndefined()) result[key] = graph(field);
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
        const std::pair<const char*, JSValue(*)()> addonModules[] = {
            {"curlNoise", nativeCurlNoiseModule}, {"voronoiNoise", nativeVoronoiNoiseModule},
            {"Sepia", nativeSepiaModule}, {"BleachBypass", nativeBleachBypassModule}
        };
        for (const auto& [moduleName, load] : addonModules) {
            try {
                const auto module = load();
                Array keys;
                for (const auto& name : module.ownPropertyNames()) {
                    keys.emplace_back(name);
                    shaders.push_back({moduleName, name, module.get(name).get("shaderNode")});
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
                    : name == "hash2d" || name == "voronoi2d" ? vector("vec2", {0.125, 0.25})
                    : vector("vec3", {0.125, 0.25, 0.5});
                invoke(inputs, "push")({input});
                if (name == "voronoi2d" || name == "voronoi3d")
                    invoke(inputs, "push")({vector("float", {1.5})});
                const auto callback = shader.get("jsFunc");
                const auto source = invoke(callback, "toString")().string();
                const auto layout = shader.get("layout");
                for (; trial < (name == "bleach" ? 2u : 1u); ++trial) {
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
        return Object{{"modules", modules}, {"rows", rows}};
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
