// Port of examples/jsm/loaders/materialx/MaterialXHextile.js at the revision in upstream.json.
#include "loaders/materialx/MaterialXHextile.h"

#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

#include <array>
#include <cmath>
#include <numbers>

namespace MaterialXHextile {
namespace {
const double sqrt3Times2 = std::sqrt(3.0) * 2;
constexpr double epsilon = 1e-6;
constexpr double piOver180 = std::numbers::pi / 180;

// Keep the lexical TSL bindings in the caller's realm while constructing the graph.
struct Operation {
    explicit Operation(const char* name) : function(nativeTSLBaseBinding(name)) {}
    JSValue operator()(const std::vector<JSValue>& args) const { return function.call({}, args); }
    JSValue function;
};

struct Nodes {
    Operation abs{"abs"}, add{"add"}, clamp{"clamp"}, cos{"cos"}, dFdx{"dFdx"}, dFdy{"dFdy"},
        div{"div"}, dot{"dot"}, element{"element"}, floor{"floor"}, fract{"fract"}, max{"max"},
        mix{"mix"}, mul{"mul"}, pow{"pow"}, sin{"sin"}, step{"step"}, sub{"sub"}, vec2{"vec2"}, vec3{"vec3"};

    JSValue hash(const JSValue& point) const {
        const auto x = element({point, 0}), y = element({point, 1});
        const auto p3Base = vec3({x, y, x});
        const auto p3Fract = fract({mul({p3Base, vec3({0.1031, 0.103, 0.0973})})});
        const auto yzx = vec3({element({p3Fract, 1}), element({p3Fract, 2}), element({p3Fract, 0})});
        const auto p3 = add({p3Fract, dot({p3Fract, add({yzx, 33.33})})});
        const auto lhs = add({vec2({element({p3, 0}), element({p3, 0})}),
                              vec2({element({p3, 1}), element({p3, 2})})});
        const auto rhs = vec2({element({p3, 2}), element({p3, 1})});
        return fract({mul({lhs, rhs})});
    }

    JSValue schlickGain(const JSValue& x, const JSValue& r) const {
        const auto rr = clamp({r, 0.001, 0.999});
        const auto a = mul({sub({div({1, rr}), 2}), sub({1, mul({2, x})})});
        const auto low = div({x, add({a, 1})});
        const auto high = div({sub({a, x}), sub({a, 1})});
        return mix({low, high, step({0.5, x})});
    }

    JSValue normalizeBlendWeights(const JSValue& weights) const {
        const auto wx = element({weights, 0}), wy = element({weights, 1}), wz = element({weights, 2});
        return div({weights, add({add({wx, wy}), wz})});
    }

    JSValue tileCenter(const JSValue& tileId) const {
        const auto scaled = div({tileId, sqrt3Times2});
        const auto sx = element({scaled, 0}), sy = element({scaled, 1});
        return vec2({add({sx, mul({0.5, sy})}), mul({0.8660254, sy})});
    }

    JSValue rotate2d(const JSValue& point, const JSValue& sine, const JSValue& cosine) const {
        return vec2({sub({mul({cosine, element({point, 0})}), mul({sine, element({point, 1})})}),
                     add({mul({sine, element({point, 0})}), mul({cosine, element({point, 1})})})});
    }

    JSValue transform(const JSValue& delta, const JSValue& rotation, const JSValue& scale) const {
        const auto sine = sin({rotation}), cosine = cos({rotation});
        const auto rotated = rotate2d(delta, sine, cosine);
        const auto safeScale = max({scale, epsilon});
        return div({rotated, vec2({safeScale, safeScale})});
    }
};
} // namespace

JSValue mxHextileComputeBlendWeights(const JSValue& luminanceWeights, const JSValue& tileWeights,
                                    const JSValue& falloff) {
    const Nodes n;
    const auto weighted = n.mul({luminanceWeights, n.pow({tileWeights, n.vec3({7, 7, 7})})});
    const auto normalized = n.normalizeBlendWeights(weighted);
    const auto gained = n.vec3({n.schlickGain(n.element({normalized, 0}), falloff),
                                n.schlickGain(n.element({normalized, 1}), falloff),
                                n.schlickGain(n.element({normalized, 2}), falloff)});
    const auto gainedNormalized = n.normalizeBlendWeights(gained);
    const auto applyFalloff = n.step({epsilon, n.abs({n.sub({falloff, 0.5})})});
    return n.mix({normalized, gainedNormalized, applyFalloff});
}

JSValue mxHextileCoord(const JSValue& coord, const JSValue& rotation, const JSValue& rotationRange,
                      const JSValue& scale, const JSValue& scaleRange,
                      const JSValue& offset, const JSValue& offsetRange) {
    const Nodes n;
    const auto st = n.mul({coord, sqrt3Times2});
    const auto skewed = n.vec2({n.add({n.element({st, 0}), n.mul({-0.57735027, n.element({st, 1})})}),
                                n.mul({1.15470054, n.element({st, 1})})});
    const auto stFrac = n.fract({skewed});
    const auto tx = n.element({stFrac, 0}), ty = n.element({stFrac, 1});
    const auto tz = n.sub({n.sub({1, tx}), ty});
    const auto s = n.step({0, n.sub({0, tz})});
    const auto s2 = n.sub({n.mul({2, s}), 1});
    const auto w1 = n.mul({n.sub({0, tz}), s2});
    const auto w2 = n.sub({s, n.mul({ty, s2})}), w3 = n.sub({s, n.mul({tx, s2})});
    const auto baseId = n.floor({skewed}), oneMinusS = n.sub({1, s});
    const std::array ids{n.add({baseId, n.vec2({s, s})}),
                         n.add({baseId, n.vec2({s, oneMinusS})}),
                         n.add({baseId, n.vec2({oneMinusS, s})})};
    const std::array centers{n.tileCenter(ids[0]), n.tileCenter(ids[1]), n.tileCenter(ids[2])};
    const auto seedOffset = n.vec2({0.12345, 0.12345});
    const std::array random{n.hash(n.add({ids[0], seedOffset})), n.hash(n.add({ids[1], seedOffset})),
                            n.hash(n.add({ids[2], seedOffset}))};

    const auto rr = n.vec2({n.mul({n.element({rotationRange, 0}), piOver180}),
                            n.mul({n.element({rotationRange, 1}), piOver180})});
    const auto rrMin = n.element({rr, 0}), rrMax = n.element({rr, 1});
    const auto randX = n.vec3({n.element({random[0], 0}), n.element({random[1], 0}), n.element({random[2], 0})});
    const auto rotations = n.mix({n.vec3({rrMin, rrMin, rrMin}), n.vec3({rrMax, rrMax, rrMax}), n.mul({randX, rotation})});
    const auto randY = n.vec3({n.element({random[0], 1}), n.element({random[1], 1}), n.element({random[2], 1})});
    const auto scaleMin = n.element({scaleRange, 0}), scaleMax = n.element({scaleRange, 1});
    const auto randomScale = n.mix({n.vec3({scaleMin, scaleMin, scaleMin}), n.vec3({scaleMax, scaleMax, scaleMax}), randY});
    const auto scales = n.mix({n.vec3({1, 1, 1}), randomScale, scale});
    const auto offsetMin = n.element({offsetRange, 0}), offsetMax = n.element({offsetRange, 1});
    std::array<JSValue, 3> offsets;
    for (int i = 0; i < 3; ++i) {
        offsets[i] = n.mix({n.vec2({offsetMin, offsetMin}), n.vec2({offsetMax, offsetMax}), n.mul({random[i], offset})});
    }

    const auto dx = n.dFdx({coord}), dy = n.dFdy({coord});
    const auto transform = [&](const JSValue& v, int i) {
        const auto angle = n.element({rotations, i}), sampleScale = n.element({scales, i});
        return n.transform(v, angle, sampleScale);
    };
    const auto threeTiles = [](auto makeNode) {
        auto array = JSValue::array();
        for (int i = 0; i < 3; ++i)
            TSLFunctionRuntime::own(array, std::to_string(i).c_str(), makeNode(i));
        return array;
    };
    auto result = JSValue::object();
    TSLFunctionRuntime::own(result, "coords", threeTiles([&](int i) {
        const auto angle = n.element({rotations, i}), sampleScale = n.element({scales, i});
        const auto delta = n.sub({coord, centers[i]});
        return n.add({n.add({n.transform(delta, angle, sampleScale), centers[i]}), offsets[i]});
    }));
    TSLFunctionRuntime::own(result, "ddx", threeTiles([&](int i) { return transform(dx, i); }));
    TSLFunctionRuntime::own(result, "ddy", threeTiles([&](int i) { return transform(dy, i); }));
    TSLFunctionRuntime::own(result, "weights", n.vec3({w1, w2, w3}));
    return result;
}
} // namespace MaterialXHextile
