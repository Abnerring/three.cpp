#include "core/BufferGeometry.h"
#include "core/GLBufferAttribute.h"
#include "core/InterleavedBuffer.h"
#include "core/InterleavedBufferAttribute.h"
#include "core/NativeObject.h"
#include "utils/GeometryCompressionUtils.h"

#include <iostream>
#include <sstream>

namespace {
void compress(const JSValue& geom, const std::string& key, const std::string& method) {
    if (key == "normal") GeometryCompressionUtils::compressNormals(geom, method == "omitted" ? JSValue{} : JSValue(method));
    else if (key == "uv") GeometryCompressionUtils::compressUvs(geom);
    else GeometryCompressionUtils::compressPositions(geom);
}
JsonValue optionalNumber(const JSValue& value) {
    return value.isUndefined() ? JsonValue(nullptr) : JsonValue(value.toNumber());
}
JsonValue caseResult(const std::string& row) {
    std::istringstream input(row);
    std::string key, method, mode;
    int itemSize;
    if (!(input >> key >> method >> mode >> itemSize)) throw std::runtime_error("Invalid row");
    std::vector<double> numbers;
    std::string value;
    while (input >> value) numbers.push_back(std::stod(value));
    const auto geometry = nativeBufferGeometryConstructor().construct();
    JSValue original;
    if (mode == "gpu") {
        original = GLBufferAttribute(JSValue::object(),5126,itemSize,4,1).object();
    } else if (mode == "interleaved" || mode == "interleaved64") {
        const auto interleaved = mode == "interleaved64"
            ? InterleavedBuffer(Float64Array(numbers), 4).object()
            : InterleavedBuffer(Float32Array(numbers), 4).object();
        original = InterleavedBufferAttribute::constructor().construct({interleaved,itemSize,1,true});
    } else if (mode == "strings" || mode == "shrinking") {
        auto array = JSValue::object();
        for (std::size_t i = 0; i < numbers.size(); ++i) {
            const JSValue n(numbers[i]);
            array.set(std::to_string(i), mode == "strings" ? JSValue(n.toString()) : n);
        }
        const double length = double(numbers.size());
        if (mode == "shrinking") {
            array.set("remaining", length);
            JSPropertyDescriptor descriptor;
            descriptor.getter = JSValue::function([](const JSValue& self, const auto&, const auto&) -> JSValue {
                const auto prior = self.get("remaining");
                auto target = self;
                target.set("remaining", 0);
                return prior;
            });
            array.defineProperty("length", descriptor);
        } else {
            array.set("length", length);
        }
        original = JSValue::object();
        original.set("array", array);
        original.set("count", length / itemSize);
        original.set("itemSize", itemSize);
        if (key == "position") {
            auto g = geometry;
            g.set("boundingBox", JSValue::object());
            g.set("boundingSphere", JSValue::object());
        }
    } else if (mode != "missing") {
        original = std::make_shared<BufferAttribute>(Float64Array(numbers), itemSize)->object();
        if (mode == "packed") original.set("isPacked","yes");
    }
    if (!original.isUndefined()) geometry.get("setAttribute").call(geometry,{key,original});
    std::ostringstream messages;
    auto* old = std::cerr.rdbuf(messages.rdbuf());
    std::string error;
    try { compress(geometry,key,method); }
    catch (const JSTypeError&) { error = "TypeError"; }
    catch (const JSRangeError&) { error = "RangeError"; }
    catch (const std::runtime_error& e) { error = "Error"; }
    catch (...) { std::cerr.rdbuf(old); throw; }
    std::cerr.rdbuf(old);

    JsonValue result = JsonValue::Object{};
    result["error"] = error;
    JsonValue::Array warnings;
    std::istringstream lines(messages.str());
    std::string line;
    while (std::getline(lines,line)) {
        if (line.starts_with("THREE.GeometryCompressionUtils.") || line.starts_with("Unrecognized encoding"))
            warnings.emplace_back(line);
    }
    result["warnings"] = std::move(warnings);
    if (error.empty()) {
        const auto packed = geometry.get("attributes").get(key);
        result["original"] = packed.strictEquals(original);
        result["packed"] = packed.get("isPacked").toBoolean();
        result["version"] = optionalNumber(packed.get("version"));
        result["bytes"] = optionalNumber(packed.get("bytes"));
        result["itemSize"] = optionalNumber(packed.get("itemSize"));
        result["normalized"] = packed.get("normalized").toBoolean();
        const auto packing = packed.get("packingMethod");
        result["method"] = packing.isUndefined() ? JsonValue(nullptr) : JsonValue(packing.toString());
        const auto array = packed.get("array");
        if (!array.isUndefined()) {
            result["type"] = array.get("constructor").get("name").toString();
            JsonValue::Array encoded;
            const auto count = array.get("length").toNumber();
            for (unsigned i = 0; i < count; ++i) encoded.push_back(array.get(JSValue(double(i))).toNumber());
            result["array"] = std::move(encoded);
        }
        compress(geometry,key,method);
        result["repeatIdentity"] = geometry.get("attributes").get(key).strictEquals(packed);
        result["repeatVersion"] = optionalNumber(packed.get("version"));
    }
    return result.copyJSON();
}
} // namespace

int main() {
    try {
        JsonValue::Array results;
        std::string row;
        while (std::getline(std::cin,row)) if (!row.empty()) results.push_back(caseResult(row));
        std::cout << JsonValue(std::move(results)).dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
