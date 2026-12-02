#include "tsl/lighting/ClusteredLightsNode.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "core/NativeArray.h"
#include "constants.h"
#include "nodes/accessors/Arrays.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/core/IndexNode.h"
#include "nodes/core/NodeUtils.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/gpgpu/ComputeNode.h"
#include "nodes/lighting/LightsNode.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/lighting/PointLightNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/LoopNode.h"
#include "textures/DataTexture.h"
#include "textures/TextureSource.h"

namespace {

using namespace LightingNodeRuntime;

JSWeakValue& lexical() {
    static thread_local JSWeakValue weak;
    return weak;
}

JSValue asNumber(const JSValue& value, double fallback) {
    return value.isUndefined() ? JSValue(fallback) : value;
}

JSValue asInt(const JSValue& value, int fallback) {
    return asNumber(value, fallback);
}

JSValue uniformValue(const JSValue& value, const JSValue& type = {}) {
    if (type.isUndefined()) return nativeUniformFactory().call({}, {value});
    return nativeUniformFactory().call({}, {value, type});
}

JSValue setName(const JSValue& node, const char* name) {
    return invoke(node, "setName")({JSValue(name)});
}

JSValue directLight(const JSValue& color, const JSValue& lightVector, const JSValue& distance,
                   const JSValue& decay) {
    auto input = JSValue::object(nullptr);
    input.set("color", color);
    input.set("lightVector", lightVector);
    input.set("cutoffDistance", distance);
    input.set("decayExponent", decay);
    return nativeDirectPointLight().call({}, {input});
}

JSValue elementAt(const JSValue& array, std::size_t index) {
    return array.get(JSValue(static_cast<double>(index)));
}

void setArrayElement(JSValue& array, std::size_t index, double value) {
    array.set(JSValue(static_cast<double>(index)), JSValue(value));
}

JSValue customCacheKey(const JSValue& self, const Args&, const Args&) {
    const auto compute = self.get("_compute");
    const auto computeKey = compute.isNull() || compute.isUndefined()
                                ? JSValue(0.0)
                                : invoke(compute, "getCacheKey")();
    const auto base = nativeLightsNodeConstructor().get("prototype").get("customCacheKey");
    return computeKey.toNumber() + base.call(self).toNumber();
}

void updateLightsTexture(const JSValue& self, const JSValue& camera) {
    auto lightsTexture = self.get("_lightsTexture");
    const auto lights = self.get("clusteredLights");
    const auto count = lights.length();
    const auto maxLights = static_cast<std::size_t>(self.get("maxLights").toNumber());
    auto data = lightsTexture.get("image").get("data");
    const auto lineSize = static_cast<std::size_t>(lightsTexture.get("image").get("width").toNumber()) * 4;

    self.get("_lightsCount").set("value", JSValue(static_cast<double>(count)));

    auto viewZ = self.get("_lightViewZ");
    auto order = self.get("_lightSortOrder");
    order.set("length", JSValue(0.0));

    auto vector = nativeVector3Constructor().construct();
    const auto inverse = camera.get("matrixWorldInverse");
    for (unsigned i = 0; i < count && i < maxLights; ++i) {
        const auto light = elementAt(lights, i);
        invoke(vector, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(vector, "applyMatrix4")({inverse});
        setArrayElement(viewZ, i, vector.get("z").toNumber());
        order.set(JSValue(static_cast<double>(i)), JSValue(static_cast<double>(i)));
    }
    order.set("length", JSValue(static_cast<double>(std::min<unsigned>(count, maxLights))));

    std::vector<unsigned> sorted;
    sorted.reserve(std::min<unsigned>(count, maxLights));
    for (unsigned i = 0; i < count && i < maxLights; ++i) sorted.push_back(i);
    std::stable_sort(sorted.begin(), sorted.end(), [&](unsigned a, unsigned b) {
        return elementAt(viewZ, a).toNumber() < elementAt(viewZ, b).toNumber();
    });

    for (std::size_t i = 0; i < sorted.size(); ++i) {
        const auto light = elementAt(lights, sorted[i]);
        invoke(vector, "setFromMatrixPosition")({light.get("matrixWorld")});
        const auto offset = i * 4;
        setArrayElement(data, offset + 0, vector.get("x").toNumber());
        setArrayElement(data, offset + 1, vector.get("y").toNumber());
        setArrayElement(data, offset + 2, vector.get("z").toNumber());
        setArrayElement(data, offset + 3, light.get("distance").toNumber());

        const auto color = light.get("color");
        setArrayElement(data, lineSize + offset + 0,
                        color.get("r").toNumber() * light.get("intensity").toNumber());
        setArrayElement(data, lineSize + offset + 1,
                        color.get("g").toNumber() * light.get("intensity").toNumber());
        setArrayElement(data, lineSize + offset + 2,
                        color.get("b").toNumber() * light.get("intensity").toNumber());
        setArrayElement(data, lineSize + offset + 3, light.get("decay").toNumber());
    }
    lightsTexture.set("needsUpdate", true);

    auto zRanges = self.get("_zSliceRangesData");
    auto zTexture = self.get("_zSliceRangesTexture");
    const auto nearValue = camera.get("near").toNumber();
    const auto farValue = camera.get("far").toNumber();
    const auto slices = static_cast<unsigned>(self.get("zSlices").toNumber());
    const auto ratio = nearValue == 0.0 ? 1.0 : farValue / nearValue;

    for (unsigned z = 0; z < slices; ++z) {
        const double sliceNear = -(nearValue * std::pow(ratio, static_cast<double>(z) / slices));
        const double sliceFar = -(nearValue * std::pow(ratio, static_cast<double>(z + 1) / slices));
        unsigned rangeStart = static_cast<unsigned>(sorted.size());
        unsigned rangeEnd = 0;
        for (unsigned i = 0; i < sorted.size(); ++i) {
            const auto light = elementAt(lights, sorted[i]);
            const auto vz = elementAt(viewZ, sorted[i]).toNumber();
            const auto distance = light.get("distance").toNumber();
            const auto radius = distance > 0.0 ? distance : farValue;
            if (vz + radius >= sliceFar && vz - radius <= sliceNear) {
                rangeStart = std::min(rangeStart, i);
                rangeEnd = std::max(rangeEnd, i + 1);
            }
        }
        if (rangeStart >= sorted.size()) {
            rangeStart = 0;
            rangeEnd = 0;
        }
        setArrayElement(zRanges, z * 4, rangeStart);
        setArrayElement(zRanges, z * 4 + 1, rangeEnd);
    }
    zTexture.set("needsUpdate", true);
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    const auto lights = arg(args, 0, JSValue::array());
    auto material = self.get("materialLights");
    auto clustered = self.get("clusteredLights");
    material.set("length", JSValue(0.0));
    clustered.set("length", JSValue(0.0));

    for (unsigned i = 0; i < lights.length(); ++i) {
        const auto light = elementAt(lights, i);
        if (light.get("isPointLight").strictEquals(true) &&
            !light.get("castShadow").strictEquals(true)) {
            clustered.set(clustered.length(), light);
        } else {
            material.set(material.length(), light);
        }
    }

    return nativeLightsNodeConstructor().get("prototype").get("setLights").call(self, {lights});
}

JSValue getBuiltinLights(const JSValue& self, const Args&, const Args&) {
    return self.get("materialLights");
}

JSValue getTile(const JSValue& self, const JSValue& element) {
    auto slot = nativeTSLBaseBinding("int").call({}, {element});
    const auto stride = nativeTSLBaseBinding("int").call({}, {4.0});
    const auto chunkOffset = invoke(slot, "div")({stride});
    const auto index = invoke(
        invoke(self.get("_screenClusterIndex"), "mul")({nativeTSLBaseBinding("int").call({}, {self.get("_chunksPerCluster")})}),
        "add")({chunkOffset});
    const auto chunk = self.get("_lightIndexes").get("element").call(self.get("_lightIndexes"), {index});
    return invoke(chunk, "element")({invoke(slot, "mod")({stride})});
}

JSValue getLightData(const JSValue& self, const JSValue& index) {
    const auto intNode = nativeTSLBaseBinding("int");
    const auto ivec2 = nativeTSLBaseBinding("ivec2");
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto idx = intNode.call({}, {index});
    const auto dataA = load.call({}, {self.get("_lightsTexture"), ivec2.call({}, {idx, 0.0})});
    const auto dataB = load.call({}, {self.get("_lightsTexture"), ivec2.call({}, {idx, 1.0})});
    auto result = JSValue::object(nullptr);
    result.set("position", dataA.get("xyz"));
    result.set("viewPosition", invoke(self.get("_cameraViewMatrix"), "mul")({
                                      nativeTSLBaseBinding("vec4").call({}, {dataA.get("xyz"), 1.0})})
                                      .get("xyz"));
    result.set("distance", dataA.get("w"));
    result.set("color", dataB.get("rgb"));
    result.set("decay", dataB.get("w"));
    return result;
}

JSValue clusterLightCount(const JSValue& self, const Args& args, const Args&) {
    const auto intNode = nativeTSLBaseBinding("int");
    const auto count = invoke(intNode.call({}, {0.0}), "toVar")();
    const auto debugSlice = intNode.call({}, {arg(args, 0, -1.0)});
    const auto debugIndex = invoke(self.get("_screenClusterIndex"), "toVar")();
    const auto screenTile = invoke(invoke(nativeScreenNodeBinding("screenCoordinate"), "div")({self.get("tileSize")}), "floor")();
    const auto grid = self.get("_gridDimensions").get("value");
    const auto nx = intNode.call({}, {grid.get("x")});
    const auto ny = intNode.call({}, {grid.get("y")});
    const auto tileIndex = invoke(intNode.call({}, {screenTile.get("x")}), "add")({
        invoke(intNode.call({}, {screenTile.get("y")}), "mul")({nx})});
    const auto debugIndexValue = invoke(tileIndex, "add")({
        invoke(debugSlice, "mul")({invoke(nx, "mul")({ny})})});
    const auto ifBody = JSValue::function(
        +[](const JSValue&, const Args&, const Args& c) -> JSValue {
            return invoke(c[0], "assign")({c[1]});
        }, {debugIndex, debugIndexValue}, "", 0);
    nativeTSLBaseBinding("If").call({}, {invoke(debugSlice, "greaterThanEqual")({intNode.call({}, {0.0})}), ifBody});

    const auto body = JSValue::function(
        +[](const JSValue&, const Args& bodyArgs, const Args& c) -> JSValue {
            const auto element = c[5].call({}, {arg(bodyArgs, 0).get("i")});
            const auto stride = c[5].call({}, {4.0});
            const auto chunk = invoke(element, "div")({stride});
            const auto storageIndex = invoke(invoke(c[0], "mul")({c[1]}), "add")({chunk});
            const auto light = invoke(c[2].get("element").call(c[2], {storageIndex}), "element")({invoke(element, "mod")({stride})});
            const auto stop = JSValue::function(
                +[](const JSValue&, const Args&, const Args& c2) -> JSValue { return c2[0].call({}, {}); },
                {c[4]}, "", 0);
            const auto result = c[3].call({}, {invoke(light, "equal")({0}), stop});
            invoke(c[6], "addAssign")({1});
            return result;
        },
        {debugIndex, JSValue(self.get("_chunksPerCluster")), self.get("_lightIndexes"), nativeTSLBaseBinding("If"), nativeLoopNodeBinding("Break"), intNode, count}, "", 1);
    nativeLoopNodeBinding("Loop").call({}, {self.get("maxLightsPerCluster"), body});
    return count;
}

JSValue updateBefore(const JSValue& self, const Args& args, const Args&) {
    const auto frame = arg(args, 0);
    const auto renderer = frame.get("renderer");
    const auto camera = frame.get("camera");
    invoke(self, "_updateProgram")({renderer});
    updateLightsTexture(self, camera);
    self.get("_cameraNear").set("value", camera.get("near"));
    self.get("_cameraFar").set("value", camera.get("far"));
    self.get("_cameraViewMatrix").set("value", camera.get("matrixWorldInverse"));
    self.get("_cameraProjectionMatrix").set("value", camera.get("projectionMatrix"));
    invoke(renderer, "compute")({self.get("_compute")});
    return {};
}

JSValue updateProgram(const JSValue& self, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto size = nativeVector2Constructor().construct();
    invoke(renderer, "getDrawingBufferSize")({size});
    const auto tile = self.get("tileSize").toNumber();
    const auto fit = [&](double value) { return std::ceil(value / tile) * tile; };
    const auto width = fit(size.get("x").toNumber());
    const auto height = fit(size.get("y").toNumber());
    const auto buffer = self.get("_bufferSize");
    if (buffer.isNull() || buffer.get("x").toNumber() != width || buffer.get("y").toNumber() != height)
        invoke(self, "_create")({width, height});
    return {};
}

JSValue create(const JSValue& self, const Args& args, const Args&) {
    const auto width = arg(args, 0).toNumber();
    const auto height = arg(args, 1).toNumber();
    const auto tileSize = self.get("tileSize").toNumber();
    const auto zSlices = static_cast<int>(self.get("zSlices").toNumber());
    const auto maxLights = static_cast<int>(self.get("maxLights").toNumber());
    const auto maxPerCluster = static_cast<int>(self.get("maxLightsPerCluster").toNumber());
    const auto chunks = static_cast<int>(self.get("_chunksPerCluster").toNumber());
    const auto nx = static_cast<int>(std::floor(width / tileSize));
    const auto ny = static_cast<int>(std::floor(height / tileSize));
    const auto clusterCount = nx * ny * zSlices;
    auto target = self;

    self.get("_gridDimensions").get("value").get("x");
    invoke(self.get("_gridDimensions").get("value"), "set")({nx, ny});

    const auto oldCompute = self.get("_compute");
    if (!oldCompute.isNull() && !oldCompute.isUndefined()) invoke(oldCompute, "dispose")();

    auto lightIndexes = self.get("_lightIndexes");
    const auto needed = static_cast<std::size_t>(clusterCount) * chunks * 4;
    if (lightIndexes.isNull() || lightIndexes.get("value").get("array").get("length").toNumber() < needed) {
        const auto storage = NativeArray_detail::wrap(Int32Array(needed));
        lightIndexes = nativeArraysBinding("attributeArray").call({}, {storage, "ivec4"});
        setName(lightIndexes, "lightIndexes");
    }

    auto computeBody = JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto nx = captures[1];
            const auto ny = captures[2];
            const auto nz = captures[3];
            const auto chunks = captures[4];
            const auto maxLights = captures[5];
            const auto lightIndexes = captures[6];
            const auto lightData = captures[7];
            const auto ranges = captures[8];
            const auto viewMatrix = captures[9];
            const auto nearValue = captures[10];
            const auto farValue = captures[11];
            const auto instance = captures[12];
            const auto intNode = captures[13];
            const auto floatNode = captures[14];
            const auto vec3 = captures[15];
            const auto ivec2 = captures[16];
            const auto ivec4 = captures[17];
            const auto textureLoad = captures[18];
            const auto loop = captures[19];
            const auto ifNode = captures[20];
            const auto ret = captures[21];
            const auto minNode = captures[22];
            const auto maxNode = captures[23];
            const auto powNode = captures[24];
            const auto dotNode = captures[25];
            const auto projectionMatrix = captures[26];

            const auto getData = [&](const JSValue& index) {
                const auto a = textureLoad.call({}, {lightData, ivec2.call({}, {index, 0.0})});
                const auto b = textureLoad.call({}, {lightData, ivec2.call({}, {index, 1.0})});
                auto r = JSValue::object(nullptr);
                r.set("viewPosition", invoke(viewMatrix, "mul")({
                    nativeTSLBaseBinding("vec4").call({}, {a.get("xyz"), 1.0})}).get("xyz"));
                r.set("distance", a.get("w"));
                return r;
            };

            const double nxValue = nx.toNumber();
            const double nyValue = ny.toNumber();
            const double nzValue = nz.toNumber();
            const auto cx = invoke(instance, "mod")({nx});
            const auto cy = invoke(invoke(instance, "div")({nx}), "mod")({ny});
            const auto cz = invoke(instance, "div")({JSValue(nxValue * nyValue)});
            const auto one = floatNode.call({}, {1.0});
            const auto ndcXmin = invoke(invoke(floatNode.call({}, {cx}), "mul")({2.0 / nxValue}), "sub")({one});
            const auto ndcXmax = invoke(invoke(floatNode.call({}, {invoke(cx, "add")({1.0})}), "mul")({2.0 / nxValue}), "sub")({one});
            const auto ndcYmax = invoke(one, "sub")({invoke(floatNode.call({}, {cy}), "mul")({2.0 / nyValue})});
            const auto ndcYmin = invoke(one, "sub")({invoke(floatNode.call({}, {invoke(cy, "add")({1.0})}), "mul")({2.0 / nyValue})});
            const auto ratio = invoke(farValue, "div")({nearValue});
            const auto zNear = invoke(invoke(nearValue, "mul")({powNode.call({}, {ratio, invoke(floatNode.call({}, {cz}), "mul")({1.0 / nzValue})})}), "negate")();
            const auto zFar = invoke(invoke(nearValue, "mul")({powNode.call({}, {ratio, invoke(floatNode.call({}, {invoke(cz, "add")({1.0})}), "mul")({1.0 / nzValue})})}), "negate")();
            const auto projectionColumn0 = projectionMatrix.get("element").call(projectionMatrix, {0.0});
            const auto projectionColumn1 = projectionMatrix.get("element").call(projectionMatrix, {1.0});
            const auto invX = invoke(one, "div")({projectionColumn0.get("element").call(projectionColumn0, {0.0})});
            const auto invY = invoke(one, "div")({projectionColumn1.get("element").call(projectionColumn1, {1.0})});
            const auto minX = minNode.call({}, {invoke(ndcXmin, "mul")({invoke(invoke(zNear, "negate")(), "mul")({invX})}), invoke(ndcXmin, "mul")({invoke(invoke(zFar, "negate")(), "mul")({invX})})});
            const auto maxX = maxNode.call({}, {invoke(ndcXmax, "mul")({invoke(invoke(zNear, "negate")(), "mul")({invX})}), invoke(ndcXmax, "mul")({invoke(invoke(zFar, "negate")(), "mul")({invX})})});
            const auto minY = minNode.call({}, {invoke(ndcYmin, "mul")({invoke(invoke(zNear, "negate")(), "mul")({invY})}), invoke(ndcYmin, "mul")({invoke(invoke(zFar, "negate")(), "mul")({invY})})});
            const auto maxY = maxNode.call({}, {invoke(ndcYmax, "mul")({invoke(invoke(zNear, "negate")(), "mul")({invY})}), invoke(ndcYmax, "mul")({invoke(invoke(zFar, "negate")(), "mul")({invY})})});
            const auto aabbMin = vec3.call({}, {minX, minY, zFar});
            const auto aabbMax = vec3.call({}, {maxX, maxY, zNear});

            const auto clusterChunk = [&](const JSValue& chunkIndex) {
                const auto index = invoke(invoke(instance, "mul")({intNode.call({}, {chunks})}), "add")({chunkIndex});
                return lightIndexes.get("element").call(lightIndexes, {index});
            };
            const auto clusterSlot = [&](const JSValue& slotIndex) {
                const auto slot = intNode.call({}, {slotIndex});
                const auto chunkOffset = invoke(slot, "div")({intNode.call({}, {4.0})});
                const auto index = invoke(invoke(instance, "mul")({intNode.call({}, {chunks})}), "add")({chunkOffset});
                return invoke(lightIndexes.get("element").call(lightIndexes, {index}), "element")({
                    invoke(slot, "mod")({intNode.call({}, {4.0})})});
            };

            const auto clearBody = JSValue::function(
                +[](const JSValue&, const Args& bodyArgs, const Args& c) -> JSValue {
                    const auto i = arg(bodyArgs, 0).get("i");
                    const auto chunk = invoke(c[0].get("element").call(c[0], {invoke(invoke(c[1], "mul")({c[2]}), "add")({i})}), "assign");
                    return chunk({c[3].call({}, {0.0})});
                },
                {lightIndexes, instance, intNode.call({}, {chunks}), ivec4}, "", 1);
            nativeLoopNodeBinding("Loop").call({}, {chunks, clearBody});

            const auto index = invoke(intNode.call({}, {0.0}), "toVar")();
            const auto zRange = textureLoad.call({}, {ranges, ivec2.call({}, {cz, 0.0})});
            const auto rangeStart = intNode.call({}, {zRange.get("x")});
            const auto rangeEnd = intNode.call({}, {zRange.get("y")});
            const auto lightBody = JSValue::function(
                +[](const JSValue&, const Args& bodyArgs, const Args& c) -> JSValue {
                    const auto i = arg(bodyArgs, 0).get("i");
                    const auto lightIndex = invoke(c[2], "add")({i});
                    const auto stop = invoke(c[3], "or")({invoke(lightIndex, "greaterThanEqual")({c[4]})});
                    const auto stopBody = JSValue::function(
                        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                            return captures[0].call({}, {});
                        }, {c[5]}, "", 0);
                    c[6].call({}, {stop, stopBody});

                    const auto a = c[7].call({}, {c[1], c[8].call({}, {lightIndex, 0.0})});
                    const auto b = c[7].call({}, {c[1], c[8].call({}, {lightIndex, 1.0})});
                    const auto viewPosition = invoke(c[9], "mul")({
                        c[10].call({}, {a.get("xyz"), 1.0})}).get("xyz");
                    const auto closest = c[11].call({}, {c[12].call({}, {viewPosition, c[13]}), c[14]});
                    const auto diff = invoke(viewPosition, "sub")({closest});
                    const auto distanceSquared = c[15].call({}, {diff, diff});
                    const auto intersects = invoke(distanceSquared, "lessThanEqual")({invoke(a.get("w"), "mul")({a.get("w")})});
                    const auto writeBody = JSValue::function(
                        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                            const auto slot = captures[0];
                            const auto value = invoke(captures[1], "add")({1.0});
                            invoke(captures[2], "assign")({value});
                            return invoke(captures[3], "addAssign")({1});
                        }, {c[16], lightIndex, c[17], c[18]}, "", 0);
                    return c[6].call({}, {intersects, writeBody});
                },
                {index, lightData, rangeStart, index, rangeEnd, ret, ifNode, textureLoad, ivec2,
                 viewMatrix, nativeTSLBaseBinding("vec4"), maxNode, minNode, aabbMin, aabbMax,
                 dotNode, clusterSlot(index), index}, "", 1);
            nativeLoopNodeBinding("Loop").call({}, {maxLights, lightBody});
            return {};
        },
        {self, JSValue(nx), JSValue(ny), JSValue(zSlices), JSValue(chunks), JSValue(maxLights), lightIndexes,
         self.get("_lightsTexture"), self.get("_zSliceRangesTexture"), self.get("_cameraViewMatrix"),
         self.get("_cameraNear"), self.get("_cameraFar"), nativeIndexNodeBinding("instanceIndex"),
         nativeTSLBaseBinding("int"), nativeTSLBaseBinding("float"), nativeTSLBaseBinding("vec3"),
         nativeTSLBaseBinding("ivec2"), nativeTSLBaseBinding("ivec4"), nativeTextureNodeBinding("textureLoad"),
         nativeLoopNodeBinding("Loop"), nativeTSLBaseBinding("If"), nativeTSLBaseBinding("Return"),
         nativeMathNodeBinding("min"), nativeMathNodeBinding("max"), nativeMathNodeBinding("pow"),
         nativeMathNodeBinding("dot"), self.get("_cameraProjectionMatrix")},
        "", 0);

    const auto fn = nativeTSLBaseBinding("Fn").call({}, {computeBody});
    auto compute = fn.call({}, {});
    compute = invoke(compute, "compute")({clusterCount});
    setName(compute, "Update Clustered Lights");

    const auto screenBody = JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto screen = captures[0];
            const auto tile = captures[1];
            const auto position = captures[2];
            const auto nearValue = captures[3];
            const auto farValue = captures[4];
            const auto nz = captures[5];
            const auto nx = captures[6];
            const auto ny = captures[7];
            const auto intNode = captures[8];
            const auto floatNode = captures[9];
            const auto logNode = captures[10];
            const auto clampNode = captures[11];
            const auto screenTile = invoke(screen, "div")({tile});
            const auto depth = invoke(position.get("z"), "negate")();
            const auto farOverNear = invoke(farValue, "div")({nearValue});
            const auto slice = invoke(
                invoke(depth, "div")({nearValue}), "log")();
            const auto scaledSlice = invoke(slice, "mul")({
                invoke(floatNode.call({}, {nz}), "div")({invoke(farOverNear, "log")()})});
            const auto z = clampNode.call({}, {invoke(scaledSlice, "floor")(), 0.0, nz.toNumber() - 1.0});
            return invoke(invoke(intNode.call({}, {screenTile.get("x")}), "add")({
                       invoke(intNode.call({}, {screenTile.get("y")}), "mul")({intNode.call({}, {nx})})}),
                   "add")({invoke(intNode.call({}, {z}), "mul")({nx.toNumber() * ny.toNumber()})});
        },
        {nativeScreenNodeBinding("screenCoordinate"), JSValue(tileSize), nativePositionBinding("positionView"),
         self.get("_cameraNear"), self.get("_cameraFar"), JSValue(zSlices), JSValue(nx), JSValue(ny),
         nativeTSLBaseBinding("int"), nativeTSLBaseBinding("float"), nativeMathNodeBinding("log"),
         nativeMathNodeBinding("clamp")},
        "", 0);
    auto screenFn = nativeTSLBaseBinding("Fn").call({}, {screenBody});
    target.set("_bufferSize", nativeVector2Constructor().construct({width, height}));
    target.set("_lightIndexes", lightIndexes);
    target.set("_screenClusterIndex", invoke(screenFn.call({}, {}), "toVar")());
    target.set("_compute", compute);
    return {};
}

JSValue setupLights(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto lightNodes = arg(args, 1, JSValue::array());
    invoke(self, "_updateProgram")({builder.get("renderer")});
    const auto context = builder.get("context");
    invoke(context.get("reflectedLight").get("directDiffuse"), "toStack")();
    invoke(context.get("reflectedLight").get("directSpecular"), "toStack")();
    nativeLightsNodeConstructor().get("prototype").get("setupLights").call(self, {builder, lightNodes});

    const auto body = JSValue::function(
        +[](const JSValue&, const Args& bodyArgs, const Args& captures) -> JSValue {
            const auto node = captures[0];
            const auto builder = captures[1];
            const auto index = arg(bodyArgs, 0);
            const auto lightIndex = getTile(node, index);
            const auto condition = invoke(lightIndex, "equal")({nativeTSLBaseBinding("int").call({}, {0.0})});
            const auto breakBody = JSValue::function(
                +[](const JSValue&, const Args&, const Args& c) -> JSValue { return c[0].call({}, {}); },
                {nativeLoopNodeBinding("Break")}, "", 0);
            nativeTSLBaseBinding("If").call({}, {condition, breakBody});

            const auto getData = getLightData(node, invoke(lightIndex, "sub")({1.0}));
            const auto lightVector = invoke(getData.get("viewPosition"), "sub")({nativePositionBinding("positionView")});
            const auto inRange = invoke(getData.get("distance"), "equal")({0.0});
            const auto lengthSq = invoke(lightVector, "dot")({lightVector});
            const auto distanceSq = invoke(getData.get("distance"), "mul")({getData.get("distance")});
            const auto accept = invoke(inRange, "or")({invoke(lengthSq, "lessThanEqual")({distanceSq})});
            const auto lightBody = JSValue::function(
                +[](const JSValue&, const Args&, const Args& c) -> JSValue {
                    return invoke(c[0], "setupDirectLight")({c[1], c[2], c[3]});
                }, {builder.get("lightsNode"), builder, node,
                    directLight(getData.get("color"), lightVector, getData.get("distance"), getData.get("decay"))}, "", 0);
            return nativeTSLBaseBinding("If").call({}, {accept, lightBody});
        },
        {self, builder}, "", 1);
    const auto loop = nativeLoopNodeBinding("Loop").call({}, {self.get("maxLightsPerCluster"), body});
    return invoke(loop, "toStack")();
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    const auto compute = self.get("_compute");
    if (!compute.isNull() && !compute.isUndefined()) invoke(compute, "dispose")();
    const auto indexes = self.get("_lightIndexes");
    if (!indexes.isNull() && !indexes.isUndefined()) invoke(indexes.get("value"), "dispose")();
    invoke(self.get("_lightsTexture"), "dispose")();
    invoke(self.get("_zSliceRangesTexture"), "dispose")();
    return nativeLightsNodeConstructor().get("prototype").get("dispose").call(self);
}

}  // namespace

JSValue nativeClusteredLightsNodeModule() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isObject()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "ClusteredLightsNode module");

    nativeLightsNodeModule();
    nativeArraysModule();
    nativeComputeNodeModule();
    nativeDataTextureModule();
    nativeTextureNodeModule();
    nativePositionModule();
    nativeIndexNodeModule();
    nativeLoopNodeModule();
    nativePointLightNodeModule();
    nativeUniformGroupNodeModule();

    const auto base = nativeLightsNodeConstructor();
    const auto ctor = makeClass(
        "ClusteredLightsNode", 4, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxLights = asInt(arg(args, 0), 1024);
            const auto tileSize = asInt(arg(args, 1), 32);
            const auto zSlices = asInt(arg(args, 2), 24);
            const auto maxPerCluster = asInt(arg(args, 3), 64);
            auto self = superConstruct(target, captures, {});
            self.set("materialLights", JSValue::array());
            self.set("clusteredLights", JSValue::array());
            self.set("maxLights", maxLights);
            self.set("tileSize", tileSize);
            self.set("zSlices", zSlices);
            self.set("maxLightsPerCluster", maxPerCluster);
            const auto chunks = std::ceil(maxPerCluster.toNumber() / 4.0);
            self.set("_chunksPerCluster", JSValue(chunks));
            self.set("_bufferSize", nullptr);
            self.set("_lightIndexes", nullptr);
            self.set("_screenClusterIndex", nullptr);
            self.set("_compute", nullptr);

            const auto lightsData = NativeArray_detail::wrap(Float32Array(static_cast<std::size_t>(maxLights.toNumber()) * 8));
            self.set("_lightsTexture", nativeDataTextureConstructor().construct({
                                      lightsData, maxLights, 2.0,
                                      nativeConstantsBinding("RGBAFormat"), nativeConstantsBinding("FloatType")}));
            const auto ranges = NativeArray_detail::wrap(Float32Array(static_cast<std::size_t>(zSlices.toNumber()) * 4));
            self.set("_zSliceRangesData", ranges);
            self.set("_zSliceRangesTexture", nativeDataTextureConstructor().construct({
                                      ranges, zSlices, 1.0,
                                      nativeConstantsBinding("RGBAFormat"), nativeConstantsBinding("FloatType")}));
            self.set("_lightViewZ", NativeArray_detail::wrap(Float32Array(static_cast<std::size_t>(maxLights.toNumber()))));
            self.set("_lightSortOrder", JSValue::array());
            self.set("_lightsCount", uniformValue(0.0, "int"));
            self.set("_cameraNear", setName(uniformValue(0.0), "clusteredCameraNear"));
            self.set("_cameraFar", setName(uniformValue(0.0), "clusteredCameraFar"));
            self.set("_cameraViewMatrix", setName(uniformValue("mat4"), "clusteredCameraViewMatrix"));
            self.set("_cameraProjectionMatrix", setName(uniformValue("mat4"), "clusteredCameraProjectionMatrix"));
            self.set("_gridDimensions", uniformValue(nativeVector2Constructor().construct()));
            invoke(self.get("_cameraNear"), "setGroup")({nativeRenderGroup()});
            invoke(self.get("_cameraFar"), "setGroup")({nativeRenderGroup()});
            invoke(self.get("_cameraViewMatrix"), "setGroup")({nativeRenderGroup()});
            invoke(self.get("_cameraProjectionMatrix"), "setGroup")({nativeRenderGroup()});
            self.set("updateBeforeType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            return self;
        },
        {}, "", "");
    const auto prototype = ctor.get("prototype");
    method(prototype, "customCacheKey", 0, customCacheKey, {}, "");
    method(prototype, "setLights", 1, setLights, {}, "");
    method(prototype, "getBuiltinLights", 0, getBuiltinLights, {}, "");
    method(prototype, "updateBefore", 1, updateBefore, {}, "");
    method(prototype, "_updateProgram", 1, updateProgram, {}, "");
    method(prototype, "_create", 2, create, {}, "");
    method(prototype, "setupLights", 2, setupLights, {}, "");
    method(prototype, "getClusterLightCount", 1, clusterLightCount, {}, "");
    method(prototype, "dispose", 0, dispose, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "clusteredLights", JSValue::function(
                                   +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                                       return captures[0].construct({arg(args, 0, 1024), arg(args, 1, 32),
                                                                     arg(args, 2, 24), arg(args, 3, 64)});
                                   },
                                   {ctor}, "clusteredLights", 4));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeClusteredLightsNodeBinding(const std::string& name) {
    return nativeClusteredLightsNodeModule().get(name);
}

JSValue nativeClusteredLightsNodeConstructor() {
    return nativeClusteredLightsNodeBinding("default");
}

JSValue nativeClusteredLightsFactory() {
    return nativeClusteredLightsNodeBinding("clusteredLights");
}
