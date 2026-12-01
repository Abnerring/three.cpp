// Native TSL port of examples/jsm/tsl/display/BleachBypass.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/BleachBypass.h"
#include "nodes/display/ColorAdjustment.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue withSource(JSValue function, const char* source) {
    function.setFunctionSourceText(source);
    return function;
}

JSValue nextInput(JSIteratorRecord& iterator) {
    if (iterator.done) return {};
    const auto item = stepJSIterator(iterator);
    return item ? *item : JSValue{};
}

constexpr const char* bleachBodySource = "( [ color, opacity = 1 ] ) => {\r\n\r\n\tconst base = color;\r\n\tconst lum = luminance( base.rgb );\r\n\tconst blend = vec3( lum );\r\n\r\n\tconst L = min( 1.0, max( 0.0, float( 10.0 ).mul( lum.sub( 0.45 ) ) ) );\r\n\r\n\tconst result1 = blend.mul( base.rgb ).mul( 2.0 );\r\n\tconst result2 = float( 2.0 ).mul( blend.oneMinus() ).mul( base.rgb.oneMinus() ).oneMinus();\r\n\r\n\tconst newColor = mix( result1, result2, L );\r\n\r\n\tconst A2 = base.a.mul( opacity );\r\n\r\n\tconst mixRGB = A2.mul( newColor.rgb );\r\n\r\n\tmixRGB.addAssign( base.rgb.mul( A2.oneMinus() ) );\r\n\r\n\treturn vec4( mixRGB, base.a );\r\n\r\n}";
JSValue bleachBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextInput(inputs);
    auto opacity = nextInput(inputs);
    if (opacity.isUndefined()) opacity = 1.0;
    if (!inputs.done) closeJSIterator(inputs);

    const auto base = color;
    const auto lum = module.get("luminance").call({}, {base.get("rgb")});
    const auto blend = module.get("vec3").call({}, {lum});
    const auto L = module.get("min").call({}, {1.0, module.get("max").call({}, {0.0, invoke(module.get("float").call({}, {10.0}), "mul")({invoke(lum, "sub")({0.45})})})});
    const auto result1 = invoke(invoke(blend, "mul")({base.get("rgb")}), "mul")({2.0});
    const auto result2 = invoke(invoke(invoke(module.get("float").call({}, {2.0}), "mul")({invoke(blend, "oneMinus")({})}), "mul")({invoke(base.get("rgb"), "oneMinus")({})}), "oneMinus")({});
    const auto newColor = module.get("mix").call({}, {result1, result2, L});
    const auto A2 = invoke(base.get("a"), "mul")({opacity});
    const auto mixRGB = invoke(A2, "mul")({newColor.get("rgb")});
    invoke(mixRGB, "addAssign")({invoke(base.get("rgb"), "mul")({invoke(A2, "oneMinus")({})})});
    return module.get("vec4").call({}, {mixRGB, base.get("a")});
}

}

JSValue nativeBleachBypassModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "BleachBypass module");
    const auto module = JSValue::object(nullptr);
    own(module, "float", nativeTSLBaseBinding("float"));
    own(module, "Fn", nativeTSLBaseBinding("Fn"));
    own(module, "vec3", nativeTSLBaseBinding("vec3"));
    own(module, "vec4", nativeTSLBaseBinding("vec4"));
    own(module, "min", nativeTSLBaseBinding("min"));
    own(module, "max", nativeTSLBaseBinding("max"));
    own(module, "mix", nativeTSLBaseBinding("mix"));
    own(module, "luminance", nativeColorAdjustmentBinding("luminance"));
    const auto exports = JSValue::object();
    {
        const auto callback = withSource(JSValue::function(bleachBody, {module}, "", 1), bleachBodySource);
        const auto shader = module.get("Fn").call({}, {callback});
        own(module, "bleach", shader);
        own(exports, "bleach", shader);
    }
    exports.retainForHeapLifetime();
    cached = JSWeakValue(exports);
    return exports;
}

JSValue nativeBleachBypassBinding(const std::string& name) {
    return nativeBleachBypassModule().get(name);
}
