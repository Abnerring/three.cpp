// Native TSL port of examples/jsm/tsl/display/radialBlur.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/radialBlur.h"

#include "nodes/accessors/UV.h"
#include "nodes/display/PremultiplyAlphaFunctions.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/PostProcessingUtils.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource =
    "( [ textureNode, options = {} ] ) => {\r\n\r\n"
    "\ttextureNode = convertToTexture( textureNode );\r\n\r\n"
    "\tconst center = nodeObject( options.center ) || vec2( 0.5, 0.5 );\r\n"
    "\tconst weight = nodeObject( options.weight ) || float( 0.9 );\r\n"
    "\tconst decay = nodeObject( options.decay ) || float( 0.95 );\r\n"
    "\tconst count = nodeObject( options.count ) || int( 32 );\r\n"
    "\tconst exposure = nodeObject( options.exposure ) || float( 5 );\r\n"
    "\tconst premultipliedAlpha = options.premultipliedAlpha || false;\r\n\r\n"
    "\tconst tap = ( uv ) => {\r\n\r\n"
    "\t\tconst sample = textureNode.sample( uv );\r\n\r\n"
    "\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n"
    "\t};\r\n\r\n"
    "\tconst sampleUv = vec2( textureNode.uvNode || uv() );\r\n\r\n"
    "\tconst base = tap( sampleUv ).toConst();\r\n"
    "\tconst blur = vec4().toVar();\r\n"
    "\tconst offset = center.sub( sampleUv ).div( count ).toConst();\r\n"
    "\tconst w = float( weight ).toVar();\r\n\r\n"
    "\tconst noise = interleavedGradientNoise( screenCoordinate );\r\n"
    "\tsampleUv.addAssign( offset.mul( noise ) ); // mitigate banding\r\n\r\n"
    "\tLoop( { start: int( 0 ), end: int( count ), type: 'int', condition: '<' }, () => {\r\n\r\n"
    "\t\tsampleUv.addAssign( offset );\r\n"
    "\t\tconst sample = tap( sampleUv );\r\n\r\n"
    "\t\tblur.addAssign( sample.mul( w ) );\r\n"
    "\t\tw.mulAssign( decay );\r\n\r\n"
    "\t} );\r\n\r\n"
    "\tblur.divAssign( count );\r\n"
    "\tblur.mulAssign( exposure );\r\n\r\n"
    "\tconst color = mix( blur, base.mul( 2 ), 0.5 );\r\n\r\n"
    "\treturn premultipliedAlpha ? unpremultiplyAlpha( color ) : color;\r\n\r\n"
    "}";
constexpr const char* tapSource =
    "( uv ) => {\r\n\r\n"
    "\t\tconst sample = textureNode.sample( uv );\r\n\r\n"
    "\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n"
    "\t}";
constexpr const char* loopSource =
    "() => {\r\n\r\n"
    "\t\tsampleUv.addAssign( offset );\r\n"
    "\t\tconst sample = tap( sampleUv );\r\n\r\n"
    "\t\tblur.addAssign( sample.mul( w ) );\r\n"
    "\t\tw.mulAssign( decay );\r\n\r\n"
    "\t}";

JSValue tapSample(const JSValue&, const Args& args, const Args& captures) {
    const auto sample = invoke(captures[0], "sample")({arg(args, 0)});
    return captures[1].toBoolean() ? captures[2].call({}, {sample}) : sample;
}

JSValue accumulateSample(const JSValue&, const Args&, const Args& captures) {
    const auto& sampleUv = captures[0];
    const auto& offset = captures[1];
    const auto& tap = captures[2];
    const auto& blur = captures[3];
    const auto& weight = captures[4];
    const auto& decay = captures[5];
    invoke(sampleUv, "addAssign")({offset});
    const auto sample = tap.call({}, {sampleUv});
    invoke(blur, "addAssign")({invoke(sample, "mul")({weight})});
    invoke(weight, "mulAssign")({decay});
    return {};
}

JSValue radialBlurBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto input = nextParameter(inputs);
    const auto options = nextParameter(inputs, [] { return JSValue::object(); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto texture = imports.get("convertToTexture").call({}, {input});
    const auto nodeObject = imports.get("nodeObject");
    const auto vec2 = imports.get("vec2");
    const auto floatNode = imports.get("float");
    const auto intNode = imports.get("int");
    const auto option = [&](const char* key, const auto& fallback) {
        const auto value = nodeObject.call({}, {options.get(key)});
        return value.toBoolean() ? value : fallback();
    };
    const auto center = option("center", [&] { return vec2.call({}, {0.5, 0.5}); });
    const auto weight = option("weight", [&] { return floatNode.call({}, {0.9}); });
    const auto decay = option("decay", [&] { return floatNode.call({}, {0.95}); });
    const auto count = option("count", [&] { return intNode.call({}, {32}); });
    const auto exposure = option("exposure", [&] { return floatNode.call({}, {5}); });
    const bool premultipliedAlpha = options.get("premultipliedAlpha").toBoolean();
    auto tap = JSValue::function(tapSample, {texture, premultipliedAlpha, imports.get("premultiplyAlpha")}, "tap", 1);
    tap.setFunctionSourceText(tapSource);

    auto textureUv = texture.get("uvNode");
    if (!textureUv.toBoolean()) textureUv = imports.get("uv").call({}, {});
    const auto sampleUv = vec2.call({}, {textureUv});
    const auto base = invoke(tap.call({}, {sampleUv}), "toConst")();
    const auto blur = invoke(imports.get("vec4").call({}, {}), "toVar")();
    const auto delta = invoke(center, "sub")({sampleUv});
    const auto offset = invoke(invoke(delta, "div")({count}), "toConst")();
    const auto w = invoke(floatNode.call({}, {weight}), "toVar")();

    const auto noise = imports.get("interleavedGradientNoise").call({}, {imports.get("screenCoordinate")});
    invoke(sampleUv, "addAssign")({invoke(offset, "mul")({noise})});

    auto range = JSValue::object();
    own(range, "start", intNode.call({}, {0}));
    own(range, "end", intNode.call({}, {count}));
    own(range, "type", "int");
    own(range, "condition", "<");
    auto loop = JSValue::function(accumulateSample, {sampleUv, offset, tap, blur, w, decay}, "", 0);
    loop.setFunctionSourceText(loopSource);
    imports.get("Loop").call({}, {range, loop});

    invoke(blur, "divAssign")({count});
    invoke(blur, "mulAssign")({exposure});
    const auto color = imports.get("mix").call({}, {blur, invoke(base, "mul")({2}), 0.5});
    return premultipliedAlpha ? imports.get("unpremultiplyAlpha").call({}, {color}) : color;
}
} // namespace

JSValue nativeRadialBlurModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "radialBlur module");
    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"Fn", "vec2", "vec4", "int", "float", "nodeObject"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "Loop", nativeLoopNodeBinding("Loop"));
    own(imports, "mix", nativeMathNodeBinding("mix"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    own(imports, "interleavedGradientNoise", nativePostProcessingUtilsBinding("interleavedGradientNoise"));
    own(imports, "screenCoordinate", nativeScreenNodeBinding("screenCoordinate"));
    for (const auto* name : {"premultiplyAlpha", "unpremultiplyAlpha"})
        own(imports, name, nativePremultiplyAlphaFunctionsBinding(name));

    auto callback = JSValue::function(radialBlurBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "radialBlur", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeRadialBlurBinding(const std::string& name) {
    return nativeRadialBlurModule().get(name);
}
