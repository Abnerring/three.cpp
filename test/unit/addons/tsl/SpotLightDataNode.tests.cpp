#include "catch.hpp"

#include <cmath>

#include "core/JSValue.h"
#include "math/Color.h"
#include "math/Matrix4.h"
#include "tsl/lighting/data/SpotLightDataNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {

using namespace UtilityNodeRuntime;

JSValue spotLight() {
    auto light = JSValue::object();
    light.set("color", nativeColorConstructor().construct({.25, .5, .75}));
    light.set("intensity", 2.0);
    light.set("distance", 10.0);
    light.set("decay", 2.0);
    light.set("angle", 0.5);
    light.set("penumbra", 0.25);

    auto matrixWorld = nativeMatrix4Constructor().construct();
    invoke(matrixWorld, "makeTranslation")({1.0, 2.0, 3.0});
    light.set("matrixWorld", matrixWorld);

    auto target = JSValue::object();
    auto targetMatrix = nativeMatrix4Constructor().construct();
    invoke(targetMatrix, "makeTranslation")({1.0, 2.0, 2.0});
    target.set("matrixWorld", targetMatrix);
    light.set("target", target);
    return light;
}

}  // namespace

TEST_CASE("SpotLightDataNode stores bounded dynamic spot light data", "[spot-light-data-node]") {
    const auto constructor = nativeSpotLightDataNodeConstructor();
    REQUIRE(constructor.get("name").strictEquals("SpotLightDataNode"));

    const auto node = constructor.construct({JSValue(1.0)});
    REQUIRE(node.get("isSpotLightDataNode").strictEquals(true));
    REQUIRE_FALSE(node.get("isCacheable").call(node).toBoolean());
    REQUIRE(node.get("maxCount").strictEquals(1));

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), spotLight());
    REQUIRE(node.get("setLights").call(node, {lights}).sameValue(node));

    auto camera = JSValue::object();
    camera.set("matrixWorldInverse", nativeMatrix4Constructor().construct());
    auto frame = JSValue::object();
    frame.set("camera", camera);
    node.get("update").call(node, {frame});

    REQUIRE(node.get("countNode").get("value").strictEquals(1));
    const auto color = node.get("_colors").get(JSValue(0.0));
    REQUIRE(color.get("r").toNumber() == Approx(.5));
    REQUIRE(color.get("g").toNumber() == Approx(1.0));
    REQUIRE(color.get("b").toNumber() == Approx(1.5));

    const auto position = node.get("_positionsAndCutoff").get(JSValue(0.0));
    REQUIRE(position.get("x").toNumber() == Approx(1.0));
    REQUIRE(position.get("y").toNumber() == Approx(2.0));
    REQUIRE(position.get("z").toNumber() == Approx(3.0));
    REQUIRE(position.get("w").toNumber() == Approx(10.0));

    const auto direction = node.get("_directionsAndDecay").get(JSValue(0.0));
    REQUIRE(direction.get("x").toNumber() == Approx(0.0));
    REQUIRE(direction.get("y").toNumber() == Approx(0.0));
    REQUIRE(direction.get("z").toNumber() == Approx(1.0));
    REQUIRE(direction.get("w").toNumber() == Approx(2.0));

    const auto cone = node.get("_cones").get(JSValue(0.0));
    REQUIRE(cone.get("x").toNumber() == Approx(std::cos(.5)));
    REQUIRE(cone.get("y").toNumber() == Approx(std::cos(.5 * .75)));
}
