// Ported from examples/jsm/tsl/display/depthAwareBlend.js at three.js 11738a9d.
#include "tsl/display/depthAwareBlend.h"

#include "nodes/accessors/ReferenceNode.h"
#include "nodes/accessors/TextureSizeNode.h"
#include "nodes/accessors/UV.h"
#include "nodes/display/ViewportDepthNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"

namespace {
using namespace TSLFunctionRuntime;
#include "depthAwareBlendSources.inc"

JSValue accumulateOffset(const JSValue&, const Args&, const Args& captures) {
    invoke(captures[0], "addAssign")({captures[1]});
    invoke(captures[2], "addAssign")({1});
    return {};
}

JSValue inspectNeighbor(const JSValue&, const Args& args, const Args& captures) {
    const auto& state = captures[0];
    const auto& imports = captures[1];
    const auto index = arg(args, 0).get("i");
    const auto offset = invoke(invoke(state.get("poissonDisk"), "element")({index}),
                               "mul")({state.get("edgeRadius")});
    const auto sampleUv =
        invoke(state.get("uv"), "add")({invoke(offset, "mul")({state.get("pixelStep")})});
    const auto sampleDepth = invoke(state.get("depth"), "sample")({sampleUv});
    const auto near = state.get("cameraNear"), far = state.get("cameraFar");
    const auto viewZ = imports.get("perspectiveDepthToViewZ").call({}, {sampleDepth, near, far});
    const auto linearDepth = imports.get("viewZToOrthographicDepth").call({}, {viewZ, near, far});
    const auto correctDepth = state.get("correctDepth");
    const auto difference =
        imports.get("abs").call({}, {invoke(linearDepth, "sub")({correctDepth})});
    const auto threshold = invoke(imports.get("float").call({}, {.05}), "mul")({correctDepth});
    auto body = JSValue::function(accumulateOffset,
                                  {state.get("pushDir"), offset, state.get("count")}, "", 0);
    body.setFunctionSourceText(accumulateSource);
    imports.get("If").call({}, {invoke(difference, "lessThan")({threshold}), body});
    return {};
}

JSValue depthAwareBlendBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto base = nextParameter(inputs);
    const auto blend = nextParameter(inputs);
    const auto depth = nextParameter(inputs);
    const auto camera = nextParameter(inputs);
    const auto options = nextParameter(inputs, [] { return JSValue::object(); });
    if (!inputs.done)
        closeJSIterator(inputs);

    auto uv = base.get("uvNode");
    if (!uv.toBoolean())
        uv = imports.get("uv").call();
    const auto reference = imports.get("reference");
    const auto near = reference.call({}, {"near", "float", camera});
    const auto far = reference.call({}, {"far", "float", camera});
    const auto option = [&](const char* key, const char* type, int fallback) {
        const auto value = imports.get("nodeObject").call({}, {options.get(key)});
        return value.toBoolean() ? value : imports.get(type).call({}, {fallback});
    };
    const auto blendColor = option("blendColor", "color", 0xffffff);
    const auto edgeRadius = option("edgeRadius", "int", 2);
    const auto edgeStrength = option("edgeStrength", "float", 2);
    const auto viewZ = imports.get("perspectiveDepthToViewZ").call({}, {depth, near, far});
    const auto correctDepth = imports.get("viewZToOrthographicDepth").call({}, {viewZ, near, far});

    const auto vec2 = imports.get("vec2");
    const auto pushDir = invoke(vec2.call({}, {0}), "toVar")();
    const auto count = invoke(imports.get("float").call({}, {0}), "toVar")();
    const auto size = imports.get("textureSize").call({}, {base});
    const auto resolution = invoke(imports.get("ivec2").call({}, {size}), "toConst")();
    const auto pixelStep = invoke(vec2.call({}, {1}), "div")({resolution});
    constexpr double offsets[][2] = {
        {.493393, .394269},  {.798547, .885922},   {.259143, .650754},   {.605322, .023588},
        {-.574681, .137452}, {-.430397, -.638423}, {-.849487, -.366258}, {.170621, -.569941}};
    auto taps = JSValue::array();
    for (const auto& point : offsets)
        invoke(taps, "push")({vec2.call({}, {point[0], point[1]})});
    const auto state = JSValue::object(nullptr);
    own(state, "poissonDisk", imports.get("array").call({}, {taps}));
    own(state, "edgeRadius", edgeRadius);
    own(state, "uv", uv);
    own(state, "pixelStep", pixelStep);
    own(state, "depth", depth);
    own(state, "cameraNear", near);
    own(state, "cameraFar", far);
    own(state, "correctDepth", correctDepth);
    own(state, "pushDir", pushDir);
    own(state, "count", count);
    auto loopBody = JSValue::function(inspectNeighbor, {state, imports}, "", 1);
    loopBody.setFunctionSourceText(neighborSource);
    imports.get("Loop").call({}, {8, loopBody});

    const auto noSamples = invoke(count, "equal")({0});
    invoke(count, "assign")({invoke(noSamples, "select")({1, count})});
    invoke(invoke(pushDir, "divAssign")({count}), "normalize")();
    const auto hasOffset = invoke(invoke(pushDir, "length")(), "greaterThan")({0});
    const auto shifted =
        invoke(uv, "add")({invoke(edgeStrength, "mul")({invoke(pushDir, "div")({resolution})})});
    const auto sampleUv = invoke(hasOffset, "select")({shifted, uv});
    const auto bestChoice = invoke(blend, "sample")({sampleUv}).get("r");
    const auto baseColor = invoke(base, "sample")({uv});
    const auto vec4 = imports.get("vec4");
    return vec4.call(
        {}, {imports.get("mix").call({}, {baseColor, vec4.call({}, {blendColor, 1}), bestChoice})});
}
} // namespace

JSValue nativeDepthAwareBlendModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject())
        return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "depthAwareBlend module");
    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"Fn", "If", "abs", "array", "color", "float", "int", "ivec2", "mix",
                             "nodeObject", "vec2", "vec4"})
        own(imports, name, nativeTSLBaseBinding(name));
    for (const auto* name : {"perspectiveDepthToViewZ", "viewZToOrthographicDepth"})
        own(imports, name, nativeViewportDepthNodeBinding(name));
    own(imports, "reference", nativeReferenceNodeBinding("reference"));
    own(imports, "textureSize", nativeTextureSizeNodeBinding("textureSize"));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "Loop", nativeLoopNodeBinding("Loop"));
    auto body = JSValue::function(depthAwareBlendBody, {imports}, "", 1);
    body.setFunctionSourceText(blendSource);
    auto module = JSValue::object();
    own(module, "depthAwareBlend", imports.get("Fn").call({}, {body}));
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeDepthAwareBlendBinding(const std::string& name) {
    return nativeDepthAwareBlendModule().get(name);
}
