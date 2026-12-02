#include "catch.hpp"

#include "core/JSValue.h"
#include "math/Vector3.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "tsl/lighting/LightProbeGridNode.h"

namespace {

using namespace UtilityNodeRuntime;

JSValue lightProbeGrid() {
    auto light = JSValue::object();
    auto bounds = JSValue::object();
    bounds.set("min", nativeVector3Constructor().construct({-2.0, -1.0, -3.0}));
    bounds.set("max", nativeVector3Constructor().construct({2.0, 3.0, 5.0}));
    light.set("boundingBox", bounds);
    light.set("resolution", nativeVector3Constructor().construct({4.0, 5.0, 6.0}));
    light.set("intensity", 2.5);
    light.set("falloff", 1.25);
    light.set("texture", JSValue::object());
    return light;
}

}  // namespace

TEST_CASE("LightProbeGridNode updates grid uniforms", "[light-probe-grid-node]") {
    const auto constructor = nativeLightProbeGridNodeConstructor();
    REQUIRE(constructor.get("name").strictEquals("LightProbeGridNode"));
    REQUIRE(constructor.get("type").strictEquals("LightProbeGridNode"));

    const auto node = constructor.construct({lightProbeGrid()});
    REQUIRE(node.get("isAnalyticLightNode").strictEquals(true));
    REQUIRE(node.get("update").isCallable());
    REQUIRE(node.get("setup").isCallable());
    node.get("update").call(node);

    REQUIRE(node.get("_min").get("value").get("x").toNumber() == Approx(-2.0));
    REQUIRE(node.get("_min").get("value").get("y").toNumber() == Approx(-1.0));
    REQUIRE(node.get("_max").get("value").get("z").toNumber() == Approx(5.0));
    REQUIRE(node.get("_resolution").get("value").get("x").toNumber() == Approx(4.0));
    REQUIRE(node.get("_intensity").get("value").toNumber() == Approx(2.5));
    REQUIRE(node.get("_falloff").get("value").toNumber() == Approx(1.25));
}

TEST_CASE("LightProbeGridNode skips setup without baked texture", "[light-probe-grid-node]") {
    auto light = lightProbeGrid();
    light.set("texture", nullptr);
    const auto node = nativeLightProbeGridNodeConstructor().construct({light});
    auto builder = JSValue::object();
    auto context = JSValue::object();
    context.set("irradiance", JSValue::object());
    builder.set("context", context);
    REQUIRE_NOTHROW(node.get("setup").call(node, {builder}));
}
