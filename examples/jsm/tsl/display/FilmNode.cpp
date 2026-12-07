// Native TSL port of examples/jsm/tsl/display/FilmNode.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/FilmNode.h"

#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/Timer.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* filmSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\tconst base = this.inputNode.rgb;\r\n"
    "\t\t\tconst noise = rand( fract( uvNode.add( time ) ) );\r\n"
    "\r\n"
    "\t\t\tlet color = base.add( base.mul( clamp( noise.add( 0.1 ), 0, 1 ) ) );\r\n"
    "\r\n"
    "\t\t\tif ( this.intensityNode !== null ) {\r\n"
    "\r\n"
    "\t\t\t\tcolor = mix( base, color, this.intensityNode );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\treturn vec4( color, this.inputNode.a );\r\n"
    "\r\n"
    "\t\t}";

JSValue filmBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& effect = captures[1];
    const auto& coordinate = captures[2];
    const auto base = effect.get("inputNode").get("rgb");
    const auto animatedUV = invoke(coordinate, "add")({imports.get("time")});
    const auto wrappedUV = imports.get("fract").call({}, {animatedUV});
    const auto noise = imports.get("rand").call({}, {wrappedUV});

    const auto addBase = invoke(base, "add");
    const auto scaleBase = invoke(base, "mul");
    const auto offsetNoise = invoke(noise, "add")({0.1});
    const auto grain = imports.get("clamp").call({}, {offsetNoise, 0, 1});
    auto color = addBase({scaleBase({grain})});
    if (!effect.get("intensityNode").isNull()) {
        color = imports.get("mix").call({}, {base, color, effect.get("intensityNode")});
    }
    return imports.get("vec4").call({}, {color, effect.get("inputNode").get("a")});
}

JSValue setup(const JSValue& effect, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto customUV = effect.get("uvNode");
    const auto coordinate = customUV.toBoolean() ? customUV : imports.get("uv").call();
    // Only the UV is selected at setup. The shader body reads the input and intensity from the effect.
    auto body = JSValue::function(filmBody, {imports, effect, coordinate}, "", 0);
    body.setFunctionSourceText(filmSource);
    return imports.get("Fn").call({}, {body}).call();
}
} // namespace

JSValue nativeFilmNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "FilmNode module");

    auto imports = JSValue::object(nullptr);
    for (auto name : {"Fn", "vec4"}) own(imports, name, nativeTSLBaseBinding(name));
    for (auto name : {"rand", "fract", "clamp", "mix"}) own(imports, name, nativeMathNodeBinding(name));
    own(imports, "time", nativeTimerTime());
    own(imports, "uv", nativeUVBinding("uv"));

    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto effect = captures[0].get("constructor").getPrototype().construct({"vec4"}, target);
        const auto intensity = arg(args, 1), coordinate = arg(args, 2);
        effect.set("inputNode", arg(args, 0));
        effect.set("intensityNode", intensity.isUndefined() ? JSValue(nullptr) : intensity);
        effect.set("uvNode", coordinate.isUndefined() ? JSValue(nullptr) : coordinate);
        return effect;
    }, {home}, "FilmNode", 1);
    home.set("constructor", constructor);
    const auto base = nativeNodeConstructor();
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));

    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue { return "FilmNode"; }, {}, "get type", 0);
    constructor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    prototype.defineProperty("setup", method);

    auto module = JSValue::object();
    own(module, "default", constructor);
    own(module, "film", nativeTSLBaseBinding("nodeProxy").call({}, {constructor}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeFilmNodeBinding(const std::string& name) {
    return nativeFilmNodeModule().get(name);
}

JSValue nativeFilmNodeConstructor() {
    return nativeFilmNodeBinding("default");
}
