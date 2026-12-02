#include "catch.hpp"

#include "core/JSValue.h"
#include "tsl/lighting/data/AmbientLightDataNode.h"

namespace {

JSValue light(double r, double g, double b, double intensity) {
    auto color = JSValue::object();
    color.set("r", r);
    color.set("g", g);
    color.set("b", b);
    auto result = JSValue::object();
    result.set("color", color);
    result.set("intensity", intensity);
    return result;
}

} // namespace

TEST_CASE("AmbientLightDataNode batches light colors", "[ambient-light-data-node]") {
    const auto module = nativeAmbientLightDataNodeModule();
    const auto constructor = module.get("default");
    REQUIRE(constructor.isConstructible());
    REQUIRE(constructor.get("name").strictEquals("AmbientLightDataNode"));

    const auto node = constructor.construct();
    REQUIRE(node.get("isAmbientLightDataNode").strictEquals(true));
    const auto cacheMethod = node.get("isCacheable");
    REQUIRE(node.getPrototype().getOwnPropertyDescriptor("isCacheable").has_value());
    REQUIRE(cacheMethod.isCallable());
    REQUIRE(cacheMethod.get("name").strictEquals("isCacheable"));
    const auto cacheResult = cacheMethod.call();
    REQUIRE(cacheResult.type() == JSValue::Type::Boolean);
    REQUIRE_FALSE(cacheResult.toBoolean());

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), light(.25, .5, .75, 2));
    lights.set(JSValue(1.0), light(.1, .2, .3, .5));
    REQUIRE(node.get("setLights").call(node, {lights}).sameValue(node));
    node.get("update").call(node);

    const auto color = node.get("colorNode").get("value");
    REQUIRE(color.get("r").toNumber() == Approx(.55));
    REQUIRE(color.get("g").toNumber() == Approx(1.1));
    REQUIRE(color.get("b").toNumber() == Approx(1.65));
}
