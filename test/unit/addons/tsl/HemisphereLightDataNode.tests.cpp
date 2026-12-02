#include "catch.hpp"

#include "core/JSValue.h"
#include "math/Color.h"
#include "math/Matrix4.h"
#include "tsl/lighting/data/HemisphereLightDataNode.h"

namespace {

JSValue hemisphereLight() {
    auto light = JSValue::object();
    light.set("color", nativeColorConstructor().construct({.25, .5, .75}));
    light.set("groundColor", nativeColorConstructor().construct({.1, .2, .3}));
    light.set("intensity", 2.0);
    light.set("matrixWorld", nativeMatrix4Constructor().construct());
    return light;
}

}  // namespace

TEST_CASE("HemisphereLightDataNode stores bounded sky and ground colors", "[hemisphere-light-data-node]") {
    const auto constructor = nativeHemisphereLightDataNodeConstructor();
    REQUIRE(constructor.get("name").strictEquals("HemisphereLightDataNode"));
    const auto node = constructor.construct({JSValue(1.0)});
    REQUIRE(node.get("isHemisphereLightDataNode").strictEquals(true));
    REQUIRE_FALSE(node.get("isCacheable").call(node).toBoolean());

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), hemisphereLight());
    REQUIRE(node.get("setLights").call(node, {lights}).sameValue(node));
    node.get("update").call(node);

    REQUIRE(node.get("countNode").get("value").strictEquals(1));
    const auto sky = node.get("_skyColors").get(JSValue(0.0));
    const auto ground = node.get("_groundColors").get(JSValue(0.0));
    REQUIRE(sky.get("r").toNumber() == Approx(.5));
    REQUIRE(sky.get("g").toNumber() == Approx(1.0));
    REQUIRE(sky.get("b").toNumber() == Approx(1.5));
    REQUIRE(ground.get("r").toNumber() == Approx(.2));
    REQUIRE(ground.get("g").toNumber() == Approx(.4));
    REQUIRE(ground.get("b").toNumber() == Approx(.6));
}
