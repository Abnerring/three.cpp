// Native TSL port of examples/jsm/tsl/display/MotionBlur.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/MotionBlur.h"

#include "nodes/accessors/UV.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource = "( [ inputNode, velocity, numSamples = int( 16 ) ] ) => {\r\n\r\n\tconst sampleColor = ( uv ) => inputNode.sample( uv );\r\n\r\n\tconst uvs = uv();\r\n\r\n\tconst colorResult = sampleColor( uvs ).toVar();\r\n\tconst fSamples = float( numSamples );\r\n\r\n\tLoop( { start: int( 1 ), end: numSamples, type: 'int', condition: '<=' }, ( { i } ) => {\r\n\r\n\t\tconst offset = velocity.mul( float( i ).div( fSamples.sub( 1 ) ).sub( 0.5 ) );\r\n\t\tcolorResult.addAssign( sampleColor( uvs.add( offset ) ) );\r\n\r\n\t} );\r\n\r\n\tcolorResult.divAssign( fSamples );\r\n\r\n\treturn colorResult;\r\n\r\n}";
constexpr const char* sampleSource = "( uv ) => inputNode.sample( uv )";
constexpr const char* loopSource = "( { i } ) => {\r\n\r\n\t\tconst offset = velocity.mul( float( i ).div( fSamples.sub( 1 ) ).sub( 0.5 ) );\r\n\t\tcolorResult.addAssign( sampleColor( uvs.add( offset ) ) );\r\n\r\n\t}";

JSValue sampleColor(const JSValue&, const Args& args, const Args& captures) {
    return invoke(captures[0], "sample")({arg(args, 0)});
}

JSValue accumulateSample(const JSValue&, const Args& args, const Args& captures) {
    const auto& velocity = captures[0];
    const auto& floatNode = captures[1];
    const auto& fSamples = captures[2];
    const auto& colorResult = captures[3];
    const auto& sampler = captures[4];
    const auto& uvs = captures[5];
    const auto index = arg(args, 0).get("i");
    const auto multiply = invoke(velocity, "mul");
    const auto divide = invoke(floatNode.call({}, {index}), "div");
    const auto ratio = divide({invoke(fSamples, "sub")({1})});
    const auto offset = multiply({invoke(ratio, "sub")({0.5})});
    invoke(colorResult, "addAssign")({sampler.call({}, {invoke(uvs, "add")({offset})})});
    return {};
}

JSValue motionBlurBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto inputNode = nextParameter(inputs);
    const auto velocity = nextParameter(inputs);
    const auto numSamples = nextParameter(inputs, [&] { return imports.get("int").call({}, {16}); });
    if (!inputs.done) closeJSIterator(inputs);

    auto sampler = JSValue::function(sampleColor, {inputNode}, "sampleColor", 1);
    sampler.setFunctionSourceText(sampleSource);
    const auto uvs = imports.get("uv").call({}, {});
    const auto colorResult = invoke(sampler.call({}, {uvs}), "toVar")();
    const auto floatNode = imports.get("float");
    const auto fSamples = floatNode.call({}, {numSamples});
    auto range = JSValue::object();
    own(range, "start", imports.get("int").call({}, {1}));
    own(range, "end", numSamples);
    own(range, "type", "int");
    own(range, "condition", "<=");
    auto loopBody = JSValue::function(accumulateSample, {velocity, floatNode, fSamples, colorResult, sampler, uvs}, "", 1);
    loopBody.setFunctionSourceText(loopSource);
    imports.get("Loop").call({}, {range, loopBody});
    invoke(colorResult, "divAssign")({fSamples});
    return colorResult;
}
}

JSValue nativeMotionBlurModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "MotionBlur module");
    const auto imports = JSValue::object(nullptr);
    own(imports, "Fn", nativeTSLBaseBinding("Fn"));
    own(imports, "float", nativeTSLBaseBinding("float"));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "Loop", nativeLoopNodeBinding("Loop"));
    own(imports, "int", nativeTSLBaseBinding("int"));
    auto callback = JSValue::function(motionBlurBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "motionBlur", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeMotionBlurBinding(const std::string& name) {
    return nativeMotionBlurModule().get(name);
}
