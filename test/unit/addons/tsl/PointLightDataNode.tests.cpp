#include "catch.hpp"

#include "core/JSValue.h"
#include "math/Color.h"
#include "math/Matrix4.h"
#include "math/Vector4.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "tsl/lighting/data/PointLightDataNode.h"

namespace {

using namespace UtilityNodeRuntime;

JSValue pointLight() {
    auto light = JSValue::object();
    light.set("color", nativeColorConstructor().construct({.25, .5, .75}));
    light.set("intensity", 2.0);
    light.set("distance", 7.0);
    light.set("decay", 2.0);
    light.set("matrixWorld", nativeMatrix4Constructor().construct());
    invoke(light.get("matrixWorld"), "makeTranslation")({1.0, 2.0, 3.0});
    return light;
}

}  // namespace

TEST_CASE("Point light batches preserve the configured numeric capacity", "[point-light-data-node]") {
    const auto capacity = GENERATE(-1.0, 1.5);
    const auto node = nativePointLightDataNodeConstructor().construct({capacity});
    REQUIRE(node.get("_colors").length() == (capacity < 0 ? 0 : 2));
    auto lights = JSValue::array();
    invoke(lights, "push")({pointLight(), pointLight()});
    invoke(node, "setLights")({lights});
    auto frame = JSValue::object(), camera = JSValue::object();
    camera.set("matrixWorldInverse", nativeMatrix4Constructor().construct());
    frame.set("camera", camera);
    invoke(node, "update")({frame});
    REQUIRE(node.get("countNode").get("value").strictEquals(capacity));
}

TEST_CASE("PointLightDataNode stores bounded color, position, cutoff, and decay", "[point-light-data-node]") {
    const auto constructor = nativePointLightDataNodeConstructor();
    REQUIRE(constructor.get("name").strictEquals("PointLightDataNode"));
    const auto node = constructor.construct({JSValue(1.0)});
    REQUIRE(node.get("isPointLightDataNode").strictEquals(true));
    REQUIRE_FALSE(node.get("isCacheable").call(node).toBoolean());

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), pointLight());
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
    REQUIRE(position.get("w").toNumber() == Approx(7.0));
    REQUIRE(node.get("_decays").get(JSValue(0.0)).get("x").toNumber() == Approx(2.0));
}
