#include "modifiers/SimplifyModifier.h"

#include "core/InterleavedBufferAttribute.h"
#include "core/JSGlobal.h"
#include "core/JSJSON.h"
#include "core/JSPromise.h"
#include "core/NativeObject.h"

#include <cmath>
#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue invoke(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue createAttribute(const JSValue& spec, const JSValue& interleaved) {
    JSValue attribute;
    if (spec.hasOwn("buffer")) {
        attribute = InterleavedBufferAttribute::constructor().construct({interleaved.get(spec.get("buffer")),
            spec.get("width"), spec.get("offset"), spec.get("normalized")});
    } else {
        const auto array = nativeGlobalBinding(spec.get("type").toString()).construct({spec.get("values")});
        const auto constructor = spec.get("half").toBoolean() ? nativeFloat16BufferAttributeConstructor() : nativeBufferAttributeConstructor();
        attribute = constructor.construct({array, spec.get("width"), spec.get("normalized")});
        invoke(attribute, "setUsage", {35048});
    }
    attribute.set("name", "source");
    return attribute;
}

JsonValue encodeArray(const JSValue& array) {
    JsonValue::Array values;
    for (double i = 0, size = array.get("length").toNumber(); i < size; ++i) {
        const double value = array.get(i).toNumber();
        if (value == 0 && std::signbit(value)) values.emplace_back("-0");
        else if (!std::isfinite(value)) values.emplace_back(JSValue(value).toString());
        else values.emplace_back(value);
    }
    return JsonValue::Object{{"type", array.get("constructor").get("name").toString()}, {"values", std::move(values)}};
}

JsonValue encodeAttribute(const JSValue& attr) {
    auto result = encodeArray(attr.get("array"));
    result["width"] = attr.get("itemSize").toNumber();
    result["normalized"] = attr.get("normalized").toBoolean();
    result["name"] = attr.get("name").toString();
    result["usage"] = attr.get("usage").isUndefined() ? JsonValue(nullptr) : JsonValue(attr.get("usage").toNumber());
    result["interleaved"] = attr.get("isInterleavedBufferAttribute").toBoolean();
    result["half"] = attr.get("isFloat16BufferAttribute").toBoolean();
    return result;
}

JsonValue encodeGeometry(const JSValue& geometry) {
    const auto index = invoke(geometry, "getIndex");
    const auto attributes = geometry.get("attributes");
    JsonValue result = JsonValue::Object{{"index", index.isNull() ? JsonValue(nullptr) : encodeAttribute(index)},
        {"name", geometry.get("name").toString()}, {"attrs", JsonValue::Object{}},
        {"morphs", JsonValue::Object{}}, {"morphTargetsRelative", geometry.get("morphTargetsRelative").toBoolean()}};
    for (const auto& key : attributes.ownPropertyKeys()) result["attrs"][key.string()] = encodeAttribute(attributes.get(key));
    const auto morphs = geometry.get("morphAttributes");
    for (const auto& key : morphs.ownPropertyKeys()) {
        const auto targets = morphs.get(key);
        JsonValue::Array encoded;
        for (double i = 0; i < double(targets.length()); ++i) encoded.push_back(encodeAttribute(targets.get(i)));
        result["morphs"][key.string()] = std::move(encoded);
    }
    return result;
}

JSValue describeTypedGeometry(const std::shared_ptr<BufferGeometry>& typed) {
    auto geometry = nativeBufferGeometryConstructor().construct();
    geometry.set("name", typed->name);
    for (const auto& [name, attribute] : typed->attributes) {
        invoke(geometry, "setAttribute", {name, nativeAttribute(attribute)});
    }
    auto morphs = geometry.get("morphAttributes");
    for (const auto& [name, attributes] : typed->morphAttributes) {
        auto targets = JSValue::array();
        double i = 0;
        for (const auto& attribute : attributes) targets.set(i++, nativeAttribute(attribute));
        morphs.set(name, targets);
    }
    geometry.set("morphTargetsRelative", typed->morphTargetsRelative);
    invoke(geometry, "setIndex", {nativeAttribute(typed->getIndex())});
    return geometry;
}

JsonValue encodeError(const JSValue& error) {
    return JsonValue::Object{{"name", error.get("name").toString()}, {"message", error.get("message").toString()}};
}

void setPosition(const JSValue& geometry, const JSValue& update) {
    if (!update.isUndefined()) invoke(invoke(geometry, "getAttribute", {"position"}), "setZ", {update.get(JSValue(0)), update.get(JSValue(1))});
}

JsonValue run(const JSValue& row, bool managed) {
    const auto typed = managed ? std::shared_ptr<BufferGeometry>{} : std::make_shared<BufferGeometry>();
    auto geometry = nativeBufferGeometryConstructor().construct();
    auto interleaved = JSValue::object(nullptr);
    const auto buffers = row.get("buffers");
    if (!buffers.isUndefined()) {
        for (const auto& key : buffers.ownPropertyKeys()) {
            const auto spec = buffers.get(key);
            const auto array = nativeGlobalBinding(spec.get("type").toString()).construct({spec.get("values")});
            interleaved.set(key, InterleavedBuffer::constructor().construct({array, spec.get("stride")}));
        }
    }
    const auto attrs = row.get("attrs");
    for (const auto& key : attrs.ownPropertyKeys()) {
        const auto attr = createAttribute(attrs.get(key), interleaved);
        if (typed) typed->setAttribute(key.string(), vertexAttribute(attr));
        invoke(geometry, "setAttribute", {key, attr});
    }
    const auto morphSpecs = row.get("morphs");
    if (morphSpecs.isObject()) {
        auto morphs = geometry.get("morphAttributes");
        for (const auto& key : morphSpecs.ownPropertyKeys()) {
            const auto list = morphSpecs.get(key);
            auto targets = JSValue::array();
            for (double i = 0; i < double(list.length()); ++i) {
                const auto attribute = createAttribute(list.get(i), interleaved);
                if (typed) typed->morphAttributes[key.string()].push_back(vertexAttribute(attribute));
                targets.set(i, attribute);
            }
            if (managed && row.get("rejectMorphMap").toBoolean()) {
                targets.set("map", JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
                    throw JSTypeError("morph target map rejected");
                }));
            }
            morphs.set(key, targets);
        }
    }
    const bool morphTargetsRelative = row.get("morphTargetsRelative").toBoolean();
    if (typed) typed->morphTargetsRelative = morphTargetsRelative;
    geometry.set("morphTargetsRelative", morphTargetsRelative);
    const auto spec = row.get("indices");
    if (!spec.isUndefined()) {
        auto array = nativeGlobalBinding(spec.get("type").toString()).construct({spec.get("values")});
        if (spec.hasOwn("slice")) array = invoke(array, "subarray", {spec.get("slice")});
        const auto attr = nativeBufferAttributeConstructor().construct({array, 1});
        if (typed) typed->setIndex(std::dynamic_pointer_cast<BufferAttribute>(vertexAttribute(attr)));
        invoke(geometry, "setIndex", {attr});
    }
    if (typed) typed->name = "input";
    geometry.set("name", "input");

    const auto count = row.get("remove");
    const auto update = row.get("updatePosition");
    JsonValue before;
    JSValue simplified;
    JSValue error;
    JSValue welded;
    bool deferred = true;
    bool fresh = false;
    if (managed) {
        auto observed = JSValue::object();
        observed.set("touched", false);
        geometry.set("getIndex", JSValue::function([](const JSValue& self, const Args&, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("touched", true);
            return captures[1].call(self);
        }, {observed, geometry.get("getIndex")}));
        if (row.get("observeWeldedMorphs").toBoolean()) {
            geometry.set("clone", JSValue::function([](const JSValue& self, const Args&, const Args& captures) {
                const auto clone = captures[1].call(self);
                auto state = captures[0];
                state.set("welded", clone);
                return clone;
            }, {observed, geometry.get("clone")}));
        }
        const auto modifier = nativeSimplifyModifierConstructor().construct();
        const auto pending = invoke(modifier, "modify", {geometry, count});
        deferred = !observed.get("touched").toBoolean();
        setPosition(geometry, update);
        before = encodeGeometry(geometry);
        const auto observe = [&](const char* field) {
            return JSValue::function([](const JSValue&, const Args& args, const Args& captured) -> JSValue {
                auto state = captured[0];
                state.set(captured[1], args[0]);
                return {};
            }, {observed, field});
        };
        invoke(pending, "then", {observe("value"), observe("error")});
        drainMicrotasks();
        welded = observed.get("welded");
        simplified = observed.get("value");
        fresh = !simplified.strictEquals(geometry);
        error = observed.get("error");
    } else {
        setPosition(geometry, update);
        before = encodeGeometry(geometry);
        try {
            const auto output = SimplifyModifier().modify(typed, count.toNumber());
            fresh = output != typed;
            simplified = describeTypedGeometry(output);
        } catch (...) {
            error = nativeExceptionValue(std::current_exception());
        }
    }
    JsonValue result = JsonValue::Object{{"sourceUnchanged", before == encodeGeometry(geometry)}, {"deferred", deferred}};
    if (simplified.isUndefined()) {
        result["error"] = encodeError(error);
        return result;
    }
    if (!welded.isUndefined()) {
        result["welded"] = encodeGeometry(welded);
        const auto position = invoke(welded, "getAttribute", {"position"});
        const auto morph = welded.get("morphAttributes").get("position").get(JSValue(0));
        result["welded"]["sharedMorphBuffer"] = position.get("data").strictEquals(morph.get("data"));
    }
    result["result"] = encodeGeometry(simplified);
    result["fresh"] = fresh;
    const auto inputIndex = invoke(geometry, "getIndex");
    const auto outputIndex = invoke(simplified, "getIndex");
    bool freshBuffers = inputIndex.isNull() ||
        !inputIndex.get("array").get("buffer").strictEquals(outputIndex.get("array").get("buffer"));
    const auto attrsOut = simplified.get("attributes");
    for (const auto& key : attrsOut.ownPropertyKeys()) {
        const auto original = geometry.get("attributes").get(key).get("array").get("buffer");
        const auto updated = attrsOut.get(key).get("array").get("buffer");
        freshBuffers = freshBuffers && !original.strictEquals(updated);
    }
    result["freshBuffers"] = freshBuffers;
    return result;
}
}

int main() {
    for (std::string line; std::getline(std::cin, line);) {
        try {
            const auto row = nativeJSONParse(line);
            const auto one = [&](bool managed) {
                try { return run(row, managed); }
                catch (const std::exception& error) {
                    throw std::runtime_error(std::string(managed ? "managed " : "typed ") + row.get("name").toString() + ": " + error.what());
                }
            };
            const JsonValue::Array outputs{one(false), one(true)};
            std::cout << JsonValue(outputs).dump() << '\n';
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}
