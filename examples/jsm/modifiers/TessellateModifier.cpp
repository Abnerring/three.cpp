#include "modifiers/TessellateModifier.h"

#include "core/JSGlobal.h"
#include "core/NativeObject.h"
#include "math/Interpolant.h"

#include <array>
#include <vector>

namespace {
constexpr std::array names{"position", "normal", "color", "uv", "uv1"};
constexpr std::array widths{3, 3, 3, 2, 2};

// The first pass reads raw attributes, including normalized and interleaved input.
// Later passes use the unrounded values pushed by the preceding pass.
template<class T> struct Channel {
    JSValue source;
    std::vector<T> values;
    std::vector<T> next;
    std::array<std::array<T, 3>, 4> vertex;
    bool present = false;
};

double difference(double a, double b) { return a - b; }
double difference(const JSValue& a, const JSValue& b) { return Interpolant_detail::subtract(a, b); }
double midpoint(double a, double b) { return a + (b - a) * 0.5; }
JSValue midpoint(const JSValue& a, const JSValue& b) {
    return Interpolant_detail::add(a, difference(b, a) * 0.5);
}

template<class T> double distanceSquared(const std::array<T, 3>& a, const std::array<T, 3>& b) {
    const double dx = difference(a[0], b[0]);
    const double dy = difference(a[1], b[1]);
    const double dz = difference(a[2], b[2]);
    return dx * dx + dy * dy + dz * dz;
}

template<class T> T readSource(const JSValue& array, std::size_t index) {
    const auto value = array.get(JSValue(double(index)));
    if constexpr (std::is_same_v<T, double>) return value.toNumber();
    else return value;
}

template<class T> void appendTriangle(std::array<Channel<T>, 5>& channels, int a, int b, int c) {
    for (std::size_t k = 0; k < channels.size(); ++k) {
        auto& channel = channels[k];
        if (!channel.present) continue;
        for (const int corner : {a, b, c}) {
            const auto& v = channel.vertex[corner];
            channel.next.insert(channel.next.end(), v.begin(), v.begin() + widths[k]);
        }
    }
}

template<class T> void bisect(std::array<Channel<T>, 5>& channels, int a, int b) {
    for (std::size_t k = 0; k < channels.size(); ++k) {
        auto& channel = channels[k];
        if (!channel.present) continue;
        for (int j = 0; j < widths[k]; ++j) {
            channel.vertex[3][j] = midpoint(channel.vertex[a][j], channel.vertex[b][j]);
        }
    }
}

template<class T> auto tessellate(const TessellateModifier& modifier, auto getAttribute, auto makeGeometry, auto install) {
    const double limit = modifier.maxIterations;
    const double maxSquared = modifier.maxEdgeLength * modifier.maxEdgeLength;
    std::array<Channel<T>, 5> channels{};
    channels[0].present = true;
    for (std::size_t k = 1; k < channels.size(); ++k)
        channels[k].present = !getAttribute(names[k]).isUndefined();
    for (std::size_t k = 0; k < channels.size(); ++k)
        if (channels[k].present) channels[k].source = getAttribute(names[k]).get("array");

    bool split = true;
    double iteration = 0;
    while (split && iteration < limit) {
        const bool first = iteration++ == 0;
        split = false;
        const double length = first ? channels[0].source.get("length").toNumber() : double(channels[0].values.size());
        for (std::size_t vertex = 0; vertex * 3 < length; vertex += 3) {
            for (std::size_t k = 0; k < channels.size(); ++k) {
                auto& channel = channels[k];
                if (!channel.present) continue;
                for (int corner = 0; corner < 3; ++corner) {
                    for (int j = 0; j < widths[k]; ++j) {
                        const auto offset = (vertex + corner) * widths[k] + j;
                        channel.vertex[corner][j] = first ? readSource<T>(channel.source, offset) : channel.values[offset];
                    }
                }
            }
            const auto& v = channels[0].vertex;
            const auto ab = distanceSquared(v[0], v[1]);
            const auto bc = distanceSquared(v[1], v[2]);
            const auto ac = distanceSquared(v[0], v[2]);
            if (ab > maxSquared || bc > maxSquared || ac > maxSquared) {
                split = true;
                if (ab >= bc && ab >= ac) {
                    bisect(channels, 0, 1);
                    appendTriangle(channels, 0, 3, 2);
                    appendTriangle(channels, 3, 1, 2);
                } else if (bc >= ab && bc >= ac) {
                    bisect(channels, 1, 2);
                    appendTriangle(channels, 0, 1, 3);
                    appendTriangle(channels, 3, 2, 0);
                } else {
                    bisect(channels, 0, 2);
                    appendTriangle(channels, 0, 1, 3);
                    appendTriangle(channels, 3, 1, 2);
                }
            } else {
                appendTriangle(channels, 0, 1, 2);
            }
        }
        for (auto& channel : channels) {
            channel.values.swap(channel.next);
            channel.next.clear();
        }
    }
    auto result = makeGeometry();
    for (std::size_t k = 0; k < channels.size(); ++k) {
        if (channels[k].present) install(result, names[k], widths[k], channels[k], iteration != 0);
    }
    return result;
}
} // namespace

std::shared_ptr<BufferGeometry> TessellateModifier::modify(BufferGeometry& geometry) const {
    const auto expanded = geometry.index ? geometry.toNonIndexed() : nullptr;
    const auto& input = expanded ? *expanded : geometry;
    return tessellate<double>(*this, [&](const char* name) {
        return input.hasAttribute(name) ? nativeAttribute(input.getAttribute(name)) : JSValue{};
    }, [] { return std::make_shared<BufferGeometry>(); },
    [](auto& output, const char* name, int width, const Channel<double>& channel, bool iterated) {
        if (iterated) {
            output->setAttribute(name, std::make_shared<Float32BufferAttribute>(channel.values, width));
        } else {
            // Float32Array(source) also specifies what happens for empty or absent storage.
            const auto raw = nativeGlobalBinding("Float32Array").construct({channel.source});
            const auto values = animationArray(raw);
            output->setAttribute(name, std::make_shared<Float32BufferAttribute>(
                std::get<Float32Array>(values.storage()), width));
        }
    });
}

std::shared_ptr<BufferGeometry> TessellateModifier::modify(const std::shared_ptr<BufferGeometry>& geometry) const {
    if (!geometry) throw JSTypeError("Cannot read properties of null (reading 'index')");
    return modify(*geometry);
}

JSValue TessellateModifier::modify(const JSValue& geometry) const {
    const auto input = geometry.get("index").isNull() ? geometry : geometry.get("toNonIndexed").call(geometry);
    const auto attributes = input.get("attributes");
    return tessellate<JSValue>(*this, [&](const char* name) { return attributes.get(name); },
        [] { return nativeBufferGeometryConstructor().construct(); },
        [](auto& output, const char* name, int width, const Channel<JSValue>& channel, bool iterated) {
            JSValue values = channel.source;
            if (iterated) {
                values = JSValue::array();
                for (std::size_t i = 0; i < channel.values.size(); ++i)
                    values.set(JSValue(double(i)), channel.values[i]);
            }
            const auto attr = nativeFloat32BufferAttributeConstructor().construct({values, width});
            output.get("setAttribute").call(output, {name, attr});
        });
}
