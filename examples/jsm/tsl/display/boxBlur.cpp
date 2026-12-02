// Native TSL port of examples/jsm/tsl/display/boxBlur.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/boxBlur.h"

#include "nodes/accessors/TextureSizeNode.h"
#include "nodes/accessors/UV.h"
#include "nodes/display/PremultiplyAlphaFunctions.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource = "( [ textureNode, options = {} ] ) => {\r\n\r\n\ttextureNode = convertToTexture( textureNode );\r\n\r\n\tconst size = nodeObject( options.size ) || int( 1 );\r\n\tconst separation = nodeObject( options.separation ) || int( 1 );\r\n\tconst premultipliedAlpha = options.premultipliedAlpha || false;\r\n\r\n\tconst tap = ( uv ) => {\r\n\r\n\t\tconst sample = textureNode.sample( uv );\r\n\r\n\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n\t};\r\n\r\n\tconst targetUV = textureNode.uvNode || uv();\r\n\r\n\tconst result = vec4( 0 );\r\n\tconst sep = max( separation, 1 );\r\n\tconst count = int( 0 );\r\n\tconst pixelStep = vec2( 1 ).div( textureSize( textureNode ) );\r\n\r\n\tLoop( { start: size.negate(), end: size, name: 'i', condition: '<=' }, ( { i } ) => {\r\n\r\n\t\tLoop( { start: size.negate(), end: size, name: 'j', condition: '<=' }, ( { j } ) => {\r\n\r\n\t\t\tconst uvs = targetUV.add( vec2( i, j ).mul( pixelStep ).mul( sep ) );\r\n\t\t\tresult.addAssign( tap( uvs ) );\r\n\t\t\tcount.addAssign( 1 );\r\n\r\n\t\t} );\r\n\r\n\t} );\r\n\r\n\tresult.divAssign( count );\r\n\r\n\treturn premultipliedAlpha ? unpremultiplyAlpha( result ) : result;\r\n\r\n}";
constexpr const char* tapSource = "( uv ) => {\r\n\r\n\t\tconst sample = textureNode.sample( uv );\r\n\r\n\t\treturn premultipliedAlpha ? premultiplyAlpha( sample ) : sample;\r\n\r\n\t}";
constexpr const char* outerSource = "( { i } ) => {\r\n\r\n\t\tLoop( { start: size.negate(), end: size, name: 'j', condition: '<=' }, ( { j } ) => {\r\n\r\n\t\t\tconst uvs = targetUV.add( vec2( i, j ).mul( pixelStep ).mul( sep ) );\r\n\t\t\tresult.addAssign( tap( uvs ) );\r\n\t\t\tcount.addAssign( 1 );\r\n\r\n\t\t} );\r\n\r\n\t}";
constexpr const char* innerSource = "( { j } ) => {\r\n\r\n\t\t\tconst uvs = targetUV.add( vec2( i, j ).mul( pixelStep ).mul( sep ) );\r\n\t\t\tresult.addAssign( tap( uvs ) );\r\n\t\t\tcount.addAssign( 1 );\r\n\r\n\t\t}";

JSValue tapSample(const JSValue&, const Args& args, const Args& captures) {
    const auto sample = invoke(captures[0], "sample")({arg(args, 0)});
    return captures[1].toBoolean() ? captures[2].call({}, {sample}) : sample;
}

JSValue kernelRange(const JSValue& size, const char* name) {
    const auto range = JSValue::object();
    own(range, "start", invoke(size, "negate")());
    own(range, "end", size);
    own(range, "name", name);
    own(range, "condition", "<=");
    return range;
}

JSValue addSample(const JSValue&, const Args& args, const Args& captures) {
    const auto& state = captures[0];
    const auto& i = captures[1];
    const auto j = arg(args, 0).get("j");
    const auto addUV = invoke(state.get("targetUV"), "add");
    const auto texels = state.get("vec2").call({}, {i, j});
    const auto step = invoke(texels, "mul")({state.get("pixelStep")});
    const auto uvs = addUV({invoke(step, "mul")({state.get("sep")})});
    invoke(state.get("result"), "addAssign")({state.get("tap").call({}, {uvs})});
    invoke(state.get("count"), "addAssign")({1});
    return {};
}

JSValue sampleColumn(const JSValue&, const Args& args, const Args& captures) {
    const auto& state = captures[0];
    const auto i = arg(args, 0).get("i");
    const auto range = kernelRange(state.get("size"), "j");
    auto inner = JSValue::function(addSample, {state, i}, "", 1);
    inner.setFunctionSourceText(innerSource);
    state.get("Loop").call({}, {range, inner});
    return {};
}

JSValue boxBlurBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    auto texture = nextParameter(inputs);
    const auto options = nextParameter(inputs, [] { return JSValue::object(); });
    if (!inputs.done) closeJSIterator(inputs);

    texture = imports.get("convertToTexture").call({}, {texture});
    const auto integer = imports.get("int");
    const auto option = [&](const char* name) {
        const auto value = imports.get("nodeObject").call({}, {options.get(name)});
        return value.toBoolean() ? value : integer.call({}, {1});
    };
    const auto size = option("size");
    const auto separation = option("separation");
    const auto premultipliedAlpha = options.get("premultipliedAlpha").toBoolean();
    auto tap = JSValue::function(tapSample, {texture, premultipliedAlpha, imports.get("premultiplyAlpha")}, "tap", 1);
    tap.setFunctionSourceText(tapSource);
    auto targetUV = texture.get("uvNode");
    if (!targetUV.toBoolean()) targetUV = imports.get("uv").call({}, {});

    const auto result = imports.get("vec4").call({}, {0});
    const auto sep = imports.get("max").call({}, {separation, 1});
    const auto count = integer.call({}, {0});
    const auto vec2 = imports.get("vec2");
    const auto pixelStep = invoke(vec2.call({}, {1}), "div")({imports.get("textureSize").call({}, {texture})});

    const auto state = JSValue::object(nullptr);
    own(state, "size", size);
    own(state, "Loop", imports.get("Loop"));
    own(state, "vec2", vec2);
    own(state, "targetUV", targetUV);
    own(state, "pixelStep", pixelStep);
    own(state, "sep", sep);
    own(state, "result", result);
    own(state, "count", count);
    own(state, "tap", tap);
    const auto range = kernelRange(size, "i");
    auto outer = JSValue::function(sampleColumn, {state}, "", 1);
    outer.setFunctionSourceText(outerSource);
    imports.get("Loop").call({}, {range, outer});
    invoke(result, "divAssign")({count});
    return premultipliedAlpha ? imports.get("unpremultiplyAlpha").call({}, {result}) : result;
}
}

JSValue nativeBoxBlurModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "boxBlur module");
    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"Fn", "vec2", "vec4", "max", "int", "nodeObject"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "Loop", nativeLoopNodeBinding("Loop"));
    own(imports, "textureSize", nativeTextureSizeNodeBinding("textureSize"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    for (const auto* name : {"premultiplyAlpha", "unpremultiplyAlpha"})
        own(imports, name, nativePremultiplyAlphaFunctionsBinding(name));

    auto callback = JSValue::function(boxBlurBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "boxBlur", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeBoxBlurBinding(const std::string& name) {
    return nativeBoxBlurModule().get(name);
}
