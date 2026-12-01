#include "tsl/utils/SoftParticles.h"

#include "nodes/accessors/Camera.h"
#include "nodes/accessors/Position.h"
#include "nodes/display/ViewportDepthNode.h"
#include "nodes/display/ViewportDepthTextureNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue contrastCurve(const JSValue&, const Args& args, const Args&) {
    auto iterator = getJSIterator(arg(args, 0));
    const auto input = stepJSIterator(iterator).value_or(JSValue{});
    const auto power = iterator.done ? JSValue{} : stepJSIterator(iterator).value_or(JSValue{});
    if (!iterator.done) closeJSIterator(iterator);
    const auto aboveHalf = invoke(invoke(input, "greaterThan")({0.5}), "toConst")();
    const auto fold = invoke(aboveHalf, "select")({invoke(input, "oneMinus")(), input});
    const auto folded = invoke(fold, "toConst")();
    const auto clamped = invoke(invoke(folded, "mul")({2}), "saturate")();
    const auto scaled = invoke(invoke(clamped, "pow")({power}), "mul")({0.5});
    const auto output = invoke(scaled, "toConst")();
    return invoke(aboveHalf, "select")({invoke(output, "oneMinus")(), output});
}

JSValue softParticlesBody(const JSValue&, const Args& args, const Args& captures) {
    auto parameters = arg(args, 0);
    if (parameters.isUndefined()) parameters = JSValue::object();
    auto opacity = parameters.get("opacity");
    if (opacity.isUndefined()) opacity = nativeTSLBaseBinding("float").call({}, {1});
    auto distance = parameters.get("distance");
    if (distance.isUndefined()) distance = 1;
    auto contrast = parameters.get("contrast");
    if (contrast.isUndefined()) contrast = 2;
    auto viewportDepth = parameters.get("viewportDepth");
    if (viewportDepth.isUndefined()) {
        viewportDepth = nativeViewportDepthTextureNodeBinding("viewportDepthTexture").call({}, {});
    }
    const auto viewZ = nativeViewportDepthNodeBinding("perspectiveDepthToViewZ").call({}, {
        viewportDepth, nativeCameraBinding("cameraNear"), nativeCameraBinding("cameraFar")});
    const auto sceneViewZ = invoke(viewZ, "toConst")();
    const auto separation = invoke(nativePositionBinding("positionView").get("z"), "sub")({sceneViewZ});
    const auto depthDelta = invoke(invoke(separation, "div")({distance}), "saturate")();
    return invoke(opacity, "mul")({captures[0].call({}, {depthDelta, contrast})});
}
}

JSValue nativeSoftParticlesModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    nativeMathNodeModule();
    auto layout = JSValue::object();
    own(layout, "input", "float");
    own(layout, "power", "float");
    own(layout, "return", "float");
    const auto curve = nativeTSLBaseBinding("Fn").call({}, {JSValue::function(contrastCurve, {}, "", 1), layout});
    auto module = JSValue::object();
    own(module, "softParticles", JSValue::function(softParticlesBody, {curve}, "softParticles", 0));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue softParticles(const JSValue& parameters) {
    return nativeSoftParticlesModule().get("softParticles").call({}, {parameters});
}
