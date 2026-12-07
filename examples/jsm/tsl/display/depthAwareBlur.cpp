// Ported from examples/jsm/tsl/display/depthAwareBlur.js at three.js 11738a9d.
#include "tsl/display/depthAwareBlur.h"

#include "nodes/accessors/ReferenceNode.h"
#include "nodes/accessors/UV.h"
#include "nodes/display/ViewportDepthNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"

namespace {
using namespace TSLFunctionRuntime;
#include "depthAwareBlurSources.inc"

JSValue viewZ(const JSValue& state, const JSValue& uv) {
    const auto depth = invoke(state.get("depth"), "sample")({uv}).get("r");
    const auto renderer = state.get("builder").get("renderer");
    const auto type = renderer.get("logarithmicDepthBuffer").strictEquals(true)
                          ? "logarithmicDepthToViewZ" : "perspectiveDepthToViewZ";
    return nativeViewportDepthNodeBinding(type).call({}, {depth, state.get("cameraNear"), state.get("cameraFar")});
}

JSValue accumulate(const JSValue&, const Args& args, const Args& captures) {
    const auto& state = captures[0];
    const auto fi = nativeTSLBaseBinding("float").call({}, {arg(args, 0).get("i")});
    const auto step = invoke(state.get("direction"), "mul")({fi});
    const auto sampleUv = invoke(state.get("uv"), "add")({step});
    const auto exp = nativeTSLBaseBinding("exp");
    const auto square = invoke(fi, "mul")({fi});
    const auto spatialWeight = exp.call({}, {invoke(square, "mul")({-.5})});
    const auto delta = invoke(viewZ(state, sampleUv), "sub")({state.get("center")});
    const auto distance = nativeTSLBaseBinding("abs").call({}, {delta});
    const auto relative = invoke(distance, "div")({state.get("radius")});
    const auto penalty = invoke(relative, "mul")({state.get("sharpness")});
    const auto depthWeight = exp.call({}, {invoke(penalty, "negate")()});
    const auto weight = invoke(spatialWeight, "mul")({depthWeight});

    const auto value = invoke(state.get("input"), "sample")({sampleUv}).get("r");
    invoke(state.get("sum"), "addAssign")({invoke(value, "mul")({weight})});
    invoke(state.get("weightSum"), "addAssign")({weight});
    return {};
}

JSValue depthAwareBlurBody(const JSValue&, const Args& args, const Args&) {
    auto inputs = getJSIterator(arg(args, 0));
    const auto state = JSValue::object(nullptr);
    own(state, "input", nextParameter(inputs));
    own(state, "depth", nextParameter(inputs));
    own(state, "direction", nextParameter(inputs));
    const auto camera = nextParameter(inputs);
    own(state, "sharpness", nextParameter(inputs, [] { return JSValue(2); }));
    own(state, "radius", nextParameter(inputs, [] { return JSValue(1); }));
    if (!inputs.done) closeJSIterator(inputs);

    own(state, "builder", arg(args, 1));
    const auto reference = nativeReferenceNodeBinding("reference");
    own(state, "cameraNear", reference.call({}, {"near", "float", camera}));
    own(state, "cameraFar", reference.call({}, {"far", "float", camera}));
    const auto uv = nativeUVBinding("uv").call();
    own(state, "uv", uv);
    own(state, "center", invoke(viewZ(state, uv), "toVar")());
    const auto scalar = nativeTSLBaseBinding("float");
    const auto sum = invoke(scalar.call({}, {0}), "toVar")();
    const auto weightSum = invoke(scalar.call({}, {0}), "toVar")();
    own(state, "sum", sum);
    own(state, "weightSum", weightSum);

    const auto integer = nativeTSLBaseBinding("int");
    const auto range = JSValue::object();
    own(range, "start", integer.call({}, {-2}));
    own(range, "end", integer.call({}, {3}));
    own(range, "type", "int");
    own(range, "condition", "<");
    auto body = JSValue::function(accumulate, {state}, "", 1);
    body.setFunctionSourceText(loopSource);
    nativeLoopNodeBinding("Loop").call({}, {range, body});
    const auto divisor = nativeTSLBaseBinding("max").call({}, {weightSum, scalar.call({}, {.0001})});
    return invoke(sum, "div")({divisor});
}
} // namespace

JSValue nativeDepthAwareBlurModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "depthAwareBlur module");
    auto body = JSValue::function(depthAwareBlurBody, {}, "", 2);
    body.setFunctionSourceText(blurSource);
    const auto module = JSValue::object();
    own(module, "depthAwareBlur", nativeTSLBaseBinding("Fn").call({}, {body}));
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeDepthAwareBlurBinding(const std::string& name) { return nativeDepthAwareBlurModule().get(name); }
