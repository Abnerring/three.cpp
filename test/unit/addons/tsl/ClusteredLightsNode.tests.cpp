#include "catch.hpp"

#include "core/JSValue.h"
#include "math/Matrix4.h"
#include "tsl/lighting/ClusteredLightsNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"

using namespace UtilityNodeRuntime;

namespace {

JSValue pointLight(double x, double y, double z, double distance = 4.0, bool shadow = false) {
    auto light = JSValue::object();
    light.set("isPointLight", true);
    light.set("castShadow", shadow);
    light.set("distance", distance);
    light.set("decay", 2.0);
    light.set("intensity", 2.0);
    auto color = JSValue::object();
    color.set("r", 1.0);
    color.set("g", 0.5);
    color.set("b", 0.25);
    light.set("color", color);
    auto matrix = nativeMatrix4Constructor().construct();
    invoke(matrix, "makeTranslation")({x, y, z});
    light.set("matrixWorld", matrix);
    return light;
}

}  // namespace

TEST_CASE("ClusteredLightsNode keeps clustered and builtin point lights separate", "[clustered-lights-node]") {
    const auto ctor = nativeClusteredLightsNodeConstructor();
    REQUIRE(ctor.get("name").strictEquals("ClusteredLightsNode"));

    const auto node = ctor.construct();
    REQUIRE(node.get("maxLights").strictEquals(1024));
    REQUIRE(node.get("tileSize").strictEquals(32));
    REQUIRE(node.get("zSlices").strictEquals(24));
    REQUIRE(node.get("maxLightsPerCluster").strictEquals(64));

    auto lights = JSValue::array();
    lights.set(JSValue(0.0), pointLight(0.0, 0.0, -2.0));
    lights.set(JSValue(1.0), pointLight(0.0, 0.0, -4.0, 5.0, true));
    node.get("setLights").call(node, {lights});

    REQUIRE(node.get("clusteredLights").get("length").strictEquals(1));
    REQUIRE(node.get("materialLights").get("length").strictEquals(1));
    REQUIRE(node.get("getBuiltinLights").call(node).get("length").strictEquals(1));
}

TEST_CASE("ClusteredLightsNode factory exposes custom grid settings", "[clustered-lights-node]") {
    const auto node = nativeClusteredLightsFactory().call({}, {17, 16, 8, 12});
    REQUIRE(node.get("maxLights").strictEquals(17));
    REQUIRE(node.get("tileSize").strictEquals(16));
    REQUIRE(node.get("zSlices").strictEquals(8));
    REQUIRE(node.get("maxLightsPerCluster").strictEquals(12));
    REQUIRE(node.get("_chunksPerCluster").strictEquals(3));
    REQUIRE(node.get("updateBeforeType").strictEquals("render"));
}
