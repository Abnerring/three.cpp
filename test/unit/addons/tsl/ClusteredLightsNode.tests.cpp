#include "catch.hpp"

#include "core/JSValue.h"
#include "lighting/ClusteredLighting.h"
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

TEST_CASE("ClusteredLighting caches per scene and restores nested light selections", "[clustered-lights-node]") {
    Lighting standard;
    ClusteredLighting clustered(8, 16, 4, 2);
    const auto ctor = nativeClusteredLightingBinding("ClusteredLighting");
    REQUIRE(ctor.getPrototype().sameValue(nativeLightingConstructor()));
    const auto defaults = ctor.construct();
    REQUIRE(defaults.get("enabled").strictEquals(true));
    REQUIRE(defaults.get("maxLights").strictEquals(1024));
    REQUIRE(defaults.get("tileSize").strictEquals(32));
    REQUIRE(defaults.get("zSlices").strictEquals(24));
    REQUIRE(defaults.get("maxLightsPerCluster").strictEquals(64));
    auto scene = JSValue::object(), group = JSValue::object(), mesh = JSValue::object();
    scene.set("isScene", true);
    group.set("isGroup", true);
    const auto node = clustered.getNode(scene);
    REQUIRE(node.get("constructor").sameValue(nativeClusteredLightsNodeConstructor()));
    REQUIRE(node.get("maxLightsPerCluster").strictEquals(2));
    REQUIRE(node.sameValue(clustered.getNode(scene)));
    REQUIRE_FALSE(node.sameValue(standard.getNode(scene)));
    REQUIRE(clustered.getNode(mesh).sameValue(standard.getNode(mesh)));

    clustered.object().set("tileSize", 32);
    const auto groupNode = clustered.getNode(group);
    REQUIRE_FALSE(groupNode.sameValue(node));
    REQUIRE(groupNode.get("tileSize").strictEquals(32));
    REQUIRE(node.get("tileSize").strictEquals(16));

    const auto original = invoke(node, "getLights")();
    auto outer = JSValue::array(), inner = JSValue::array();
    invoke(outer, "push")({pointLight(0, 0, -2)});
    invoke(inner, "push")({pointLight(0, 0, -4, 8, true)});
    REQUIRE(invoke(clustered.createNode(inner), "getLights")().sameValue(inner));
    clustered.beginRender(scene);
    invoke(node, "setLights")({outer});
    clustered.beginRender(scene);
    invoke(node, "setLights")({inner});
    clustered.finishRender(scene);
    REQUIRE(invoke(node, "getLights")().sameValue(outer));
    REQUIRE(node.get("clusteredLights").get(JSValue(0)).sameValue(outer.get(JSValue(0))));
    clustered.finishRender(scene);
    REQUIRE(invoke(node, "getLights")().sameValue(original));
    REQUIRE(node.get("clusteredLights").length() == 0);
    REQUIRE(clustered.object().get("_cache").length() == 0);
}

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

TEST_CASE("ClusteredLightsNode constructor exposes custom grid settings", "[clustered-lights-node]") {
    const auto node = nativeClusteredLightsNodeConstructor().construct({17, 16, 8, 12});
    REQUIRE(node.get("maxLights").strictEquals(17));
    REQUIRE(node.get("tileSize").strictEquals(16));
    REQUIRE(node.get("zSlices").strictEquals(8));
    REQUIRE(node.get("maxLightsPerCluster").strictEquals(12));
    REQUIRE(node.get("_chunksPerCluster").strictEquals(3));
    REQUIRE(node.get("updateBeforeType").strictEquals("render"));
}

TEST_CASE("Clustered lights preserve source proxy argument conversion", "[clustered-lights-node]") {
    const auto factory = nativeClusteredLightsFactory();
    REQUIRE(factory.call().get("maxLights").strictEquals(1024));
    const auto proxy = factory.call({}, {17, 16, 8, 12});
    REQUIRE(proxy.get("maxLights").get("value").strictEquals(17));
    REQUIRE(std::isnan(proxy.get("_chunksPerCluster").toNumber()));
    REQUIRE(proxy.get("_lightsTexture").get("image").get("width").strictEquals(0));
}

TEST_CASE("Clustered light depth sort, texture rows and slice ranges match the pinned renderer",
          "[clustered-lights-node]") {
    const auto capacity = GENERATE(2, 3);
    auto node = nativeClusteredLightsNodeConstructor().construct({capacity, 16, 2, 8});
    auto camera = JSValue::object();
    camera.set("matrixWorldInverse", nativeMatrix4Constructor().construct());
    camera.set("near", 1);
    camera.set("far", 16);
    auto lights = JSValue::array();
    invoke(lights, "push")({pointLight(1, 0, -2, 1), pointLight(2, 0, -8, 1), pointLight(3, 0, -8, 1)});
    invoke(node, "setLights")({lights});
    const auto order = node.get("_lightSortOrder");
    const auto update = [&] { invoke(node, "_updateLightsTexture")({camera}); };
    update();
    const auto numbers = [](const JSValue& array) {
        std::vector<double> values;
        for (unsigned i = 0; i < array.get("length").toNumber(); ++i)
            values.push_back(array.get(JSValue(i)).toNumber());
        return values;
    };
    const auto texture = node.get("_lightsTexture");
    const auto ranges = node.get("_zSliceRangesData");
    REQUIRE(node.get("_lightsCount").get("value").strictEquals(3));
    if (capacity == 3) {
        REQUIRE(numbers(order) == std::vector<double>{1, 2, 0});
        REQUIRE(numbers(texture.get("image").get("data")) == std::vector<double>{
            2,0,-8,1, 3,0,-8,1, 1,0,-2,1, 2,1,.5,2, 2,1,.5,2, 2,1,.5,2});
        REQUIRE(numbers(ranges) == std::vector<double>{2,3,0,0, 0,2,0,0});
    } else {
        // The third position spills into the second texture row. Further writes
        // outside the Float32Array are ignored by the original implementation.
        REQUIRE(numbers(order) == std::vector<double>{1, 0, 2});
        REQUIRE(numbers(texture.get("image").get("data")) == std::vector<double>{
            2,0,-8,1, 1,0,-2,1, 3,0,-8,1, 2,1,.5,2});
        REQUIRE(numbers(ranges) == std::vector<double>{1,2,0,0, 0,1,0,0});
    }

    camera.set("near", 0);
    update();
    REQUIRE(numbers(ranges) == std::vector<double>(8, 0));
    invoke(node, "setLights")({JSValue::array()});
    update();
    REQUIRE(node.get("_lightSortOrder").sameValue(order));
    REQUIRE(order.length() == 0);
    REQUIRE(texture.get("version").strictEquals(3));
    REQUIRE(node.get("_zSliceRangesTexture").get("version").strictEquals(3));
}

TEST_CASE("Clustered lights resize replaces storage only when the grid outgrows it",
          "[clustered-lights-node]") {
    const auto node = nativeClusteredLightsNodeConstructor().construct({8, 16, 2, 8});
    REQUIRE(invoke(node, "setSize")({17, 8}).sameValue(node));
    const auto firstCompute = node.get("_compute");
    const auto storage = node.get("_lightIndexes");
    const auto oldAttribute = storage.get("value");
    auto calls = JSValue::array();
    const auto observer = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        return invoke(captures[0], "push")({1});
    }, {calls});
    invoke(oldAttribute, "addEventListener")({"dispose", observer});
    REQUIRE(node.get("_bufferSize").get("width").strictEquals(32));
    REQUIRE(node.get("_bufferSize").get("height").strictEquals(16));
    invoke(node, "setSize")({32, 16});
    REQUIRE(node.get("_compute").sameValue(firstCompute));
    invoke(node, "setSize")({8, 8});
    REQUIRE_FALSE(node.get("_compute").sameValue(firstCompute));
    REQUIRE(node.get("_lightIndexes").sameValue(storage));
    REQUIRE(calls.length() == 0);
    invoke(node, "setSize")({64, 32});
    REQUIRE_FALSE(node.get("_lightIndexes").sameValue(storage));
    REQUIRE(calls.length() == 1);
}
