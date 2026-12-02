#include "tsl/display/RGBShiftNode.h"

#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue shiftBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& self = captures[1];
    const auto& texture = captures[2];
    const auto& uv = captures[3];
    const auto x = imports.get("cos").call({}, {self.get("angle")});
    const auto y = imports.get("sin").call({}, {self.get("angle")});
    const auto direction = imports.get("vec2").call({}, {x, y});
    const auto offset = invoke(direction, "mul")({self.get("amount")});
    const auto redUV = invoke(uv, "add")({offset});
    const auto red = invoke(texture, "sample")({redUV});
    const auto center = invoke(texture, "sample")({uv});
    const auto blueUV = invoke(uv, "sub")({offset});
    const auto blue = invoke(texture, "sample")({blueUV});
    return imports.get("vec4").call({}, {red.get("r"), center.get("g"), blue.get("b"), center.get("a")});
}

JSValue setup(const JSValue& self, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto texture = self.get("textureNode");
    const auto customUV = texture.get("uvNode");
    const auto uv = customUV.toBoolean() ? customUV : imports.get("uv").call();
    const auto body = JSValue::function(shiftBody, {imports, self, texture, uv}, "", 0);
    return imports.get("Fn").call({}, {body}).call();
}
}

JSValue nativeRGBShiftNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RGBShiftNode module");

    auto imports = JSValue::object(nullptr);
    for (auto name : {"Fn", "vec2", "vec4", "sin", "cos"}) own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));

    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({"vec4"}, target);
        const auto& nodeObject = captures[1];
        const auto amount = arg(args, 1), angle = arg(args, 2);
        self.set("textureNode", arg(args, 0));
        self.set("amount", nodeObject.call({}, {amount.isUndefined() ? JSValue(.005) : amount}));
        self.set("angle", nodeObject.call({}, {angle.isUndefined() ? JSValue(0.0) : angle}));
        return self;
    }, {home, nativeTSLBaseBinding("nodeObject")}, "RGBShiftNode", 1);
    home.set("ctor", ctor);
    const auto base = nativeNodeConstructor();
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
        return "RGBShiftNode";
    }, {}, "get type", 0);
    ctor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    proto.defineProperty("setup", method);

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "rgbShift", JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        const auto texture = captures[1].call({}, {arg(args, 0)});
        return captures[0].construct({texture, arg(args, 1), arg(args, 2)});
    }, {ctor, nativeRTTNodeBinding("convertToTexture")}, "rgbShift", 3));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeRGBShiftNodeBinding(const std::string& name) { return nativeRGBShiftNodeModule().get(name); }
JSValue nativeRGBShiftNodeConstructor() { return nativeRGBShiftNodeBinding("default"); }
