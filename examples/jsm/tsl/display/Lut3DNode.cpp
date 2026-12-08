// Native TSL port of examples/jsm/tsl/display/Lut3DNode.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/Lut3DNode.h"

#include "nodes/core/Node.h"
#include "nodes/core/UniformNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* lutSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\tconst base = inputNode;\r\n"
    "\r\n"
    "\t\t\t// pull the sample in by half a pixel so the sample begins at the center of the edge pixels.\r\n"
    "\r\n"
    "\t\t\tconst pixelWidth = float( 1.0 ).div( this.size );\r\n"
    "\t\t\tconst halfPixelWidth = float( 0.5 ).div( this.size );\r\n"
    "\t\t\tconst uvw = vec3( halfPixelWidth ).add( base.rgb.mul( float( 1.0 ).sub( pixelWidth ) ) );\r\n"
    "\r\n"
    "\t\t\tconst lutValue = vec4( sampleLut( uvw ).rgb, base.a );\r\n"
    "\r\n"
    "\t\t\treturn vec4( mix( base, lutValue, this.intensityNode ) );\r\n"
    "\r\n"
    "\t\t}";

JSValue lutBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& effect = captures[1];
    const auto& base = captures[2];
    const auto& lut = captures[3];
    const auto one = imports.get("float").call({}, {1.0});
    const auto pixelWidth = invoke(one, "div")({effect.get("size")});
    const auto half = imports.get("float").call({}, {.5});
    const auto halfPixelWidth = invoke(half, "div")({effect.get("size")});
    const auto origin = imports.get("vec3").call({}, {halfPixelWidth});
    const auto add = invoke(origin, "add");
    const auto multiply = invoke(base.get("rgb"), "mul");
    const auto scale = invoke(imports.get("float").call({}, {1.0}), "sub")({pixelWidth});
    const auto coordinate = add({multiply({scale})});

    const auto vec4 = imports.get("vec4");
    const auto sampledRGB = invoke(lut, "sample")({coordinate}).get("rgb");
    const auto lutValue = vec4.call({}, {sampledRGB, base.get("a")});
    const auto color = imports.get("mix").call({}, {base, lutValue, effect.get("intensityNode")});
    return vec4.call({}, {color});
}

JSValue setup(const JSValue& effect, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto input = effect.get("inputNode");
    const auto lut = effect.get("lutNode");
    auto body = JSValue::function(lutBody, {imports, effect, input, lut}, "", 0);
    body.setFunctionSourceText(lutSource);
    return imports.get("Fn").call({}, {body}).call();
}
} // namespace

JSValue nativeLut3DNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Lut3DNode module");

    auto imports = JSValue::object(nullptr);
    for (auto name : {"Fn", "float", "nodeObject", "vec3", "vec4"}) own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uniform", nativeUniformFactory());
    own(imports, "mix", nativeMathNodeBinding("mix"));

    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto effect = captures[0].get("constructor").getPrototype().construct({"vec4"}, target);
        effect.set("inputNode", arg(args, 0));
        effect.set("lutNode", arg(args, 1));
        effect.set("size", captures[1].get("uniform").call({}, {arg(args, 2)}));
        effect.set("intensityNode", arg(args, 3));
        return effect;
    }, {home, imports}, "Lut3DNode", 4);
    home.set("constructor", constructor);
    const auto base = nativeNodeConstructor();
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));

    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue { return "Lut3DNode"; }, {}, "get type", 0);
    constructor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    prototype.defineProperty("setup", method);

    auto factory = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        const auto nodeObject = captures[1].get("nodeObject");
        return captures[0].construct({nodeObject.call({}, {arg(args, 0)}), nodeObject.call({}, {arg(args, 1)}),
            arg(args, 2), nodeObject.call({}, {arg(args, 3)})});
    }, {constructor, imports}, "lut3D", 4);
    auto module = JSValue::object();
    own(module, "default", constructor);
    own(module, "lut3D", factory);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeLut3DNodeBinding(const std::string& name) {
    return nativeLut3DNodeModule().get(name);
}

JSValue nativeLut3DNodeConstructor() {
    return nativeLut3DNodeBinding("default");
}
