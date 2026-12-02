#include "catch.hpp"

#include "core/JSValue.h"
#include "math/Color.h"
#include "math/Matrix4.h"
#include "tsl/lighting/data/DirectionalLightDataNode.h"

namespace {

JSValue directionalLight(double r, double g, double b, double intensity) {
    auto light = JSValue::object();
    auto color = nativeColorConstructor().construct({r, g, b});
    light.set("color", color);
    light.set("intensity", intensity);
    light.set("matrixWorld", nativeMatrix4Constructor().construct());
    auto target = JSValue::object();
    target.set("matrixWorld", nativeMatrix4Constructor().construct());
    light.set("target", target);
    return light;
}

}  // namespace

TEST_CASE("DirectionalLightDataNode stores bounded dynamic light data", "[directional-light-data-node]") {
    const auto constructor = nativeDirectionalLightDataNodeConstructor();
    REQUIRE(constructor.get("name").strictEquals("DirectionalLightDataNode"));

    const auto node = constructor.construct({JSValue(1.0)});
    REQUIRE(node.get("isDirectionalLightDataNode").strictEquals(true));
    REQUIRE_FALSE(node.get("isCacheable").call(node).toBoolean());
    REQUIRE(node.get("maxCount").strictEquals(1));

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), directionalLight(.25, .5, .75, 2.0));
    lights.set(JSValue(1.0), directionalLight(.1, .2, .3, .5));
    REQUIRE(node.get("setLights").call(node, {lights}).sameValue(node));
    REQUIRE(node.get("_lights").get("length").strictEquals(2));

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
}
