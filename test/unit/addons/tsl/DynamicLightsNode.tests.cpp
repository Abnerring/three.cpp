#include "catch.hpp"

#include "core/JSValue.h"
#include "tsl/lighting/DynamicLightsNode.h"

namespace {

JSValue constructor(const char* name) {
    auto value = JSValue::object();
    auto type = JSValue::object();
    type.set("name", name);
    value.set("constructor", type);
    return value;
}

JSValue light(const char* name) {
    auto value = constructor(name);
    value.set("castShadow", false);
    return value;
}

}  // namespace

TEST_CASE("DynamicLightsNode batches supported analytic lights", "[dynamic-lights-node]") {
    const auto ctor = nativeDynamicLightsNodeConstructor();
    REQUIRE(ctor.get("name").strictEquals("DynamicLightsNode"));
    const auto node = ctor.construct();
    REQUIRE(node.get("maxDirectionalLights").strictEquals(8));
    REQUIRE(node.get("maxPointLights").strictEquals(16));
    REQUIRE(node.get("maxSpotLights").strictEquals(16));
    REQUIRE(node.get("maxHemisphereLights").strictEquals(4));
    REQUIRE_FALSE(node.get("hasLights").toBoolean());

    auto lights = JSValue::array();
    auto ambient = light("AmbientLight");
    auto directional = light("DirectionalLight");
    auto unsupported = light("RectAreaLight");
    lights.set(JSValue(0.0), ambient);
    lights.set(JSValue(1.0), directional);
    lights.set(JSValue(2.0), unsupported);

    REQUIRE(node.get("setLights").call(node, {lights}).sameValue(node));
    REQUIRE(node.get("_builtinLights").get("length").strictEquals(1));
    REQUIRE(node.get("_dataNodes").ownPropertyNames().size() == 2);
    REQUIRE(node.get("_dataNodes").get("AmbientLight").get("_lights").get("length").strictEquals(1));
    REQUIRE(node.get("_dataNodes").get("DirectionalLight").get("_lights").get("length").strictEquals(1));
    REQUIRE(node.get("hasLights").toBoolean());
}

TEST_CASE("DynamicLightsNode keeps special and shadowed lights on builtin path", "[dynamic-lights-node]") {
    const auto node = nativeDynamicLightsNodeConstructor().construct();
    auto lights = JSValue::array();
    auto shadowed = light("PointLight");
    shadowed.set("castShadow", true);
    auto projected = light("SpotLight");
    projected.set("isSpotLight", true);
    projected.set("map", JSValue::object());
    lights.set(JSValue(0.0), shadowed);
    lights.set(JSValue(1.0), projected);

    node.get("setLights").call(node, {lights});
    REQUIRE(node.get("_builtinLights").get("length").strictEquals(2));
    REQUIRE(node.get("_dataNodes").ownPropertyNames().empty());
}

TEST_CASE("DynamicLightsNode factory and custom cache key are stable", "[dynamic-lights-node]") {
    auto options = JSValue::object();
    options.set("maxPointLights", 3.0);
    const auto node = nativeDynamicLightsFactory().call({}, {options});
    REQUIRE(node.get("maxPointLights").strictEquals(3));
    REQUIRE(node.get("getBuiltinLights").call(node).get("length").strictEquals(0));
    const auto first = node.get("customCacheKey").call(node).toNumber();
    auto lights = JSValue::array();
    lights.set(JSValue(0.0), light("PointLight"));
    node.get("setLights").call(node, {lights});
    REQUIRE(node.get("customCacheKey").call(node).toNumber() != first);
}
