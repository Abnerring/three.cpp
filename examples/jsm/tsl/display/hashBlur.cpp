// Native TSL port of examples/jsm/tsl/display/hashBlur.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/hashBlur.h"

#include "nodes/accessors/UV.h"
#include "nodes/display/PremultiplyAlphaFunctions.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource = "( [ textureNode, bluramount = float( 0.1 ), options = {} ] ) => {\r\n\r\n\ttextureNode = convertToTexture( textureNode );\r\n\r\n\tconst repeats = nodeObject( options.repeats ) || float( 45 );\r\n\tconst premultipliedAlpha = options.premultipliedAlpha || false;\r\n\r\n\tconst tap = ( uv ) => {\r\n\r\n\t\tconst sample = textureNode.sample( uv );\r\n\r\n\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n\t};\r\n\r\n\tconst targetUV = textureNode.uvNode || uv();\r\n\tconst blurred_image = vec4( 0. );\r\n\r\n\tLoop( { start: 0., end: repeats, type: 'float' }, ( { i } ) => {\r\n\r\n\t\tconst angle = i.div( repeats ).mul( TWO_PI ).toConst();\r\n\t\tconst q = vec2( cos( angle ), sin( angle ) ).mul( rand( vec2( i, targetUV.x.add( targetUV.y ) ) ).add( bluramount ) );\r\n\t\tconst uv2 = vec2( targetUV.add( q.mul( bluramount ) ) );\r\n\t\tblurred_image.addAssign( tap( uv2 ) );\r\n\r\n\t} );\r\n\r\n\tblurred_image.divAssign( repeats );\r\n\r\n\treturn premultipliedAlpha ? unpremultiplyAlpha( blurred_image ) : blurred_image;\r\n\r\n}";
constexpr const char* tapSource = "( uv ) => {\r\n\r\n\t\tconst sample = textureNode.sample( uv );\r\n\r\n\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n\t}";
constexpr const char* loopSource = "( { i } ) => {\r\n\r\n\t\tconst angle = i.div( repeats ).mul( TWO_PI ).toConst();\r\n\t\tconst q = vec2( cos( angle ), sin( angle ) ).mul( rand( vec2( i, targetUV.x.add( targetUV.y ) ) ).add( bluramount ) );\r\n\t\tconst uv2 = vec2( targetUV.add( q.mul( bluramount ) ) );\r\n\t\tblurred_image.addAssign( tap( uv2 ) );\r\n\r\n\t}";

JSValue tapSample(const JSValue&, const Args& args, const Args& captures) {
    const auto sample = invoke(captures[0], "sample")({arg(args, 0)});
    return captures[1].toBoolean() ? captures[2].call({}, {sample}) : sample;
}

JSValue accumulateSample(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto& repeats = captures[1];
    const auto& targetUV = captures[2];
    const auto& blurAmount = captures[3];
    const auto& blurredImage = captures[4];
    const auto& tap = captures[5];
    const auto index = arg(args, 0).get("i");
    const auto fraction = invoke(index, "div")({repeats});
    const auto angle = invoke(invoke(fraction, "mul")({imports.get("TWO_PI")}), "toConst")();

    const auto vec2 = imports.get("vec2");
    const auto direction = vec2.call({}, {imports.get("cos").call({}, {angle}), imports.get("sin").call({}, {angle})});
    const auto scale = invoke(direction, "mul");
    const auto seed = vec2.call({}, {index, invoke(targetUV.get("x"), "add")({targetUV.get("y")})});
    const auto radius = invoke(imports.get("rand").call({}, {seed}), "add")({blurAmount});
    const auto q = scale({radius});
    const auto sampleUV = vec2.call({}, {invoke(targetUV, "add")({invoke(q, "mul")({blurAmount})})});
    invoke(blurredImage, "addAssign")({tap.call({}, {sampleUV})});
    return {};
}

JSValue hashBlurBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    auto texture = nextParameter(inputs);
    const auto blurAmount = nextParameter(inputs, [&] { return imports.get("float").call({}, {0.1}); });
    const auto options = nextParameter(inputs, [] { return JSValue::object(); });
    if (!inputs.done) closeJSIterator(inputs);

    texture = imports.get("convertToTexture").call({}, {texture});
    auto repeats = imports.get("nodeObject").call({}, {options.get("repeats")});
    if (!repeats.toBoolean()) repeats = imports.get("float").call({}, {45});
    const auto premultipliedAlpha = options.get("premultipliedAlpha").toBoolean();
    auto tap = JSValue::function(tapSample, {texture, premultipliedAlpha, imports.get("premultiplyAlpha")}, "tap", 1);
    tap.setFunctionSourceText(tapSource);

    auto targetUV = texture.get("uvNode");
    if (!targetUV.toBoolean()) targetUV = imports.get("uv").call({}, {});
    const auto blurredImage = imports.get("vec4").call({}, {0});
    auto range = JSValue::object();
    own(range, "start", 0);
    own(range, "end", repeats);
    own(range, "type", "float");
    auto loop = JSValue::function(accumulateSample, {imports, repeats, targetUV, blurAmount, blurredImage, tap}, "", 1);
    loop.setFunctionSourceText(loopSource);
    imports.get("Loop").call({}, {range, loop});
    invoke(blurredImage, "divAssign")({repeats});
    return premultipliedAlpha ? imports.get("unpremultiplyAlpha").call({}, {blurredImage}) : blurredImage;
}
}

JSValue nativeHashBlurModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "hashBlur module");
    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"float", "Fn", "vec2", "sin", "rand", "TWO_PI", "cos", "vec4", "nodeObject"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "Loop", nativeLoopNodeBinding("Loop"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    for (const auto* name : {"premultiplyAlpha", "unpremultiplyAlpha"})
        own(imports, name, nativePremultiplyAlphaFunctionsBinding(name));

    auto callback = JSValue::function(hashBlurBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "hashBlur", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeHashBlurBinding(const std::string& name) {
    return nativeHashBlurModule().get(name);
}
