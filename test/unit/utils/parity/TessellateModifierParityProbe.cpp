#include "modifiers/TessellateModifier.h"

#include "core/InterleavedBufferAttribute.h"
#include "core/JSJSON.h"
#include "core/NativeObject.h"

#include <cmath>
#include <iostream>

namespace {
JsonValue numbers(const JSValue& array) {
    JsonValue::Array result;
    for (double i = 0, n = array.get("length").toNumber(); i < n; ++i) {
        const double value = array.get(JSValue(i)).toNumber();
        if (value == 0 && std::signbit(value)) result.emplace_back("-0");
        else if (!std::isfinite(value)) result.emplace_back(JSValue(value).toString());
        else result.emplace_back(value);
    }
    return result;
}

JsonValue snapshotAttribute(const JSValue& attribute) {
    return JsonValue::Object{
        {"width", attribute.get("itemSize").toNumber()}, {"normalized", attribute.get("normalized").toBoolean()},
        {"type", attribute.get("array").get("constructor").get("name").toString()},
        {"values", numbers(attribute.get("array"))}
    };
}

JsonValue run(const JSValue& row, bool managed) {
    BufferGeometry typed;
    auto geometry = nativeBufferGeometryConstructor().construct();
    const auto attrs = row.get("attrs");
    for (const auto& key : attrs.ownPropertyKeys()) {
        const auto spec = attrs.get(key);
        const auto raw = spec.get("values");
        std::vector<double> values;
        for (double i = 0, n = raw.get("length").toNumber(); i < n; ++i)
            values.push_back(raw.get(JSValue(i)).toNumber());
        const auto width = spec.get("width").toNumber();
        const auto normalized = spec.get("normalized").toBoolean();
        std::shared_ptr<VertexAttribute> attr;
        if (spec.hasOwn("stride")) {
            attr = std::make_shared<InterleavedBufferAttribute>(InterleavedBuffer(Float64Array(values),
                spec.get("stride")).object(), width, spec.get("offset"), normalized);
        } else if (spec.get("bytes").toBoolean()) {
            attr = std::make_shared<BufferAttribute>(Uint8Array(values), width, normalized);
        } else {
            attr = std::make_shared<BufferAttribute>(Float64Array(values), width, normalized);
        }
        typed.setAttribute(key.toString(), attr);
        geometry.get("setAttribute").call(geometry, {key, nativeAttribute(attr)});
    }
    if (row.hasOwn("indices")) {
        const auto indices = row.get("indices");
        std::vector<std::uint32_t> values;
        for (double i = 0, n = indices.get("length").toNumber(); i < n; ++i)
            values.push_back(static_cast<std::uint32_t>(indices.get(JSValue(i)).toNumber()));
        typed.setIndex(values);
        geometry.get("setIndex").call(geometry, {indices});
    }
    typed.name = "input";
    typed.addGroup(0, 3, 2);
    geometry.set("name", "input");
    geometry.get("addGroup").call(geometry, {0, 3, 2});
    TessellateModifier modifier;
    if (row.hasOwn("edge")) modifier.maxEdgeLength = row.get("edge").toNumber();
    if (row.hasOwn("iterations")) modifier.maxIterations = row.get("iterations").toNumber();
    JsonValue result = JsonValue::Object{};
    JsonValue attributes = JsonValue::Object{};
    const auto original = geometry.get("attributes").get("position");
    const auto before = original.isUndefined() ? JsonValue(nullptr) : numbers(original.get("array"));
    auto record = [&](const JSValue& key, const JSValue& attr) {
        const auto source = geometry.get("attributes").get(key);
        auto snapshot = snapshotAttribute(attr);
        snapshot["separateBuffer"] = !attr.get("array").get("buffer").strictEquals(source.get("array").get("buffer"));
        attributes[key.toString()] = std::move(snapshot);
    };
    if (managed) {
        const auto output = modifier.modify(geometry);
        result["fresh"] = !output.strictEquals(geometry);
        result["indexNull"] = output.get("index").isNull();
        result["name"] = output.get("name").toString();
        result["groups"] = output.get("groups").get("length").toNumber();
        const auto out = output.get("attributes");
        for (const auto& key : out.ownPropertyKeys()) record(key, out.get(key));
    } else {
        const auto output = modifier.modify(typed);
        result["fresh"] = output.get() != &typed;
        result["indexNull"] = !output->index;
        result["name"] = output->name;
        result["groups"] = output->groups.size();
        for (const auto& [key, attr] : output->attributes) record(key, nativeAttribute(attr));
    }
    result["attrs"] = std::move(attributes);
    result["sourceUnchanged"] = before == numbers(original.get("array")) &&
        typed.name == "input" && geometry.get("name").strictEquals("input");
    return result;
}
}

int main() {
    std::string line;
    try {
        while (std::getline(std::cin, line)) {
            const auto row = nativeJSONParse(line);
            JsonValue::Array both;
            for (bool managed : {false, true}) {
                try { both.push_back(run(row, managed)); }
                catch (const JSTypeError&) { both.emplace_back("TypeError"); }
            }
            std::cout << JsonValue(std::move(both)).dump() << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
