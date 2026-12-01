#include "tsl/utils/Raymarching.h"

#include "nodes/accessors/Camera.h"
#include "nodes/accessors/ModelNode.h"
#include "nodes/accessors/Position.h"
#include "nodes/core/VaryingNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/Discard.h"
#include "nodes/utils/LoopNode.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue hitBox(const JSValue&, const Args& args, const Args& captures) {
    const auto inputs = arg(args, 0);
    const auto origin = inputs.get("orig");
    const auto direction = inputs.get("dir");
    const auto& vec3 = captures[0];
    const auto& vec2 = captures[1];
    const auto& min = captures[2];
    const auto& max = captures[3];
    const auto boxMin = vec3.call({}, {-0.5});
    const auto boxMax = vec3.call({}, {0.5});
    const auto inverseDirection = invoke(direction, "reciprocal")();
    const auto tMinUnsorted = invoke(invoke(boxMin, "sub")({origin}), "mul")({inverseDirection});
    const auto tMaxUnsorted = invoke(invoke(boxMax, "sub")({origin}), "mul")({inverseDirection});
    const auto tMin = min.call({}, {tMinUnsorted, tMaxUnsorted});
    const auto tMax = max.call({}, {tMinUnsorted, tMaxUnsorted});
    const auto t0 = max.call({}, {tMin.get("x"), max.call({}, {tMin.get("y"), tMin.get("z")})});
    const auto t1 = min.call({}, {tMax.get("x"), min.call({}, {tMax.get("y"), tMax.get("z")})});
    return vec2.call({}, {t0, t1});
}

JSValue advanceRay(const JSValue&, const Args&, const Args& captures) {
    const auto& callback = captures[0];
    const auto& positionRay = captures[1];
    const auto& stepSize = captures[2];
    const auto& rayDir = captures[3];
    auto inputs = JSValue::object();
    own(inputs, "positionRay", positionRay);
    own(inputs, "stepSize", stepSize);
    callback.call({}, {inputs});
    invoke(positionRay, "addAssign")({invoke(rayDir, "mul")({stepSize})});
    return {};
}

JSValue raymarchingBox(const JSValue&, const Args& args, const Args& captures) {
    const auto& hit = captures[0];
    const auto vec2 = nativeTSLBaseBinding("vec2");
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto vec4 = nativeTSLBaseBinding("vec4");
    const auto floatNode = nativeTSLBaseBinding("float");
    const auto varying = nativeVaryingNodeBinding("varying");
    const auto cameraPosition = nativeCameraBinding("cameraPosition");
    const auto worldInverse = nativeModelNodeBinding("modelWorldMatrixInverse");
    const auto cameraOrigin = invoke(worldInverse, "mul")({vec4.call({}, {cameraPosition, 1.0})});
    const auto origin = varying.call({}, {vec3.call({}, {cameraOrigin})});
    const auto position = nativePositionBinding("positionGeometry");
    const auto direction = varying.call({}, {invoke(position, "sub")({origin})});
    const auto rayDir = invoke(direction, "normalize")();
    auto hitInputs = JSValue::object();
    own(hitInputs, "orig", origin);
    own(hitInputs, "dir", rayDir);
    const auto bounds = invoke(vec2.call({}, {hit.call({}, {hitInputs})}), "toVar")();
    invoke(invoke(bounds.get("x"), "greaterThan")({bounds.get("y")}), "discard")();
    const auto max = nativeMathNodeBinding("max");
    const auto min = nativeMathNodeBinding("min");
    invoke(bounds, "assign")({vec2.call({}, {max.call({}, {bounds.get("x"), 0.0}), bounds.get("y")})});
    const auto inverseDirection = invoke(invoke(rayDir, "abs")(), "reciprocal")();
    const auto inc = invoke(vec3.call({}, {inverseDirection}), "toVar")();
    const auto shortest = min.call({}, {inc.get("x"), min.call({}, {inc.get("y"), inc.get("z")})});
    const auto stepSize = invoke(floatNode.call({}, {shortest}), "toVar")();
    invoke(stepSize, "divAssign")({floatNode.call({}, {arg(args, 0)})});
    const auto rayOffset = invoke(bounds.get("x"), "mul")({rayDir});
    const auto positionRay = invoke(vec3.call({}, {invoke(origin, "add")({rayOffset})}), "toVar")();
    auto loop = JSValue::object();
    own(loop, "type", "float");
    own(loop, "start", bounds.get("x"));
    own(loop, "end", bounds.get("y"));
    own(loop, "update", stepSize);
    nativeLoopNodeBinding("Loop").call({}, {loop,
        JSValue::function(advanceRay, {arg(args, 1), positionRay, stepSize, rayDir})});
    return {};
}
}

JSValue nativeRaymarchingModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    nativeDiscardModule();
    const auto fn = nativeTSLBaseBinding("Fn");
    const auto body = JSValue::function(hitBox, {nativeTSLBaseBinding("vec3"), nativeTSLBaseBinding("vec2"),
        nativeMathNodeBinding("min"), nativeMathNodeBinding("max")}, "", 1);
    auto layout = JSValue::object();
    own(layout, "orig", "vec3");
    own(layout, "dir", "vec3");
    own(layout, "return", "vec2");
    auto module = JSValue::object();
    own(module, "RaymarchingBox", JSValue::function(raymarchingBox, {fn.call({}, {body, layout})}, "RaymarchingBox", 2));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

void RaymarchingBox(const JSValue& steps, const JSValue& callback) {
    nativeRaymarchingModule().get("RaymarchingBox").call({}, {steps, callback});
}
