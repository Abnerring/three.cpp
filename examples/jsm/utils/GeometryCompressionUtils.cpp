// Native implementation of the public GeometryCompressionUtils algorithms in three.js 11738a9d.
#include "utils/GeometryCompressionUtils.h"

#include "core/BufferGeometry.h"
#include "core/JSParseInt.h"
#include "core/NativeObject.h"
#include "math/Interpolant.h"
#include "math/JSNumberMath.h"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>

namespace GeometryCompressionUtils {
namespace {

struct TypedGeometry {
    BufferGeometry& geometry;
    JSValue attribute(const char* key) const {
        const auto found = geometry.getAttribute(key);
        return found ? nativeAttribute(found) : JSValue{};
    }
    void replace(const char* key, const std::shared_ptr<BufferAttribute>& next) const {
        geometry.setAttribute(key, next);
    }
    void cacheBounds() const {
        if (!geometry.boundingBox) geometry.computeBoundingBox();
        if (!geometry.boundingSphere) geometry.computeBoundingSphere();
    }
};

struct ManagedGeometry {
    const JSValue& geometry;
    JSValue attribute(const char* key) const { return geometry.get("attributes").get(key); }
    void replace(const char* key, const std::shared_ptr<BufferAttribute>& next) const {
        geometry.get("setAttribute").call(geometry, {key, next->object()});
    }
    void cacheBounds() const {
        const auto box = geometry.get("boundingBox");
        if (box.isNull() || box.isUndefined()) geometry.get("computeBoundingBox").call(geometry);
        const auto sphere = geometry.get("boundingSphere");
        if (sphere.isNull() || sphere.isUndefined()) geometry.get("computeBoundingSphere").call(geometry);
    }
};

JSValue sourceAttribute(const auto& geom, const char* key, const char* method) {
    auto attribute = geom.attribute(key);
    if (!attribute.toBoolean()) {
        std::cerr << "THREE.GeometryCompressionUtils." << method << "(): Geometry must contain "
                  << key << " attribute.\n";
    }
    if (attribute.isUndefined() || attribute.isNull()) {
        throw JSTypeError("Cannot read properties of " + attribute.toString() + " (reading 'isPacked')");
    }
    return attribute;
}

JSValue read(const JSValue& array, std::size_t index) {
    return array.get(JSValue(double(index)));
}

double arrayLength(const JSValue& array) {
    return array.get("length").toNumber();
}

double jsRound(double value) {
    const double base = std::floor(value);
    return value - base >= 0.5 ? base + 1 : base;
}

double defaultEncode(const JSValue& value, double maxValue) {
    return jsRound(Interpolant_detail::add(value, 1).toNumber() * 0.5 * maxValue);
}

double angleInteger(double value) {
    // parseInt(number) parses its decimal spelling. A scientific exponent ends the integer.
    const double magnitude = std::abs(value);
    if (magnitude == 0 || (magnitude >= 1e-6 && magnitude < 1e21)) return std::trunc(value);
    return nativeParseIntFunction().call({}, {value}).toNumber();
}

template<class T> std::array<int, 2> octEncode(double x, double y, double z) {
    const double sum = std::abs(x) + std::abs(y) + std::abs(z);
    double u = x / sum;
    double v = y / sum;
    const auto sign = [](double n) { return n >= 0 ? 1 : -1; };
    if (z < 0) {
        const double oldU = u;
        u = (1 - std::abs(v)) * sign(oldU);
        v = (1 - std::abs(oldU)) * sign(v);
        const double diff = 1 - std::abs(u) - std::abs(v);
        if (diff > 0) {
            u += (u > 0 ? 1 : -1) * ((diff + 0.001) / 2);
            v += (v > 0 ? 1 : -1) * ((diff + 0.001) / 2);
        }
    }

    constexpr double limit = std::numeric_limits<T>::max();
    const auto candidate = [](double axis, bool ceil) -> int {
        const double n = axis * (limit + 0.5) + (axis < 0 ? 1 : 0);
        if (!std::isfinite(n)) return 0;
        return static_cast<T>(static_cast<int>(ceil ? std::ceil(n) : std::floor(n)));
    };
    std::array<int, 2> best{};
    double bestCos{};
    for (int mode = 0; mode < 4; ++mode) {
        const std::array<int, 2> pair{candidate(u, mode & 1), candidate(v, mode & 2)};
        double a = pair[0] / (pair[0] < 0 ? limit : limit + 1);
        double b = pair[1] / (pair[1] < 0 ? limit : limit + 1);
        const double c = 1 - std::abs(a) - std::abs(b);
        if (c < 0) {
            const double oldA = a;
            a = (1 - std::abs(b)) * sign(oldA);
            b = (1 - std::abs(oldA)) * sign(b);
        }
        const double length = std::sqrt(a*a + b*b + c*c);
        const double cosine = x * (a/length) + y * (b/length) + z * (c/length);
        if (mode == 0 || cosine > bestCos) {
            best = pair;
            bestCos = cosine;
        }
    }
    return best;
}

double jsMin(double a, double b) {
    return std::isnan(a) || std::isnan(b) ? std::numeric_limits<double>::quiet_NaN() : std::fmin(a,b);
}
double jsMax(double a, double b) {
    return std::isnan(a) || std::isnan(b) ? std::numeric_limits<double>::quiet_NaN() : std::fmax(a,b);
}

template<std::size_t N> Uint16Array quantize(const JSValue& array) {
    Uint16Array result(arrayLength(array));
    // The source writes all extrema and reciprocals into Float32Array before using them.
    std::array<float, N> low, high, multiplier;
    low.fill(std::numeric_limits<float>::infinity());
    high.fill(-std::numeric_limits<float>::infinity());
    for (std::size_t i = 0; i < arrayLength(array); i += N) {
        for (std::size_t j = 0; j < N; ++j) low[j] = static_cast<float>(jsMin(low[j], read(array, i+j).toNumber()));
        for (std::size_t j = 0; j < N; ++j) high[j] = static_cast<float>(jsMax(high[j], read(array, i+j).toNumber()));
    }
    for (std::size_t j = 0; j < N; ++j) {
        multiplier[j] = low[j] == high[j] ? 0 : static_cast<float>(65535 / (double(high[j]) - low[j]));
    }
    // The private encoder also returns a local decode matrix. The public compressors only retain this array.
    for (std::size_t i = 0; i < arrayLength(array); i += N) {
        for (std::size_t j = 0; j < N; ++j) {
            result.setIndex(double(i+j), std::floor((read(array, i+j).toNumber() - low[j]) * multiplier[j]));
        }
    }
    return result;
}

template<class T> void install(const auto& geom, const char* key, const T& array, int itemSize, bool normalized) {
    geom.replace(key, std::make_shared<BufferAttribute>(array, itemSize, normalized));
}

template<class T> void octNormals(const auto& geom, const JSValue& array, double count) {
    TypedArray<T> result(count * 2);
    for (std::size_t i = 0; i < arrayLength(array); i += 3) {
        const auto x = read(array, i), y = read(array, i+1), z = read(array, i+2);
        const double nx = x.toNumber(), ny = y.toNumber(), nz = z.toNumber();
        const auto pair = octEncode<T>(nx,ny,nz);
        result.setIndex(double(i/3*2), pair[0]);
        result.setIndex(double(i/3*2+1), pair[1]);
    }
    install(geom, "normal", result, 2, true);
    geom.attribute("normal").set("bytes", double(result.byteLength));
}

bool methodEquals(const JSValue& value, const char* name) {
    return (value.isObject() ? value.toPrimitive() : value).strictEquals(name);
}

void normals(const auto& geom, const JSValue& method) {
    const auto attr = sourceAttribute(geom, "normal", "compressNormals");
    if (attr.get("isPacked").toBoolean()) return;
    if (attr.get("itemSize").toNumber() != 3) {
        std::cerr << "THREE.GeometryCompressionUtils.compressNormals(): normal.itemSize is not 3, which cannot be encoded.\n";
    }
    const auto array = attr.get("array");
    const auto count = attr.get("count");
    if (methodEquals(method, "DEFAULT")) {
        Uint8Array result(count.toNumber() * 3);
        for (std::size_t i = 0; i < arrayLength(array); i += 3) {
            const auto x = read(array, i), y = read(array, i+1), z = read(array, i+2);
            result.setIndex(double(i), defaultEncode(x, 255));
            result.setIndex(double(i+1), defaultEncode(y, 255));
            result.setIndex(double(i+2), defaultEncode(z, 255));
        }
        install(geom, "normal", result, 3, true);
        geom.attribute("normal").set("bytes", double(result.byteLength));
    } else if (methodEquals(method, "OCT1Byte")) {
        octNormals<std::int8_t>(geom, array, count.toNumber());
    } else if (methodEquals(method, "OCT2Byte")) {
        octNormals<std::int16_t>(geom, array, count.toNumber());
    } else if (methodEquals(method, "ANGLES")) {
        Uint16Array result(count.toNumber() * 2);
        for (std::size_t i = 0; i < arrayLength(array); i += 3) {
            const auto x = read(array, i), y = read(array, i+1), z = read(array, i+2);
            const double ny = y.toNumber(), nx = x.toNumber();
            result.setIndex(double(i/3*2), angleInteger(0.5 * (1 + JSNumberMath::atan2(ny,nx)/std::numbers::pi) * 65535));
            result.setIndex(double(i/3*2+1), angleInteger(0.5 * Interpolant_detail::add(1, z).toNumber() * 65535));
        }
        install(geom, "normal", result, 2, true);
        geom.attribute("normal").set("bytes", double(result.byteLength));
    } else {
        std::cerr << "Unrecognized encoding method, should be `DEFAULT` or `ANGLES` or `OCT`. \n";
    }
    geom.attribute("normal").set("needsUpdate", true);
    geom.attribute("normal").set("isPacked", true);
    geom.attribute("normal").set("packingMethod", method);
}

void positions(const auto& geom) {
    const auto attr = sourceAttribute(geom, "position", "compressPositions");
    if (attr.get("isPacked").toBoolean()) return;
    if (attr.get("itemSize").toNumber() != 3) {
        std::cerr << "THREE.GeometryCompressionUtils.compressPositions(): position.itemSize is not 3, which cannot be packed.\n";
    }
    const auto result = quantize<3>(attr.get("array"));
    geom.cacheBounds();
    install(geom, "position", result, 3, false);
    geom.attribute("position").set("isPacked",true);
    geom.attribute("position").set("needsUpdate",true);
    geom.attribute("position").set("bytes",double(result.byteLength));
}

void uvs(const auto& geom) {
    const auto attr = sourceAttribute(geom, "uv", "compressUvs");
    if (attr.get("isPacked").toBoolean()) return;
    const auto array = attr.get("array");
    double low = std::numeric_limits<double>::infinity(), high = -low;
    for (std::size_t i = 0; i < arrayLength(array); ++i) {
        low = jsMin(low, read(array,i).toNumber());
        high = jsMax(high, read(array,i).toNumber());
    }
    const bool normalized = low >= -1 && high <= 1;
    auto result = normalized ? Uint16Array(arrayLength(array)) : quantize<2>(array);
    if (normalized) {
        for (std::size_t i = 0; i < arrayLength(array); i += 2) {
            const auto u = read(array, i), v = read(array, i+1);
            result.setIndex(double(i), defaultEncode(u,65535));
            result.setIndex(double(i+1), defaultEncode(v,65535));
        }
    }
    install(geom, "uv", result, 2, normalized);
    geom.attribute("uv").set("isPacked",true);
    geom.attribute("uv").set("needsUpdate",true);
    geom.attribute("uv").set("bytes",double(result.byteLength));
}
} // namespace

void compressNormals(BufferGeometry& geometry, const JSValue& method) { normals(TypedGeometry{geometry}, method); }
void compressPositions(BufferGeometry& geometry) { positions(TypedGeometry{geometry}); }
void compressUvs(BufferGeometry& geometry) { uvs(TypedGeometry{geometry}); }
void compressNormals(const JSValue& geometry, const JSValue& method) { normals(ManagedGeometry{geometry}, method); }
void compressPositions(const JSValue& geometry) { positions(ManagedGeometry{geometry}); }
void compressUvs(const JSValue& geometry) { uvs(ManagedGeometry{geometry}); }

} // namespace GeometryCompressionUtils
