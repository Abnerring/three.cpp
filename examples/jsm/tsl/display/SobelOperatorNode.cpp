#include "tsl/display/SobelOperatorNode.h"

#include "math/Vector2.h"
#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformNode.h"
#include "nodes/core/constants.h"
#include "nodes/display/ColorAdjustment.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"

#include <array>

namespace {
using namespace TSLFunctionRuntime;

JSValue updateBefore(const JSValue& self, const Args&, const Args&) {
    const auto map = self.get("textureNode").get("value");
    const auto set = invoke(self.get("_invSize").get("value"), "set");
    const auto x = 1.0 / map.get("image").get("width").toNumber();
    const auto y = 1.0 / map.get("image").get("height").toNumber();
    set({x, y});
    return {};
}

JSValue sobelBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto texel = captures[1].get("_invSize");
    const auto& texture = captures[2];
    const auto& uv = captures[3];

    const auto mat3 = imports.get("mat3");
    const auto gx = mat3.call({}, {-1, -2, -1, 0, 0, 0, 1, 2, 1});
    const auto gy = mat3.call({}, {-1, 0, 1, -2, 0, 2, -1, 0, 1});

    std::array<std::array<JSValue, 3>, 3> samples;
    for (int x = 0; x < 3; ++x) {
        for (int y = 0; y < 3; ++y) {
            const auto offset = imports.get("vec2").call({}, {x - 1, y - 1});
            const auto sampleUV = invoke(uv, "add")({invoke(texel, "mul")({offset})});
            const auto rgb = invoke(texture, "sample")({sampleUV}).get("xyz");
            samples[x][y] = imports.get("luminance").call({}, {rgb});
        }
    }

    // The two kernels share the nine samples. Accumulate each row as in the upstream add() call.
    const auto gradient = [&](const JSValue& kernel) {
        constexpr std::array indices{"0", "1", "2"};
        Args terms;
        terms.reserve(9);
        for (int y = 0; y < 3; ++y) {
            for (int x = 0; x < 3; ++x) {
                const auto weight = kernel.get(indices[x]).get(indices[y]);
                terms.push_back(invoke(weight, "mul")({samples[x][y]}));
            }
        }
        return imports.get("add").call({}, terms);
    };
    const auto valueGx = gradient(gx);
    const auto valueGy = gradient(gy);
    const auto xSquared = invoke(valueGx, "mul")({valueGx});
    const auto sum = invoke(xSquared, "add")({invoke(valueGy, "mul")({valueGy})});
    const auto magnitude = invoke(sum, "sqrt")();
    const auto rgb = imports.get("vec3").call({}, {magnitude});
    return imports.get("vec4").call({}, {rgb, 1});
}

JSValue setup(const JSValue& self, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto texture = self.get("textureNode");
    const auto customUV = texture.get("uvNode");
    const auto uv = customUV.toBoolean() ? customUV : imports.get("uv").call();
    const auto body = JSValue::function(sobelBody, {imports, self, texture, uv}, "", 0);
    return imports.get("Fn").call({}, {body}).call();
}
}

JSValue nativeSobelOperatorNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SobelOperatorNode module");

    auto imports = JSValue::object(nullptr);
    for (auto name : {"Fn", "vec2", "vec3", "vec4", "mat3", "add"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "luminance", nativeColorAdjustmentBinding("luminance"));
    own(imports, "uv", nativeUVBinding("uv"));

    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({"vec4"}, target);
        self.set("textureNode", arg(args, 0));
        self.set("updateBeforeType", captures[1].get("FRAME"));
        self.set("_invSize", captures[2].call({}, {captures[3].construct()}));
        return self;
    }, {home, nativeNodeConstantsBinding("NodeUpdateType"), nativeUniformFactory(), nativeVector2Constructor()},
        "SobelOperatorNode", 1);
    home.set("ctor", ctor);
    const auto base = nativeNodeConstructor();
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
        return "SobelOperatorNode";
    }, {}, "get type", 0);
    ctor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(updateBefore, {}, "updateBefore", 0);
    proto.defineProperty("updateBefore", method);
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    proto.defineProperty("setup", method);

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "sobel", JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        return captures[0].construct({captures[1].call({}, {arg(args, 0)})});
    }, {ctor, nativeRTTNodeBinding("convertToTexture")}, "sobel", 1));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeSobelOperatorNodeBinding(const std::string& name) { return nativeSobelOperatorNodeModule().get(name); }
JSValue nativeSobelOperatorNodeConstructor() { return nativeSobelOperatorNodeBinding("default"); }
