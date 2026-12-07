#include "modifiers/SimplifyModifier.h"

#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "core/NativeObject.h"
#include "math/MathUtils.h"
#include "utils/BufferGeometryUtils.h"

#include <meshoptimizer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
constexpr std::array componentGetters{"getX", "getY", "getZ", "getW"};
constexpr unsigned int unreferenced = std::numeric_limits<unsigned int>::max();
static_assert(sizeof(unsigned int) == sizeof(std::uint32_t));

JSValue readProperty(const JSValue& object, const char* name) {
    if (object.isNull() || object.isUndefined()) {
        throw JSTypeError("Cannot read properties of " + object.toString() + " (reading '" + name + "')");
    }
    return object.get(name);
}

JSValue invoke(const JSValue& object, const char* name, const Args& args = {}) {
    return readProperty(object, name).call(object, args);
}

class ForInKeys {
  public:
    explicit ForInKeys(const JSValue& value) : object(value.toObject()) {}

    std::optional<JSValue> next() {
        while (!object.isNull()) {
            if (!loaded) {
                keys = object.ownPropertyKeys();
                index = 0;
                loaded = true;
            }
            while (index < keys.size()) {
                const auto key = keys[index++];
                if (key.isSymbol() || visited.contains(key.string())) continue;
                const auto desc = object.getOwnPropertyDescriptor(key);
                if (!desc) continue;
                visited.insert(key.string());
                if (desc->enumerable.value_or(false)) return key;
            }
            object = object.getPrototype();
            loaded = false;
        }
        return {};
    }

  private:
    JSValue object;
    Args keys;
    std::size_t index = 0;
    std::unordered_set<std::string> visited;
    bool loaded = false;
};

// Managed BufferGeometry is separate from its typed counterpart. This is the
// managed form of BufferGeometryUtils.remapAttribute used by mergeVertices.
JSValue remapManagedAttribute(const JSValue& attribute, const JSValue& sourceIndices, const JSValue& buffers) {
    const bool interleaved = readProperty(attribute, "isInterleavedBufferAttribute").toBoolean();
    const auto source = interleaved ? attribute.get("data") : attribute;
    const auto stride = interleaved ? source.get("stride") : attribute.get("itemSize");
    auto data = interleaved ? invoke(buffers, "get", {source}) : JSValue{};
    if (data.isUndefined()) {
        const auto length = sourceIndices.length();
        auto array = source.get("array").get("constructor").construct({double(length) * stride.toNumber()});
        for (double i = 0; i < double(length); ++i) {
            for (double j = 0; j < stride.toNumber(); ++j) {
                array.set(i * stride.toNumber() + j,
                          source.get("array").get(sourceIndices.get(i).toNumber() * stride.toNumber() + j));
            }
        }
        if (interleaved) {
            data = source.get("constructor").construct({array, stride, source.get("meshPerAttribute")});
        } else {
            data = attribute.get("constructor").construct({array, attribute.get("itemSize"),
                attribute.get("normalized"), attribute.get("meshPerAttribute")});
        }
        invoke(data, "setUsage", {source.get("usage")});
        if (interleaved) invoke(buffers, "set", {source, data});
    }
    auto result = interleaved ? attribute.get("constructor").construct({data, attribute.get("itemSize"),
        attribute.get("offset"), attribute.get("normalized")}) : data;
    result.set("name", attribute.get("name"));
    if (!interleaved) result.set("gpuType", attribute.get("gpuType"));
    return result;
}

JSValue mergeManagedVertices(const JSValue& geometry) {
    const auto indices = invoke(geometry, "getIndex");
    const auto positions = invoke(geometry, "getAttribute", {"position"});
    const auto vertexCount = readProperty(indices.toBoolean() ? indices : positions, "count").toNumber();
    const auto attributes = geometry.get("attributes");
    Args attributeNames;
    for (const auto& key : attributes.ownPropertyKeys()) {
        if (key.isSymbol()) continue;
        const auto desc = attributes.getOwnPropertyDescriptor(key);
        if (desc && desc->enumerable.value_or(false)) attributeNames.push_back(key);
    }

    const double tolerance = 1e-4;
    const double multiplier = std::pow(10, std::log10(1 / tolerance));
    const double additive = tolerance * 0.5 * multiplier;
    auto sourceIndices = JSValue::array();
    const auto buffers = nativeGlobalBinding("Map").construct();
    auto newIndices = JSValue::array();
    std::unordered_map<std::string, double> hashToIndex;
    for (double i = 0; i < vertexCount; ++i) {
        const auto index = indices.toBoolean() ? invoke(indices, "getX", {i}) : JSValue(i);
        std::string hash;
        for (const auto& name : attributeNames) {
            const auto attribute = invoke(geometry, "getAttribute", {name});
            const auto size = attribute.get("itemSize").toNumber();
            for (double k = 0; k < size; ++k) {
                const JSValue getter = k < componentGetters.size() ? JSValue(componentGetters[std::size_t(k)]) : JSValue{};
                const auto value = attribute.get(getter).call(attribute, {index}).toNumber();
                hash += JSValue(std::trunc(value * multiplier + additive)).toString();
                hash += ',';
            }
        }
        const auto [entry, inserted] = hashToIndex.try_emplace(hash, double(sourceIndices.length()));
        if (inserted) sourceIndices.set(double(sourceIndices.length()), index);
        newIndices.set(i, entry->second);
    }

    const auto result = invoke(geometry, "clone");
    ForInKeys attributeKeys(geometry.get("attributes"));
    while (const auto name = attributeKeys.next()) {
        const auto attribute = geometry.get("attributes").get(*name);
        invoke(result, "setAttribute", {*name, remapManagedAttribute(attribute, sourceIndices, buffers)});
    }
    ForInKeys morphKeys(geometry.get("morphAttributes"));
    while (const auto name = morphKeys.next()) {
        auto resultMorphs = result.get("morphAttributes");
        const auto source = geometry.get("morphAttributes").get(*name);
        const auto map = readProperty(source, "map");
        if (!map.isCallable()) throw JSTypeError("geometry.morphAttributes[name].map is not a function");
        const auto remap = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            return remapManagedAttribute(args.empty() ? JSValue{} : args[0], captures[0], captures[1]);
        }, {sourceIndices, buffers}, "", 1);
        resultMorphs.set(*name, map.call(source, {remap}));
    }
    invoke(result, "setIndex", {newIndices});
    return result;
}

void requireMeshopt(bool condition) {
    if (!condition) throw std::runtime_error("Assertion failed");
}

bool isSupportedIndexArray(const JSValue& array) {
    return array.instanceOf(nativeGlobalBinding("Uint32Array")) || array.instanceOf(nativeGlobalBinding("Int32Array")) ||
           array.instanceOf(nativeGlobalBinding("Uint16Array")) || array.instanceOf(nativeGlobalBinding("Int16Array"));
}

std::vector<unsigned int> readIndices(const JSValue& array, std::size_t limit) {
    const auto storage = NativeArray_detail::unwrap(array);
    return std::visit([&](const auto& values) -> std::vector<unsigned int> {
        if constexpr (requires { values.begin(); }) {
            std::vector<unsigned int> result;
            result.reserve(values.size());
            for (const double value : values) {
                // Guard meshoptimizer's native index precondition even in release builds.
                requireMeshopt(value >= 0 && value < double(limit));
                result.push_back(static_cast<unsigned int>(value));
            }
            return result;
        }
        throw std::runtime_error("Assertion failed");
    }, storage.storage());
}

void packComponents(Float32Array& array, std::size_t& offset, const JSValue& attribute, double vertex, int components) {
    for (int component = 0; component < components; ++component) {
        array[offset++] = invoke(attribute, componentGetters[component], {vertex}).toNumber();
    }
}

class IndexedGeometryView {
  public:
    explicit IndexedGeometryView(const BufferGeometry& geometry) : typed(&geometry) {}
    explicit IndexedGeometryView(const JSValue& geometry) : managed(geometry) {}

    JSValue index() const {
        return typed ? nativeAttribute(typed->getIndex()) : invoke(managed, "getIndex");
    }

    JSValue attribute(const JSValue& name) const {
        if (!typed) return invoke(managed, "getAttribute", {name});
        const auto found = typed->attributes.find(name.string());
        return found != typed->attributes.end() ? nativeAttribute(found->second) : JSValue{};
    }

    template<class Visitor>
    void forEachAttribute(Visitor visitor) const {
        if (typed) {
            for (const auto& [name, attribute] : typed->attributes) visitor(name, nativeAttribute(attribute));
        } else {
            ForInKeys keys(managed.get("attributes"));
            while (const auto name = keys.next()) visitor(*name, attribute(*name));
        }
    }

  private:
    const BufferGeometry* typed = nullptr;
    JSValue managed;
};

JSValue simplifyIndexed(const IndexedGeometryView& input, const JSValue& count) {
    const auto index = input.index();
    const auto position = input.attribute("position");
    Float32Array packedPositions(readProperty(position, "count").toNumber() * 3);
    std::size_t offset = 0;
    for (double i = 0; i < position.get("count").toNumber(); ++i) packComponents(packedPositions, offset, position, i, 3);

    const double ratio = MathUtils::min(1, MathUtils::max(0, 1 - count.toNumber() / position.get("count").toNumber()));
    const double target = MathUtils::max(3, std::floor(index.get("count").toNumber() * ratio / 3) * 3);
    const auto normal = input.attribute("normal");
    const auto uv = input.attribute("uv");
    const int stride = (normal.toBoolean() ? 3 : 0) + (uv.toBoolean() ? 2 : 0);
    std::vector<float> weights;
    std::vector<float> vertexAttributes;
    if (stride > 0) {
        Float32Array packedAttributes(position.get("count").toNumber() * stride);
        if (normal.toBoolean()) weights.insert(weights.end(), {0.25f, 0.25f, 0.25f});
        if (uv.toBoolean()) weights.insert(weights.end(), {0.5f, 0.5f});
        offset = 0;
        for (double i = 0; i < position.get("count").toNumber(); ++i) {
            if (normal.toBoolean()) packComponents(packedAttributes, offset, normal, i, 3);
            if (uv.toBoolean()) packComponents(packedAttributes, offset, uv, i, 2);
        }
        vertexAttributes.assign(packedAttributes.begin(), packedAttributes.end());
    }
    const auto sourceIndices = index.get("array");
    requireMeshopt(isSupportedIndexArray(sourceIndices));
    const double indexCount = sourceIndices.get("length").toNumber();
    requireMeshopt(std::fmod(indexCount, 3) == 0 && packedPositions.size() % 3 == 0);
    const auto vertexCount = packedPositions.size() / 3;
    requireMeshopt(stride == 0 || vertexAttributes.size() == vertexCount * std::size_t(stride));
    requireMeshopt(target >= 0 && target <= indexCount && std::fmod(target, 3) == 0);
    const auto indices = readIndices(sourceIndices, vertexCount);
    requireMeshopt(double(indices.size()) == indexCount);

    const std::vector<float> positions(packedPositions.begin(), packedPositions.end());
    std::vector<unsigned int> simplified(indices.size());
    const auto simplifiedCount = stride == 0 ?
        meshopt_simplify(simplified.data(), indices.data(), indices.size(), positions.data(), vertexCount,
                         3 * sizeof(float), std::size_t(target), 1.0f, 0, nullptr) :
        meshopt_simplifyWithAttributes(simplified.data(), indices.data(), indices.size(), positions.data(), vertexCount,
                                      3 * sizeof(float), vertexAttributes.data(), std::size_t(stride) * sizeof(float),
                                      weights.data(), weights.size(), nullptr, std::size_t(target), 1.0f, 0, nullptr);
    simplified.resize(simplifiedCount);
    auto compactedIndices = nativeArray(Uint32Array(std::vector<std::uint32_t>(simplified.begin(), simplified.end())));
    if (!sourceIndices.instanceOf(nativeGlobalBinding("Uint32Array"))) {
        compactedIndices = sourceIndices.get("constructor").construct({compactedIndices});
    }

    requireMeshopt(isSupportedIndexArray(compactedIndices));
    const auto compacted = readIndices(compactedIndices, vertexCount);
    requireMeshopt(compacted.size() % 3 == 0);
    const auto remapCount = compacted.empty() ? 1 : std::size_t(*std::ranges::max_element(compacted)) + 1;
    std::vector<unsigned int> remap(remapCount);
    const auto unique = meshopt_optimizeVertexFetchRemap(remap.data(), compacted.data(), compacted.size(), remap.size());
    for (std::size_t i = 0; i < compacted.size(); ++i) compactedIndices.set(double(i), double(remap[compacted[i]]));

    auto output = nativeBufferGeometryConstructor().construct();
    input.forEachAttribute([&](const JSValue& name, const JSValue& attribute) {
        const auto itemSize = attribute.get("itemSize");
        const auto array = attribute.get("array").get("constructor").construct({double(unique) * itemSize.toNumber()});
        const auto newAttribute = nativeBufferAttributeConstructor().construct({array, itemSize, attribute.get("normalized")});
        for (std::size_t i = 0; i < remap.size(); ++i) {
            const auto targetIndex = remap[i];
            if (targetIndex == unreferenced) continue;
            for (double k = 0; k < itemSize.toNumber(); ++k) {
                const auto component = invoke(attribute, "getComponent", {double(i), k});
                invoke(newAttribute, "setComponent", {double(targetIndex), k, component});
            }
        }
        invoke(output, "setAttribute", {name, newAttribute});
    });
    invoke(output, "setIndex", {nativeBufferAttributeConstructor().construct({compactedIndices, 1})});
    return output;
}
}

std::shared_ptr<BufferGeometry> SimplifyModifier::modify(const std::shared_ptr<BufferGeometry>& geometry,
                                                         double count) const {
    if (!geometry) throw JSTypeError("Cannot read properties of null (reading 'getIndex')");
    const auto input = geometry->getIndex() ? geometry : BufferGeometryUtils::mergeVertices(geometry);
    const auto simplified = simplifyIndexed(IndexedGeometryView(*input), count);
    auto output = std::make_shared<BufferGeometry>();
    const auto attributes = simplified.get("attributes");
    for (const auto& name : attributes.ownPropertyKeys()) {
        output->setAttribute(name.string(), vertexAttribute(attributes.get(name)));
    }
    output->setIndex(std::dynamic_pointer_cast<BufferAttribute>(vertexAttribute(simplified.get("index"))));
    return output;
}

JSValue SimplifyModifier::modify(const JSValue& geometry, JSValue count) const {
    const auto result = createNativePromiseCapability();
    const auto resume = JSValue::function([](const JSValue&, const Args&, const Args& captured) -> JSValue {
        try {
            const auto& input = captured[0];
            const auto welded = invoke(input, "getIndex").isNull() ? mergeManagedVertices(input) : input;
            captured[2].call({}, {simplifyIndexed(IndexedGeometryView(welded), captured[1])});
        } catch (...) {
            captured[3].call({}, {nativeExceptionValue(std::current_exception())});
        }
        return {};
    }, {geometry, count, result.resolve, result.reject});
    // The linked native library is ready. Await still defers geometry accesses to a microtask.
    awaitNativePromise({}, resume, result.reject);
    return result.promise;
}

JSValue nativeSimplifyModifierConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    auto constructor = JSValue::constructor([](const JSValue&, const Args&, const Args&) -> JSValue { return {}; },
                                            {}, "SimplifyModifier", 0);
    JSPropertyDescriptor method;
    method.value = JSValue::function([](const JSValue&, const Args& args, const Args&) {
        return SimplifyModifier().modify(args.empty() ? JSValue{} : args[0], args.size() < 2 ? JSValue{} : args[1]);
    }, {}, "modify", 2);
    method.writable = method.configurable = true;
    constructor.get("prototype").defineProperty("modify", method);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
