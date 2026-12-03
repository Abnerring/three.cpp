#include "tsl/lighting/ClusteredLightsNode.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "core/NativeArray.h"
#include "core/JSGlobal.h"
#include "math/JSNumberMath.h"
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

void setArrayElement(JSValue& array, double index, double value) {
    array.set(JSValue(static_cast<double>(index)), JSValue(value));
}

JSValue customCacheKey(const JSValue& self, const Args&, const Args&) {
    const auto compute = self.get("_compute");
    const auto computeKey = compute.toBoolean() ? invoke(compute, "getCacheKey")() : JSValue(0);
    const auto base = nativeLightsNodeConstructor().get("prototype").get("customCacheKey");
    return add(computeKey, base.call(self));
}

JSValue updateLightsTexture(const JSValue& self, const Args& args, const Args& captures) {
    const auto camera = arg(args, 0);
    const auto& vector = captures[0];
    auto lightsTexture = self.get("_lightsTexture");
    const auto lights = self.get("clusteredLights");
    auto data = lightsTexture.get("image").get("data");
    const double lineSize = lightsTexture.get("image").get("width").toNumber() * 4;
    const auto count = lights.length();

    self.get("_lightsCount").set("value", JSValue(static_cast<double>(count)));

    auto viewZ = self.get("_lightViewZ");
    auto order = self.get("_lightSortOrder");
    for (unsigned i = 0; i < count; ++i) {
        const auto light = elementAt(lights, i);
        invoke(vector, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(vector, "applyMatrix4")({camera.get("matrixWorldInverse")});
        setArrayElement(viewZ, i, vector.get("z").toNumber());
        setArrayElement(order, i, i);
    }
    order.set("length", JSValue(count));
    invoke(order, "sort")({JSValue::function(
        +[](const JSValue&, const Args& indices, const Args& captures) -> JSValue {
            const auto left = captures[0].get(indices[0]).toNumber();
            return left - captures[0].get(indices[1]).toNumber();
        }, {viewZ}, "", 2)});

    for (unsigned i = 0; i < count; ++i) {
        const auto light = lights.get(elementAt(order, i));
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
    const double slices = self.get("zSlices").toNumber();
    const auto ratio = farValue / nearValue;

    for (unsigned z = 0; z < slices; ++z) {
        const double sliceNear = -(nearValue * JSNumberMath::pow(ratio, static_cast<double>(z) / slices));
        const double sliceFar = -(nearValue * JSNumberMath::pow(ratio, static_cast<double>(z + 1) / slices));
        unsigned rangeStart = count;
        unsigned rangeEnd = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto index = elementAt(order, i);
            const auto vz = viewZ.get(index).toNumber();
            const auto light = lights.get(index);
            const auto distance = light.get("distance").toNumber();
            const auto radius = distance > 0.0 ? distance : farValue;
            if (vz + radius >= sliceFar && vz - radius <= sliceNear) {
                rangeStart = std::min(rangeStart, i);
                rangeEnd = std::max(rangeEnd, i + 1);
            }
        }
        if (rangeStart >= count) {
            rangeStart = 0;
            rangeEnd = 0;
        }
        setArrayElement(zRanges, z * 4, rangeStart);
        setArrayElement(zRanges, z * 4 + 1, rangeEnd);
    }
    zTexture.set("needsUpdate", true);
    return {};
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    const auto lights = arg(args, 0);
    auto material = self.get("materialLights");
    auto clustered = self.get("clusteredLights");
    unsigned materialIndex = 0, clusteredIndex = 0;
    each(lights, [&](const JSValue& light) {
        if (light.get("isPointLight").strictEquals(true) && !light.get("castShadow").strictEquals(true)) {
            clustered.set(JSValue(clusteredIndex++), light);
        } else {
            material.set(JSValue(materialIndex++), light);
        }
    });
    material.set("length", JSValue(materialIndex));
    clustered.set("length", JSValue(clusteredIndex));
    return nativeLightsNodeConstructor().get("prototype").get("setLights").call(self, {lights});
}

JSValue getBuiltinLights(const JSValue& self, const Args&, const Args&) {
    return self.get("materialLights");
}

// Keep every node referenced by a deferred shader body visible to the native GC.
// The callback's parameter list and its captures are checked together at compile time.
template<class F, class... Values>
JSValue deferred(unsigned arity, F, const Values&... values) {
    return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        return [&]<std::size_t... I>(std::index_sequence<I...>) {
            return F{}(args, captures[I]...);
        }(std::index_sequence_for<Values...>{});
    }, {values...}, "", arity);
}

JSValue tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}

JSValue op(const JSValue& left, const char* name, const JSValue& right) {
    return invoke(left, name)({right});
}

JSValue intNode(const JSValue& value) { return tsl("int", {value}); }
JSValue floatNode(const JSValue& value) { return tsl("float", {value}); }

JSValue chunkAt(const JSValue& storage, const JSValue& cluster, const JSValue& chunks, const JSValue& chunk) {
    const auto index = op(op(cluster, "mul", intNode(chunks)), "add", intNode(chunk));
    return op(storage, "element", index);
}

JSValue slotAt(const JSValue& storage, const JSValue& cluster, const JSValue& chunks, const JSValue& slotIndex) {
    const auto slot = intNode(slotIndex);
    const auto stride = intNode(4);
    const auto idx = op(op(cluster, "mul", intNode(chunks)), "add", op(slot, "div", stride));
    return op(op(storage, "element", idx), "element", op(slot, "mod", stride));
}

JSValue getTile(const JSValue& self, const Args& args, const Args&) {
    return slotAt(self.get("_lightIndexes"), self.get("_screenClusterIndex"), self.get("_chunksPerCluster"), arg(args, 0));
}

JSValue getLightData(const JSValue& self, const Args& args, const Args&) {
    const auto index = intNode(arg(args, 0));
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto dataA = load.call({}, {self.get("_lightsTexture"), tsl("ivec2", {index, 0})});
    const auto dataB = load.call({}, {self.get("_lightsTexture"), tsl("ivec2", {index, 1})});
    const auto position = dataA.get("xyz");
    auto result = JSValue::object();
    result.set("position", position);
    result.set("viewPosition", op(self.get("_cameraViewMatrix"), "mul", tsl("vec4", {position, 1})).get("xyz"));
    result.set("distance", dataA.get("w"));
    result.set("color", dataB.get("rgb"));
    result.set("decay", dataB.get("w"));
    return result;
}

void breakIfEmpty(const JSValue& index) {
    tsl("If", {op(index, "equal", intNode(0)), deferred(0, [](const Args&) -> JSValue {
        nativeLoopNodeBinding("Break").call();
        return {};
    })});
}

JSValue clusterLightCount(const JSValue& self, const Args& args, const Args&) {
    const auto getCount = tsl("Fn", {deferred(1, [](const Args& shaderArgs, const JSValue& node) {
        auto inputs = getJSIterator(arg(shaderArgs, 0));
        const auto slice = stepJSIterator(inputs).value_or(JSValue{});
        if (!inputs.done) closeJSIterator(inputs);
        const auto count = invoke(intNode(0), "toVar")();
        const auto debugIndex = invoke(node.get("_screenClusterIndex"), "toVar")();

        tsl("If", {op(slice, "greaterThanEqual", intNode(0)), deferred(0,
            [](const Args&, const JSValue& self, const JSValue& index, const JSValue& z) -> JSValue {
                const auto screen = nativeScreenNodeBinding("screenCoordinate");
                const auto tile = invoke(op(screen, "div", intNode(self.get("tileSize"))), "floor")();
                const auto grid = self.get("_gridDimensions");
                const auto nx = intNode(grid.get("x"));
                const auto ny = intNode(grid.get("y"));
                const auto xy = op(intNode(tile.get("x")), "add", op(intNode(tile.get("y")), "mul", nx));
                op(index, "assign", op(xy, "add", op(z, "mul", op(nx, "mul", ny))));
                return {};
            }, node, debugIndex, slice)});
        nativeLoopNodeBinding("Loop").call({}, {node.get("maxLightsPerCluster"), deferred(1,
            [](const Args& loopArgs, const JSValue& self, const JSValue& index, const JSValue& n) -> JSValue {
                const auto slot = slotAt(self.get("_lightIndexes"), index, self.get("_chunksPerCluster"), arg(loopArgs, 0).get("i"));
                breakIfEmpty(slot);
                op(n, "addAssign", intNode(1));
                return {};
            }, node, debugIndex, count)});
        return count;
    }, self)});
    return getCount.call({}, {arg(args, 0)});
}

JSValue updateBefore(const JSValue& self, const Args& args, const Args&) {
    const auto frame = arg(args, 0);
    const auto renderer = frame.get("renderer");
    const auto camera = frame.get("camera");
    invoke(self, "_updateProgram")({renderer});
    invoke(self, "_updateLightsTexture")({camera});
    self.get("_cameraNear").set("value", camera.get("near"));
    self.get("_cameraFar").set("value", camera.get("far"));
    self.get("_cameraViewMatrix").set("value", camera.get("matrixWorldInverse"));
    self.get("_cameraProjectionMatrix").set("value", camera.get("projectionMatrix"));
    invoke(renderer, "compute")({self.get("_compute")});
    return {};
}

JSValue fitSize(const JSValue& self, const Args& args, const Args&) {
    const double tile = self.get("tileSize").toNumber();
    return std::ceil(arg(args, 0).toNumber() / tile) * tile;
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    const auto width = invoke(self, "_getBufferFitSize")({arg(args, 0)});
    const auto height = invoke(self, "_getBufferFitSize")({arg(args, 1)});
    const auto buffer = self.get("_bufferSize");
    if (!buffer.toBoolean() || !buffer.get("width").strictEquals(width) || !buffer.get("height").strictEquals(height)) {
        const auto previous = self.get("_lightIndexes");
        invoke(self, "_create")({width, height});
        if (!previous.isNull() && !previous.strictEquals(self.get("_lightIndexes")))
            invoke(previous.get("value"), "dispose")();
    }
    return self;
}

JSValue updateProgram(const JSValue& self, const Args& args, const Args& captures) {
    const auto& size = captures[0];
    invoke(arg(args, 0), "getDrawingBufferSize")({size});
    const auto width = invoke(self, "_getBufferFitSize")({size.get("width")});
    const auto height = invoke(self, "_getBufferFitSize")({size.get("height")});
    const auto buffer = self.get("_bufferSize");
    if (buffer.isNull() || !buffer.get("width").strictEquals(width) || !buffer.get("height").strictEquals(height))
        invoke(self, "_create")({width, height});
    return {};
}

JSValue computeClusters(const Args&, const JSValue& self, const JSValue& grid,
                        const JSValue& lightIndexes) {
    const auto nx = grid.get("nx");
    const auto ny = grid.get("ny");
    const auto nz = grid.get("nz");
    const auto chunks = grid.get("chunks");
    const auto instance = nativeIndexNodeBinding("instanceIndex");
    const auto projection = self.get("_cameraProjectionMatrix");
    const auto one = floatNode(1);
    const auto invX = op(one, "div", op(op(projection, "element", 0), "element", 0));
    const auto invY = op(one, "div", op(op(projection, "element", 1), "element", 1));
    const auto cx = op(instance, "mod", nx);
    const auto cy = op(op(instance, "div", nx), "mod", ny);
    const auto cz = op(instance, "div", nx.toNumber() * ny.toNumber());

    const auto ndcXmin = op(op(floatNode(cx), "mul", 2 / nx.toNumber()), "sub", 1);
    const auto ndcXmax = op(op(floatNode(op(cx, "add", intNode(1))), "mul", 2 / nx.toNumber()), "sub", 1);
    const auto ndcYmax = op(one, "sub", op(floatNode(cy), "mul", 2 / ny.toNumber()));
    const auto ndcYmin = op(one, "sub", op(floatNode(op(cy, "add", intNode(1))), "mul", 2 / ny.toNumber()));

    const auto nearValue = self.get("_cameraNear");
    const auto ratio = op(self.get("_cameraFar"), "div", nearValue);
    const auto sliceDepth = [&](const JSValue& z) {
        const auto exponent = op(floatNode(z), "mul", 1 / nz.toNumber());
        return invoke(op(nearValue, "mul", tsl("pow", {ratio, exponent})), "negate")();
    };
    const auto zNear = sliceDepth(cz);
    const auto zFar = sliceDepth(op(cz, "add", intNode(1)));
    const auto nearX = op(invoke(zNear, "negate")(), "mul", invX);
    const auto farX = op(invoke(zFar, "negate")(), "mul", invX);
    const auto nearY = op(invoke(zNear, "negate")(), "mul", invY);
    const auto farY = op(invoke(zFar, "negate")(), "mul", invY);

    const auto minX = tsl("min", {op(ndcXmin, "mul", nearX), op(ndcXmin, "mul", farX)});
    const auto maxX = tsl("max", {op(ndcXmax, "mul", nearX), op(ndcXmax, "mul", farX)});
    const auto minY = tsl("min", {op(ndcYmin, "mul", nearY), op(ndcYmin, "mul", farY)});
    const auto maxY = tsl("max", {op(ndcYmax, "mul", nearY), op(ndcYmax, "mul", farY)});
    const auto lower = tsl("vec3", {minX, minY, zFar});
    const auto upper = tsl("vec3", {maxX, maxY, zNear});

    const auto loop = nativeLoopNodeBinding("Loop");
    loop.call({}, {chunks, deferred(1, [](const Args& loopArgs, const JSValue& indexes,
                                         const JSValue& cluster, const JSValue& numChunks) -> JSValue {
        const auto chunk = chunkAt(indexes, cluster, numChunks, arg(loopArgs, 0).get("i"));
        op(chunk, "assign", tsl("ivec4", {0}));
        return {};
    }, lightIndexes, instance, chunks)});

    const auto index = invoke(intNode(0), "toVar")();
    const auto rangeUV = tsl("ivec2", {cz, 0});
    const auto range = nativeTextureNodeBinding("textureLoad").call({}, {self.get("_zSliceRangesTexture"), rangeUV});
    const auto start = intNode(range.get("x"));
    const auto end = intNode(range.get("y"));
    loop.call({}, {self.get("maxLights"), deferred(1, [](const Args& loopArgs, const JSValue& node,
            const JSValue& grid, const JSValue& indexes, const JSValue& cluster, const JSValue& nextSlot,
            const JSValue& start, const JSValue& end, const JSValue& lower, const JSValue& upper) -> JSValue {
        const auto light = op(start, "add", arg(loopArgs, 0).get("i"));
        const auto full = op(nextSlot, "greaterThanEqual", intNode(grid.get("maxPerCluster")));
        const auto exhausted = op(light, "greaterThanEqual", end);
        tsl("If", {op(full, "or", exhausted), deferred(0, [](const Args&) -> JSValue {
            tsl("Return", {});
            return {};
        })});

        const auto data = invoke(node, "_getLightData")({light});
        const auto position = data.get("viewPosition").get("xyz");
        const auto radius = data.get("distance");
        const auto closest = tsl("max", {lower, tsl("min", {position, upper})});
        const auto delta = op(position, "sub", closest);
        const auto distanceSquared = tsl("dot", {delta, delta});
        tsl("If", {op(distanceSquared, "lessThanEqual", op(radius, "mul", radius)), deferred(0,
            [](const Args&, const JSValue& indexes, const JSValue& cluster, const JSValue& chunks,
               const JSValue& index, const JSValue& light) -> JSValue {
                op(slotAt(indexes, cluster, chunks, index), "assign", op(light, "add", intNode(1)));
                op(index, "addAssign", intNode(1));
                return {};
            }, indexes, cluster, grid.get("chunks"), nextSlot, light)});
        return {};
    }, self, grid, lightIndexes, instance, index, start, end, lower, upper)});
    return {};
}

JSValue screenCluster(const Args&, const JSValue& self, const JSValue& grid) {
    const auto tile = invoke(op(nativeScreenNodeBinding("screenCoordinate"), "div", grid.get("tileSize")), "floor")();
    const auto depth = invoke(nativePositionBinding("positionView").get("z"), "negate")();
    const auto nearValue = self.get("_cameraNear");
    const auto farOverNear = op(self.get("_cameraFar"), "div", nearValue);
    const auto invLog = op(floatNode(1), "div", tsl("log", {farOverNear}));
    const auto slice = op(op(tsl("log", {op(depth, "div", nearValue)}), "mul", invLog), "mul", floatNode(grid.get("nz")));
    const auto z = tsl("clamp", {invoke(slice, "floor")(), floatNode(0), floatNode(grid.get("nz").toNumber() - 1)});
    const auto xy = op(intNode(tile.get("x")), "add", op(intNode(tile.get("y")), "mul", intNode(grid.get("nx"))));
    return op(xy, "add", op(intNode(z), "mul", intNode(grid.get("nx").toNumber() * grid.get("ny").toNumber())));
}

JSValue create(const JSValue& self, const Args& args, const Args&) {
    const auto buffer = nativeVector2Constructor().construct({arg(args, 0), arg(args, 1)});
    const auto tileSize = self.get("tileSize");
    const auto nx = std::floor(buffer.get("width").toNumber() / tileSize.toNumber());
    const auto ny = std::floor(buffer.get("height").toNumber() / tileSize.toNumber());
    const auto nz = self.get("zSlices");
    const auto chunks = self.get("_chunksPerCluster");
    const double clusterCount = nx * ny * nz.toNumber();
    invoke(self.get("_gridDimensions").get("value"), "set")({nx, ny});
    if (!self.get("_compute").isNull()) invoke(self.get("_compute"), "dispose")();

    const auto needed = clusterCount * chunks.toNumber() * 4;
    auto lightIndexes = self.get("_lightIndexes");
    if (lightIndexes.isNull() || lightIndexes.get("value").get("array").get("length").toNumber() < needed) {
        const auto storage = nativeGlobalBinding("Int32Array").construct({needed});
        lightIndexes = setName(nativeArraysBinding("attributeArray").call({}, {storage, "ivec4"}), "lightIndexes");
    }

    // This snapshot belongs to this grid. Shader bodies may first run after a later resize.
    auto grid = JSValue::object(nullptr);
    grid.set("nx", nx);
    grid.set("ny", ny);
    grid.set("nz", nz);
    grid.set("chunks", chunks);
    grid.set("tileSize", tileSize);
    grid.set("maxPerCluster", self.get("maxLightsPerCluster"));
    const auto computeFn = tsl("Fn", {deferred(0, [](const Args& a, const JSValue& n, const JSValue& g,
                                                     const JSValue& s) { return computeClusters(a,n,g,s); },
                                               self, grid, lightIndexes)});
    const auto compute = setName(invoke(computeFn.call(), "compute")({clusterCount}), "Update Clustered Lights");
    const auto screenFn = tsl("Fn", {deferred(0, [](const Args& a, const JSValue& n, const JSValue& g) {
        return screenCluster(a,n,g);
    }, self, grid)});
    const auto screenIndex = invoke(screenFn.call(), "toVar")();
    auto target = self;
    target.set("_bufferSize", buffer);
    target.set("_lightIndexes", lightIndexes);
    target.set("_screenClusterIndex", screenIndex);
    target.set("_compute", compute);
    return {};
}

JSValue setupLights(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    invoke(self, "_updateProgram")({builder.get("renderer")});
    const auto reflected = builder.get("context").get("reflectedLight");
    invoke(reflected.get("directDiffuse"), "toStack")();
    invoke(reflected.get("directSpecular"), "toStack")();
    nativeLightsNodeConstructor().get("prototype").get("setupLights").call(self, {builder, arg(args, 1)});

    const auto body = deferred(0, [](const Args&, const JSValue& self, const JSValue& builder) -> JSValue {
        nativeLoopNodeBinding("Loop").call({}, {self.get("maxLightsPerCluster"), deferred(1,
            [](const Args& loopArgs, const JSValue& self, const JSValue& builder) -> JSValue {
                const auto index = invoke(self, "_getTile")({arg(loopArgs, 0).get("i")});
                breakIfEmpty(index);
                const auto data = invoke(self, "_getLightData")({op(index, "sub", 1)});
                const auto vector = op(data.get("viewPosition"), "sub", nativePositionBinding("positionView"));
                const auto radius = data.get("distance");
                const auto withinRadius = op(tsl("dot", {vector, vector}), "lessThanEqual", op(radius, "mul", radius));
                tsl("If", {op(op(radius, "equal", 0), "or", withinRadius), deferred(0,
                    [](const Args&, const JSValue& self, const JSValue& builder, const JSValue& data,
                       const JSValue& vector) -> JSValue {
                        invoke(builder.get("lightsNode"), "setupDirectLight")({builder, self,
                            directLight(data.get("color"), vector, data.get("distance"), data.get("decay"))});
                        return {};
                    }, self, builder, data, vector)});
                return {};
            }, self, builder)});
        return {};
    }, self, builder);
    tsl("Fn", {body, "void"}).call();
    return {};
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
        "ClusteredLightsNode", 0, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxLights = arg(args, 0, 1024);
            const auto tileSize = arg(args, 1, 32);
            const auto zSlices = arg(args, 2, 24);
            const auto maxPerCluster = arg(args, 3, 64);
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

            const auto float32 = nativeGlobalBinding("Float32Array");
            const auto lightsData = float32.construct({maxLights.toNumber() * 4 * 2});
            self.set("_lightsTexture", nativeDataTextureConstructor().construct({
                                      lightsData, lightsData.get("length").toNumber() / 8, 2.0,
                                      nativeConstantsBinding("RGBAFormat"), nativeConstantsBinding("FloatType")}));
            const auto ranges = float32.construct({zSlices.toNumber() * 4});
            self.set("_zSliceRangesData", ranges);
            self.set("_zSliceRangesTexture", nativeDataTextureConstructor().construct({
                                      ranges, zSlices, 1.0,
                                      nativeConstantsBinding("RGBAFormat"), nativeConstantsBinding("FloatType")}));
            self.set("_lightViewZ", float32.construct({maxLights}));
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
    method(prototype, "_getBufferFitSize", 1, fitSize, {}, "");
    method(prototype, "setSize", 2, setSize, {}, "");
    method(prototype, "_updateProgram", 1, updateProgram, {nativeVector2Constructor().construct()}, "");
    method(prototype, "_updateLightsTexture", 1, updateLightsTexture, {nativeVector3Constructor().construct()}, "");
    method(prototype, "_create", 2, create, {}, "");
    method(prototype, "setupLights", 2, setupLights, {}, "");
    method(prototype, "_getTile", 1, getTile, {}, "");
    method(prototype, "_getLightData", 1, getLightData, {}, "");
    method(prototype, "getClusterLightCount", 1, clusterLightCount, {}, "");
    method(prototype, "dispose", 0, dispose, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "clusteredLights", nativeTSLBaseBinding("nodeProxy").call({}, {ctor}));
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
