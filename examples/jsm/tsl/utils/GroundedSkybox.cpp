#include "tsl/utils/GroundedSkybox.h"

#include "nodes/accessors/Camera.h"
#include "nodes/accessors/Position.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue diskIntersection(const JSValue&, const Args&, const Args& captures) {
    const auto& camera = captures[0];
    const auto& center = captures[1];
    const auto& normal = captures[2];
    const auto& direction = captures[3];
    const auto& denominator = captures[4];
    const auto& radius = captures[5];
    const auto& candidate = captures[6];
    const auto offset = invoke(invoke(camera, "sub")({center}), "toConst")();
    const auto numerator = invoke(invoke(normal, "dot")({offset}), "negate")();
    const auto distance = invoke(numerator, "div")({denominator});
    const auto t = invoke(distance, "toConst")();
    const auto point = invoke(invoke(offset, "add")({invoke(direction, "mul")({t})}), "toConst")();
    const auto condition = invoke(invoke(point, "dot")({point}), "lessThan")({invoke(radius, "mul")({radius})});
    nativeTSLBaseBinding("If").call({}, {condition, JSValue::function(
        +[](const JSValue&, const Args&, const Args& values) -> JSValue {
            invoke(values[0], "assign")({values[1]});
            return {};
        }, {candidate, t})});
    return {};
}

JSValue projectFromIntersection(const JSValue&, const Args&, const Args& captures) {
    const auto& projected = captures[0];
    const auto& camera = captures[1];
    const auto& direction = captures[2];
    const auto& radius = captures[3];
    const auto& height = captures[4];
    const auto& intersection = captures[5];
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto center = invoke(vec3.call({}, {0, invoke(height, "negate")(), 0}), "toConst")();
    const auto normal = invoke(vec3.call({}, {0, 1, 0}), "toConst")();
    const auto denominator = invoke(invoke(direction, "dot")({normal}), "toConst")();
    const auto candidate = invoke(nativeTSLBaseBinding("float").call({}, {1e6}), "toVar")();
    const auto condition = invoke(denominator, "lessThanEqual")({0});
    nativeTSLBaseBinding("If").call({}, {condition, JSValue::function(diskIntersection,
        {camera, center, normal, direction, denominator, radius, candidate})});
    const auto nearest = nativeMathNodeBinding("min").call({}, {intersection, candidate});
    const auto point = invoke(camera, "add")({invoke(direction, "mul")({nearest})});
    invoke(projected, "assign")({invoke(point, "div")({radius})});
    return {};
}

JSValue project(const JSValue&, const Args& args, const Args& captures) {
    auto iterator = getJSIterator(arg(args, 0));
    const auto radius = stepJSIterator(iterator).value_or(JSValue{});
    const auto height = iterator.done ? JSValue{} : stepJSIterator(iterator).value_or(JSValue{});
    if (!iterator.done) closeJSIterator(iterator);
    const auto& world = captures[0];
    const auto& cameraPosition = captures[1];
    const auto ray = invoke(world, "sub")({cameraPosition});
    const auto direction = invoke(invoke(ray, "normalize")(), "toConst")();
    const auto camera = invoke(cameraPosition, "toVar")();
    invoke(camera.get("y"), "subAssign")({height});
    const auto b = invoke(invoke(camera, "dot")({direction}), "toConst")();
    const auto c = invoke(invoke(invoke(camera, "dot")({camera}), "sub")({invoke(radius, "mul")({radius})}),
        "toConst")();
    const auto discriminant = invoke(invoke(invoke(b, "mul")({b}), "sub")({c}), "toConst")();
    const auto nonnegative = invoke(discriminant, "greaterThanEqual")({0});
    const auto intersection = invoke(nonnegative, "select")({invoke(invoke(discriminant, "sqrt")(), "sub")({b}), -1});
    const auto projected = invoke(nativeTSLBaseBinding("vec3").call({}, {0, 1, 0}), "toVar")();
    const auto condition = invoke(intersection, "greaterThan")({0});
    nativeTSLBaseBinding("If").call({}, {condition, JSValue::function(projectFromIntersection,
        {projected, camera, direction, radius, height, intersection})});
    return projected;
}
}

JSValue nativeGroundedSkyboxModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    // Import min even before the first projection to initialize math chaining.
    nativeMathNodeBinding("min");
    const auto body = JSValue::function(project, {nativePositionBinding("positionWorld"), nativeCameraBinding("cameraPosition")}, "", 1);
    auto module = JSValue::object();
    own(module, "getGroundProjectedNormal", nativeTSLBaseBinding("Fn").call({}, {body}));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue getGroundProjectedNormal(const JSValue& radiusNode, const JSValue& heightNode) {
    return nativeGroundedSkyboxModule().get("getGroundProjectedNormal").call({}, {radiusNode, heightNode});
}
