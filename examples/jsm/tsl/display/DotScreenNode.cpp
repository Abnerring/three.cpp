#include "tsl/display/DotScreenNode.h"

#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue patternBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& self = captures[1];
    const auto sine = imports.get("sin").call({}, {self.get("angle")});
    const auto cosine = imports.get("cos").call({}, {self.get("angle")});
    const auto tex = invoke(imports.get("uv").call(), "mul")({imports.get("screenSize")});
    const auto x = invoke(invoke(cosine, "mul")({tex.get("x")}), "sub")({invoke(sine, "mul")({tex.get("y")})});
    const auto y = invoke(invoke(sine, "mul")({tex.get("x")}), "add")({invoke(cosine, "mul")({tex.get("y")})});
    const auto point = invoke(imports.get("vec2").call({}, {x, y}), "mul")({self.get("scale")});
    const auto sinX = imports.get("sin").call({}, {point.get("x")});
    const auto waves = invoke(sinX, "mul")({imports.get("sin").call({}, {point.get("y")})});
    return invoke(waves, "mul")({4});
}

JSValue dotScreenBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& color = captures[1];
    const auto sum = imports.get("add").call({}, {color.get("r"), color.get("g"), color.get("b")});
    const auto average = invoke(sum, "div")({3});
    const auto intensity = invoke(invoke(average, "mul")({10}), "sub")({5});
    const auto dotted = invoke(intensity, "add")({captures[2].call()});
    const auto rgb = imports.get("vec3").call({}, {dotted});
    return imports.get("vec4").call({}, {rgb, color.get("a")});
}

JSValue setup(const JSValue& self, const Args&, const Args& captures) {
    // setup snapshots the input, while pattern reads angle and scale when its body runs.
    const auto& imports = captures[0];
    const auto input = self.get("inputNode");
    const auto fn = imports.get("Fn");
    const auto pattern = fn.call({}, {JSValue::function(patternBody, {imports, self}, "", 0)});
    const auto output = fn.call({}, {JSValue::function(dotScreenBody, {imports, input, pattern}, "", 0)});
    return output.call();
}
} // namespace

JSValue nativeDotScreenNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "DotScreenNode module");

    auto imports = JSValue::object(nullptr);
    for (auto name : {"nodeObject", "Fn", "vec2", "vec3", "sin", "cos", "add", "vec4"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "screenSize", nativeScreenNodeBinding("screenSize"));

    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({"vec4"}, target);
        const auto nodeObject = captures[1];
        const auto angle = arg(args, 1), scale = arg(args, 2);
        self.set("inputNode", arg(args, 0));
        self.set("angle", nodeObject.call({}, {angle.isUndefined() ? JSValue(1.57) : angle}));
        self.set("scale", nodeObject.call({}, {scale.isUndefined() ? JSValue(1) : scale}));
        return self;
    }, {home, imports.get("nodeObject")}, "DotScreenNode", 1);
    home.set("ctor", ctor);
    const auto base = nativeNodeConstructor();
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
        return "DotScreenNode";
    }, {}, "get type", 0);
    ctor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    proto.defineProperty("setup", method);

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "dotScreen", JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        return captures[0].construct({captures[1].call({}, {arg(args, 0)}), arg(args, 1), arg(args, 2)});
    }, {ctor, imports.get("nodeObject")}, "dotScreen", 3));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeDotScreenNodeBinding(const std::string& name) { return nativeDotScreenNodeModule().get(name); }
JSValue nativeDotScreenNodeConstructor() { return nativeDotScreenNodeBinding("default"); }
