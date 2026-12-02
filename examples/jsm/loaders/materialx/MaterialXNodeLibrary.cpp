// Native port of examples/jsm/loaders/materialx/MaterialXNodeLibrary.js at the revision in
// upstream.json.
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include "loaders/materialx/MaterialXUtils.h"
#include "nodes/accessors/Camera.h"
#include "nodes/accessors/ModelNode.h"
#include "nodes/accessors/Position.h"
#include "nodes/display/ColorAdjustment.h"
#include "nodes/materialx/MaterialXNodes.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"
#include <numbers>

namespace MaterialXNodeLibrary {
namespace {
using namespace TSLFunctionRuntime;
#include "MaterialXNodeLibrarySources.inc"

// Lexical imports and private helpers are independent of mutable registry entries.
struct Scope {
    JSValue bindings;
    JSValue get(const char* name) const { return bindings.get(name); }
    JSValue operator()(const char* name, const Args& args) const {
        return get(name).call({}, args);
    }
};

template <JSValue (*Body)(const Scope&, const Args&)>
void define(JSValue bindings, const char* name, unsigned arity, const char* source) {
    auto callback = JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) {
            return Body({captures[0]}, args);
        },
        {bindings}, name, arity);
    callback.setFunctionSourceText(source);
    own(bindings, name, callback);
}

JSValue mx_range(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    const auto inLow = arg(args, 1);
    const auto inHigh = arg(args, 2);
    const auto outLow = arg(args, 3);
    const auto outHigh = arg(args, 4);
    auto gamma = arg(args, 5);
    if (gamma.isUndefined())
        gamma = 1;
    const auto inSpan = scope("max", {scope("sub", {inHigh, inLow}), 0.000001});
    const auto normalized = scope("div", {scope("sub", {inNode, inLow}), inSpan});
    const auto reciprocalGamma = scope("div", {1, gamma});
    const auto gammaApplied =
        scope("mul", {scope("pow", {scope("abs", {normalized}), reciprocalGamma}),
                      scope("sign", {normalized})});
    return scope("add", {outLow, scope("mul", {gammaApplied, scope("sub", {outHigh, outLow})})});
}

JSValue mx_open_pbr_anisotropy(const Scope& scope, const Args& args) {
    auto roughness = arg(args, 0);
    if (roughness.isUndefined())
        roughness = 0;
    auto anisotropy = arg(args, 1);
    if (anisotropy.isUndefined())
        anisotropy = 0;
    const auto anisoInvert = scope("sub", {scope("float", {1}), anisotropy});
    const auto anisoInvertSq = scope("mul", {anisoInvert, anisoInvert});
    const auto denom = scope("add", {anisoInvertSq, scope("float", {1})});
    const auto fraction = scope("div", {scope("float", {2}), denom});
    const auto sqrtFraction = scope("sqrt", {fraction});
    const auto roughSq = scope("mul", {roughness, roughness});
    const auto alphaX = scope("mul", {roughSq, sqrtFraction});
    const auto alphaY = scope("mul", {anisoInvert, alphaX});
    return scope("vec2", {alphaX, alphaY});
}

JSValue mx_boolean(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    return MaterialXUtils::toBooleanNode(inNode);
}

JSValue mx_and(const Scope& scope, const Args& args) {
    const auto in1 = arg(args, 0);
    const auto in2 = arg(args, 1);
    return scope("tslAnd", {scope("mx_boolean", {in1}), scope("mx_boolean", {in2})});
}

JSValue mx_or(const Scope& scope, const Args& args) {
    const auto in1 = arg(args, 0);
    const auto in2 = arg(args, 1);
    return scope("tslOr", {scope("mx_boolean", {in1}), scope("mx_boolean", {in2})});
}

JSValue mx_xor(const Scope& scope, const Args& args) {
    const auto in1 = arg(args, 0);
    const auto in2 = arg(args, 1);
    return scope("tslXor", {scope("mx_boolean", {in1}), scope("mx_boolean", {in2})});
}

JSValue mx_not(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    return scope("tslNot", {scope("mx_boolean", {inNode})});
}

JSValue mx_checkerboard(const Scope& scope, const Args& args) {
    const auto color1 = arg(args, 0);
    const auto color2 = arg(args, 1);
    const auto uvtiling = arg(args, 2);
    const auto uvoffset = arg(args, 3);
    const auto texcoord = arg(args, 4);
    const auto tiledUv = scope("sub", {scope("mul", {texcoord, uvtiling}), uvoffset});
    const auto checkerMix =
        scope("mx_modulo", {scope("dot", {scope("floor", {tiledUv}), scope("vec2", {1, 1})}),
                            scope("float", {2})});
    return scope("mix", {color2, color1, checkerMix});
}

JSValue mx_circle(const Scope& scope, const Args& args) {
    const auto texcoord = arg(args, 0);
    const auto center = arg(args, 1);
    const auto radius = arg(args, 2);
    const auto delta = scope("sub", {texcoord, center});
    const auto distanceSquared = scope("dot", {delta, delta});
    const auto radiusSquared = scope("mul", {radius, radius});
    return scope("mx_ifgreater", {distanceSquared, radiusSquared, 0, 1});
}

JSValue mx_normalmap(const Scope& scope, const Args& args) {
    auto value = arg(args, 0);
    if (value.isUndefined())
        value = scope("vec3", {0.5, 0.5, 1});
    auto scale = arg(args, 1);
    if (scale.isUndefined())
        scale = 1;
    auto normal = arg(args, 2);
    if (normal.isUndefined())
        normal = scope("vec3", {0, 0, 1});
    auto tangent = arg(args, 3);
    if (tangent.isUndefined())
        tangent = scope("vec3", {1, 0, 0});
    auto bitangent = arg(args, 4);
    if (bitangent.isUndefined())
        bitangent = scope("vec3", {0, 1, 0});
    const auto mapValue = MaterialXUtils::toVec3Channels(value);
    const auto decoded = scope("sub", {scope("mul", {mapValue, 2}), scope("vec3", {1, 1, 1})});
    const auto safeValue = invoke(invoke(scope("dot", {mapValue, mapValue}), "equal")({0}),
                                  "mix")({decoded, scope("vec3", {0, 0, 1})});
    const auto normalScale = scope("vec2", {scale});
    const auto blended = scope(
        "add",
        {scope("add",
               {scope("mul", {tangent, scope("mul", {scope("element", {safeValue, 0}),
                                                     scope("element", {normalScale, 0})})}),
                scope("mul", {bitangent, scope("mul", {scope("element", {safeValue, 1}),
                                                       scope("element", {normalScale, 1})})})}),
         scope("mul", {normal, scope("element", {safeValue, 2})})});
    return scope("normalize", {blended});
}

JSValue mx_bump(const Scope& scope, const Args& args) {
    const auto height = arg(args, 0);
    auto scale = arg(args, 1);
    if (scale.isUndefined())
        scale = 1;
    auto normal = arg(args, 2);
    if (normal.isUndefined())
        normal = scope("vec3", {0, 0, 1});
    auto tangent = arg(args, 3);
    if (tangent.isUndefined())
        tangent = scope("vec3", {1, 0, 0});
    auto bitangent = arg(args, 4);
    if (bitangent.isUndefined())
        bitangent = scope("vec3", {0, 1, 0});
    return scope("mx_normalmap",
                 {scope("mx_heighttonormal", {height, 1}), scale, normal, tangent, bitangent});
}

JSValue mx_dot(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    return inNode;
}

JSValue mx_viewdirection(const Scope& scope, const Args& args) {
    auto space = arg(args, 0);
    if (space.isUndefined())
        space = "world";
    const auto outputSpace = MaterialXUtils::normalizeSpaceName(space, "world");
    const auto worldDirection = scope(
        "normalize", {scope("sub", {scope.get("positionWorld"), scope.get("cameraPosition")})});
    if (outputSpace.strictEquals("world")) {
        return worldDirection;
    }
    return scope("mx_transformnormal", {worldDirection, "world", outputSpace});
}

JSValue mx_blackbody(const Scope& scope, const Args& args) {
    auto temperature = arg(args, 0);
    if (temperature.isUndefined())
        temperature = 5000;
    const auto temperatureKelvin =
        scope("clamp", {temperature, scope("float", {800}), scope("float", {25000})});
    const auto t = scope("div", {scope("float", {1000}), temperatureKelvin});
    const auto t2 = scope("mul", {t, t});
    const auto t3 = scope("mul", {t2, t});
    const auto lowX = scope("add", {scope("add", {scope("mul", {scope("float", {-0.2661239}), t3}),
                                                  scope("mul", {scope("float", {-0.234358}), t2})}),
                                    scope("add", {scope("mul", {scope("float", {0.8776956}), t}),
                                                  scope("float", {0.17991})})});
    const auto highX =
        scope("add", {scope("add", {scope("mul", {scope("float", {-3.0258469}), t3}),
                                    scope("mul", {scope("float", {2.1070379}), t2})}),
                      scope("add", {scope("mul", {scope("float", {0.2226347}), t}),
                                    scope("float", {0.24039})})});
    const auto xc =
        scope("mx_ifgreatereq", {temperatureKelvin, scope("float", {4000}), highX, lowX});
    const auto xc2 = scope("mul", {xc, xc});
    const auto xc3 = scope("mul", {xc2, xc});
    const auto ycLow =
        scope("add", {scope("add", {scope("mul", {scope("float", {-1.1063814}), xc3}),
                                    scope("mul", {scope("float", {-1.3481102}), xc2})}),
                      scope("add", {scope("mul", {scope("float", {2.18555832}), xc}),
                                    scope("float", {-0.20219683})})});
    const auto ycMid =
        scope("add", {scope("add", {scope("mul", {scope("float", {-0.9549476}), xc3}),
                                    scope("mul", {scope("float", {-1.37418593}), xc2})}),
                      scope("add", {scope("mul", {scope("float", {2.09137015}), xc}),
                                    scope("float", {-0.16748867})})});
    const auto ycHigh =
        scope("add", {scope("add", {scope("mul", {scope("float", {3.081758}), xc3}),
                                    scope("mul", {scope("float", {-5.8733867}), xc2})}),
                      scope("add", {scope("mul", {scope("float", {3.75112997}), xc}),
                                    scope("float", {-0.37001483})})});
    const auto ycLowMid =
        scope("mx_ifgreatereq", {temperatureKelvin, scope("float", {2222}), ycMid, ycLow});
    const auto yc =
        scope("mx_ifgreatereq", {temperatureKelvin, scope("float", {4000}), ycHigh, ycLowMid});
    const auto safeYc = scope("max", {yc, scope("float", {0.000001})});
    const auto xyz = scope(
        "vec3",
        {scope("div", {xc, safeYc}), scope("float", {1}),
         scope("div", {scope("sub", {scope("sub", {scope("float", {1}), xc}), yc}), safeYc})});
    const auto rgb = scope(
        "vec3",
        {scope(
             "add",
             {scope("add", {scope("mul", {scope("float", {3.2406}), scope("element", {xyz, 0})}),
                            scope("mul", {scope("float", {-1.5372}), scope("element", {xyz, 1})})}),
              scope("mul", {scope("float", {-0.4986}), scope("element", {xyz, 2})})}),
         scope(
             "add",
             {scope("add", {scope("mul", {scope("float", {-0.9689}), scope("element", {xyz, 0})}),
                            scope("mul", {scope("float", {1.8758}), scope("element", {xyz, 1})})}),
              scope("mul", {scope("float", {0.0415}), scope("element", {xyz, 2})})}),
         scope(
             "add",
             {scope("add", {scope("mul", {scope("float", {0.0557}), scope("element", {xyz, 0})}),
                            scope("mul", {scope("float", {-0.204}), scope("element", {xyz, 1})})}),
              scope("mul", {scope("float", {1.057}), scope("element", {xyz, 2})})})});
    const auto clampedRgb = scope("max", {rgb, scope("vec3", {0, 0, 0})});
    const auto validYcMask = scope("step", {scope("float", {0.000001}), yc});
    return scope("mix", {scope("vec3", {1, 1, 1}), clampedRgb, validYcMask});
}

JSValue mx_unpremult(const Scope& scope, const Args& args) {
    const auto input = arg(args, 0);
    const auto alpha = scope("element", {input, 3});
    const auto rgb = MaterialXUtils::toVec3Channels(input);
    const auto unpremultiplied =
        invoke(invoke(alpha, "equal")({0}), "mix")({rgb, scope("div", {rgb, alpha})});
    return scope("vec4", {unpremultiplied, alpha});
}

JSValue mx_colorcorrect(const Scope& scope, const Args& args) {
    const auto input = arg(args, 0);
    auto hue = arg(args, 1);
    if (hue.isUndefined())
        hue = 0;
    auto saturationAmount = arg(args, 2);
    if (saturationAmount.isUndefined())
        saturationAmount = 1;
    auto gamma = arg(args, 3);
    if (gamma.isUndefined())
        gamma = 1;
    auto lift = arg(args, 4);
    if (lift.isUndefined())
        lift = 0;
    auto gain = arg(args, 5);
    if (gain.isUndefined())
        gain = 1;
    auto contrast = arg(args, 6);
    if (contrast.isUndefined())
        contrast = 1;
    auto contrastPivot = arg(args, 7);
    if (contrastPivot.isUndefined())
        contrastPivot = 0.5;
    auto exposure = arg(args, 8);
    if (exposure.isUndefined())
        exposure = 0;
    const auto rgbInput = MaterialXUtils::toVec3Channels(input);
    const auto hsv = scope("mx_rgbtohsv", {rgbInput});
    const auto hueAdjusted =
        scope("mx_hsvtorgb", {scope("add", {hsv, scope("vec3", {hue, 0, 0})})});
    const auto saturationAdjusted = scope("mx_saturation", {hueAdjusted, saturationAmount});
    const auto gammaAdjusted = scope("mx_range", {saturationAdjusted, 0, 1, 0, 1, gamma});
    const auto liftApplied =
        scope("add", {scope("mul", {gammaAdjusted, scope("sub", {1, lift})}), lift});
    const auto gainApplied = scope("mul", {liftApplied, gain});
    const auto contrastApplied = scope("mx_contrast", {gainApplied, contrast, contrastPivot});
    const auto exposureApplied = scope("mul", {contrastApplied, scope("pow", {2, exposure})});
    const auto preserveAlpha =
        ((input).toBoolean() && (input.get("nodeType").strictEquals("vec4") ||
                                 input.get("nodeType").strictEquals("color4")));
    return (preserveAlpha ? scope("vec4", {exposureApplied, scope("element", {input, 3})})
                          : exposureApplied);
}

JSValue mx_minus(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    return scope("add", {scope("mul", {mixval, scope("sub", {bg, fg})}),
                         scope("mul", {scope("sub", {1, mixval}), bg})});
}

JSValue mx_difference(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    return scope("add", {scope("mul", {mixval, scope("abs", {scope("sub", {bg, fg})})}),
                         scope("mul", {scope("sub", {1, mixval}), bg})});
}

JSValue mx_screen(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    const auto screened =
        scope("sub", {1, scope("mul", {scope("sub", {1, fg}), scope("sub", {1, bg})})});
    return scope("mix", {bg, screened, mixval});
}

JSValue mx_overlay(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    const auto lowBranch = scope("mul", {scope("mul", {2, fg}), bg});
    const auto highBranch =
        scope("sub",
              {1, scope("mul", {scope("mul", {2, scope("sub", {1, fg})}), scope("sub", {1, bg})})});
    const auto overlayed = scope("mix", {lowBranch, highBranch, scope("step", {0.5, bg})});
    return scope("mix", {bg, overlayed, mixval});
}

JSValue mx_transformnormal(const Scope& scope, const Args& args) {
    auto inNode = arg(args, 0);
    if (inNode.isUndefined())
        inNode = scope("vec3", {0, 0, 1});
    auto fromspace = arg(args, 1);
    if (fromspace.isUndefined())
        fromspace = "world";
    auto tospace = arg(args, 2);
    if (tospace.isUndefined())
        tospace = "world";
    const auto from = MaterialXUtils::normalizeSpaceName(fromspace, "world");
    const auto to = MaterialXUtils::normalizeSpaceName(tospace, "world");
    const auto inNormal = scope("vec3", {inNode});
    if (from.strictEquals(to)) {
        return scope("normalize", {inNormal});
    }
    if ((from.strictEquals("object") && to.strictEquals("world"))) {
        return scope("normalize", {scope("mul", {inNormal, scope.get("modelNormalMatrix")})});
    }
    return scope("normalize",
                 {scope("mul", {inNormal, scope("mat3", {scope.get("modelWorldMatrix")})})});
}

JSValue mx_transformvector(const Scope& scope, const Args& args) {
    auto inNode = arg(args, 0);
    if (inNode.isUndefined())
        inNode = scope("vec3", {0, 0, 0});
    auto fromspace = arg(args, 1);
    if (fromspace.isUndefined())
        fromspace = "world";
    auto tospace = arg(args, 2);
    if (tospace.isUndefined())
        tospace = "world";
    const auto from = MaterialXUtils::normalizeSpaceName(fromspace, "world");
    const auto to = MaterialXUtils::normalizeSpaceName(tospace, "world");
    const auto inVector = scope("vec3", {inNode});
    if (from.strictEquals(to)) {
        return inVector;
    }
    if ((from.strictEquals("object") && to.strictEquals("world"))) {
        return scope("mul", {inVector, scope("mat3", {scope.get("modelWorldMatrix")})});
    }
    return scope("mul", {inVector, scope("mat3", {scope.get("modelWorldMatrixInverse")})});
}

JSValue mx_transformpoint(const Scope& scope, const Args& args) {
    auto inNode = arg(args, 0);
    if (inNode.isUndefined())
        inNode = scope("vec3", {0, 0, 0});
    auto fromspace = arg(args, 1);
    if (fromspace.isUndefined())
        fromspace = "world";
    auto tospace = arg(args, 2);
    if (tospace.isUndefined())
        tospace = "world";
    const auto from = MaterialXUtils::normalizeSpaceName(fromspace, "world");
    const auto to = MaterialXUtils::normalizeSpaceName(tospace, "world");
    const auto inPoint = scope("vec3", {inNode});
    if (from.strictEquals(to)) {
        return inPoint;
    }
    const auto point4 = scope("vec4", {inPoint, 1});
    const auto matrix = ((from.strictEquals("object") && to.strictEquals("world"))
                             ? scope.get("modelWorldMatrix")
                             : scope.get("modelWorldMatrixInverse"));
    const auto transformed4 = scope("mul", {matrix, point4});
    return scope("vec3", {scope("element", {transformed4, 0}), scope("element", {transformed4, 1}),
                          scope("element", {transformed4, 2})});
}

JSValue mx_burn_channel(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    const auto vanishes = invoke(scope("abs", {fg}), "lessThan")({0.000001});
    const auto divisor = invoke(vanishes, "select")({scope("float", {1}), fg});
    const auto composed = scope(
        "add",
        {scope("mul", {mixval, scope("sub", {1, scope("div", {scope("sub", {1, bg}), divisor})})}),
         scope("mul", {scope("sub", {1, mixval}), bg})});
    return invoke(vanishes, "select")({scope("float", {0}), composed});
}

JSValue mx_dodge_channel(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    const auto vanishes = invoke(scope("abs", {scope("sub", {1, fg})}), "lessThan")({0.000001});
    const auto divisor = invoke(vanishes, "select")({scope("float", {1}), scope("sub", {1, fg})});
    const auto composed = scope("add", {scope("mul", {mixval, scope("div", {bg, divisor})}),
                                        scope("mul", {scope("sub", {1, mixval}), bg})});
    return invoke(vanishes, "select")({scope("float", {0}), composed});
}

JSValue isVec3Like(const Scope& scope, const Args& args) {
    const auto node = arg(args, 0);
    return ((node).toBoolean() && ((node.get("nodeType").strictEquals("vec3") ||
                                    node.get("nodeType").strictEquals("color")) ||
                                   node.get("nodeType").strictEquals("color3")));
}

JSValue isVec4Like(const Scope& scope, const Args& args) {
    const auto node = arg(args, 0);
    return ((node).toBoolean() && (node.get("nodeType").strictEquals("vec4") ||
                                   node.get("nodeType").strictEquals("color4")));
}

JSValue applyBlendByChannel(const Scope& scope, const Args& args) {
    const auto channelFunc = arg(args, 0);
    const auto fg = arg(args, 1);
    const auto bg = arg(args, 2);
    auto mixval = arg(args, 3);
    if (mixval.isUndefined())
        mixval = 1;
    if (((scope("isVec4Like", {fg})).toBoolean() || (scope("isVec4Like", {bg})).toBoolean())) {
        return scope(
            "vec4",
            {channelFunc.call({}, {scope("element", {fg, 0}), scope("element", {bg, 0}), mixval}),
             channelFunc.call({}, {scope("element", {fg, 1}), scope("element", {bg, 1}), mixval}),
             channelFunc.call({}, {scope("element", {fg, 2}), scope("element", {bg, 2}), mixval}),
             channelFunc.call({}, {scope("element", {fg, 3}), scope("element", {bg, 3}), mixval})});
    }
    if (((scope("isVec3Like", {fg})).toBoolean() || (scope("isVec3Like", {bg})).toBoolean())) {
        return scope(
            "vec3",
            {channelFunc.call({}, {scope("element", {fg, 0}), scope("element", {bg, 0}), mixval}),
             channelFunc.call({}, {scope("element", {fg, 1}), scope("element", {bg, 1}), mixval}),
             channelFunc.call({}, {scope("element", {fg, 2}), scope("element", {bg, 2}), mixval})});
    }
    return channelFunc.call({}, {fg, bg, mixval});
}

JSValue mx_burn(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    return scope("applyBlendByChannel", {scope.get("mx_burn_channel"), fg, bg, mixval});
}

JSValue mx_dodge(const Scope& scope, const Args& args) {
    const auto fg = arg(args, 0);
    const auto bg = arg(args, 1);
    auto mixval = arg(args, 2);
    if (mixval.isUndefined())
        mixval = 1;
    return scope("applyBlendByChannel", {scope.get("mx_dodge_channel"), fg, bg, mixval});
}

JSValue mixColor4(const Scope& scope, const Args& args) {
    const auto bg = arg(args, 0);
    const auto fg = arg(args, 1);
    const auto factor = arg(args, 2);
    return scope("vec4",
                 {scope("mix", {scope("element", {bg, 0}), scope("element", {fg, 0}), factor}),
                  scope("mix", {scope("element", {bg, 1}), scope("element", {fg, 1}), factor}),
                  scope("mix", {scope("element", {bg, 2}), scope("element", {fg, 2}), factor}),
                  scope("mix", {scope("element", {bg, 3}), scope("element", {fg, 3}), factor})});
}

JSValue mxRampSegment(const Scope& scope, const Args& args) {
    const auto x = arg(args, 0);
    const auto color1 = arg(args, 1);
    const auto color2 = arg(args, 2);
    const auto interval1 = arg(args, 3);
    const auto interval2 = arg(args, 4);
    const auto interpolation = arg(args, 5);
    const auto linearClamped = scope("clamp", {x, interval1, interval2});
    const auto rangeSize = scope("sub", {interval2, interval1});
    const auto safeRange = scope("max", {rangeSize, scope("float", {0.000001})});
    const auto linearRemap = scope("div", {scope("sub", {linearClamped, interval1}), safeRange});
    const auto smoothVal = scope("mx_smoothstep", {x, interval1, interval2});
    const auto interpolationDistanceToLinear =
        scope("abs", {scope("sub", {interpolation, scope("float", {0})})});
    const auto useLinear =
        scope("sub", {scope("float", {1}),
                      scope("step", {scope("float", {0.5}), interpolationDistanceToLinear})});
    const auto interpFactor = scope("mix", {smoothVal, linearRemap, useLinear});
    const auto mixedColor = scope("mixColor4", {color1, color2, interpFactor});
    const auto stepColor = scope("mixColor4", {color1, color2, scope("step", {interval2, x})});
    const auto interpolationDistanceToStep =
        scope("abs", {scope("sub", {interpolation, scope("float", {2})})});
    const auto useStep =
        scope("sub", {scope("float", {1}),
                      scope("step", {scope("float", {0.5}), interpolationDistanceToStep})});
    return scope("mixColor4", {mixedColor, stepColor, useStep});
}

JSValue mx_ramp_gradient(const Scope& scope, const Args& args) {
    auto x = arg(args, 0);
    if (x.isUndefined())
        x = 0;
    auto interval1 = arg(args, 1);
    if (interval1.isUndefined())
        interval1 = 0;
    auto interval2 = arg(args, 2);
    if (interval2.isUndefined())
        interval2 = 1;
    auto color1 = arg(args, 3);
    if (color1.isUndefined())
        color1 = scope("vec4", {0, 0, 0, 1});
    auto color2 = arg(args, 4);
    if (color2.isUndefined())
        color2 = scope("vec4", {1, 1, 1, 1});
    auto interpolation = arg(args, 5);
    if (interpolation.isUndefined())
        interpolation = 1;
    auto prevColor = arg(args, 6);
    if (prevColor.isUndefined())
        prevColor = scope("vec4", {0, 0, 0, 1});
    auto intervalNum = arg(args, 7);
    if (intervalNum.isUndefined())
        intervalNum = 1;
    auto numIntervals = arg(args, 8);
    if (numIntervals.isUndefined())
        numIntervals = 2;
    const auto xFloat = scope("float", {x});
    const auto interval1Float = scope("float", {interval1});
    const auto interval2Float = scope("float", {interval2});
    const auto interpolationFloat = scope("float", {interpolation});
    const auto intervalNumFloat = scope("float", {intervalNum});
    const auto numIntervalsFloat = scope("float", {numIntervals});
    const auto interpolated = scope("mxRampSegment", {xFloat, color1, color2, interval1Float,
                                                      interval2Float, interpolationFloat});
    const auto withinInterval = scope(
        "mixColor4",
        {prevColor, interpolated,
         scope("step", {scope("add", {interval1Float, scope("float", {0.000001})}), xFloat})});
    return scope("mixColor4",
                 {withinInterval, prevColor, scope("step", {numIntervalsFloat, intervalNumFloat})});
}

JSValue mx_ramp(const Scope& scope, const Args& args) {
    auto texcoord = arg(args, 0);
    if (texcoord.isUndefined())
        texcoord = scope("vec2", {0, 0});
    auto type = arg(args, 1);
    if (type.isUndefined())
        type = 0;
    auto interpolation = arg(args, 2);
    if (interpolation.isUndefined())
        interpolation = 1;
    auto numIntervals = arg(args, 3);
    if (numIntervals.isUndefined())
        numIntervals = 2;
    const auto rampTypeFloat = scope("float", {type});
    const auto interpolationFloat = scope("float", {interpolation});
    const auto numIntervalsFloat = scope("float", {numIntervals});
    const auto clamped = scope("clamp", {texcoord, scope("vec2", {0, 0}), scope("vec2", {1, 1})});
    const auto s = scope("element", {clamped, 0});
    const auto t = scope("element", {clamped, 1});
    const auto centeredS = scope("sub", {s, scope("float", {0.5})});
    const auto centeredT = scope("sub", {t, scope("float", {0.5})});
    const auto radialDist = scope("sqrt", {scope("add", {scope("mul", {centeredS, centeredS}),
                                                         scope("mul", {centeredT, centeredT})})});
    const auto radialVal = scope("clamp", {scope("mul", {radialDist, scope("float", {2})}),
                                           scope("float", {0}), scope("float", {1})});
    const auto circularAngle =
        scope("add", {scope("div", {scope("mx_atan2", {centeredT, centeredS}),
                                    scope("float", {(std::numbers::pi * 2)})}),
                      scope("float", {0.5})});
    const auto boxVal =
        scope("clamp",
              {scope("mul", {scope("max", {scope("abs", {centeredS}), scope("abs", {centeredT})}),
                             scope("float", {2})}),
               scope("float", {0}), scope("float", {1})});
    const auto typeDistanceToRadial =
        scope("abs", {scope("sub", {rampTypeFloat, scope("float", {1})})});
    const auto typeDistanceToCircular =
        scope("abs", {scope("sub", {rampTypeFloat, scope("float", {2})})});
    const auto typeDistanceToBox =
        scope("abs", {scope("sub", {rampTypeFloat, scope("float", {3})})});
    const auto useRadial = scope(
        "sub", {scope("float", {1}), scope("step", {scope("float", {0.5}), typeDistanceToRadial})});
    const auto useCircular =
        scope("sub", {scope("float", {1}),
                      scope("step", {scope("float", {0.5}), typeDistanceToCircular})});
    const auto useBox = scope(
        "sub", {scope("float", {1}), scope("step", {scope("float", {0.5}), typeDistanceToBox})});
    const auto afterRadial = scope("mix", {s, radialVal, useRadial});
    const auto afterCircular = scope("mix", {afterRadial, circularAngle, useCircular});
    const auto rampX = scope("mix", {afterCircular, boxVal, useBox});
    auto intervals = Args{};
    auto colors = Args{};
    for (unsigned i = 0; i < 10; ++i) {
        const auto intervalInput = arg(args, 4 + i * 2);
        const auto colorInput = arg(args, 4 + i * 2 + 1);
        intervals.push_back((intervalInput.isNull() || intervalInput.isUndefined()
                                 ? scope("float", {((i <= 1) ? i : 1)})
                                 : intervalInput));
        colors.push_back(
            (colorInput.isNull() || colorInput.isUndefined()
                 ? scope("vec4", {((i == 0) ? 0 : 1), ((i == 0) ? 0 : 1), ((i == 0) ? 0 : 1), 1})
                 : colorInput));
    }
    auto result = colors[0];
    for (unsigned i = 0; i < 9; ++i) {
        const auto iv1 = intervals[i];
        const auto iv2 = intervals[i + 1];
        const auto c1 = colors[i];
        const auto c2 = colors[i + 1];
        const auto intNum = scope("float", {(i + 1)});
        const auto interpolated =
            scope("mxRampSegment", {rampX, c1, c2, iv1, iv2, interpolationFloat});
        const auto withinInterval = scope(
            "mixColor4", {result, interpolated,
                          scope("step", {scope("add", {iv1, scope("float", {0.000001})}), rampX})});
        result = scope("mixColor4",
                       {withinInterval, result, scope("step", {numIntervalsFloat, intNum})});
    }
    return result;
}

JSValue usesVec2Noise(const Scope& scope, const Args& args) {
    const auto nodeX = arg(args, 0);
    return ((nodeX).toBoolean() && nodeX.get("type").strictEquals("vector2"));
}

JSValue usesVec3Noise(const Scope& scope, const Args& args) {
    const auto nodeX = arg(args, 0);
    return ((nodeX).toBoolean() && (nodeX.get("type").strictEquals("vector3") ||
                                    nodeX.get("type").strictEquals("color3")));
}

JSValue usesVec4Noise(const Scope& scope, const Args& args) {
    const auto nodeX = arg(args, 0);
    return ((nodeX).toBoolean() && (nodeX.get("type").strictEquals("vector4") ||
                                    nodeX.get("type").strictEquals("color4")));
}

JSValue fractalOffset2d(const Scope& scope, const Args& args) {

    return scope("vec2", {19, 193});
}

JSValue mx_noise_materialx(const Scope& scope, const Args& args) {
    const auto texcoord = arg(args, 0);
    const auto amplitude = arg(args, 1);
    const auto pivot = arg(args, 2);
    const auto nodeX = arg(args, 3);
    if ((scope("usesVec4Noise", {nodeX})).toBoolean())
        return scope("mx_noise_vec4", {texcoord, scope("vec4", {amplitude}), pivot});
    if ((scope("usesVec3Noise", {nodeX})).toBoolean())
        return scope("mx_noise_vec3", {texcoord, scope("vec3", {amplitude}), pivot});
    if ((scope("usesVec2Noise", {nodeX})).toBoolean()) {
        const auto noise = scope("mx_noise_vec3", {texcoord});
        return scope("add", {scope("mul", {scope("vec2", {scope("element", {noise, 0}),
                                                          scope("element", {noise, 1})}),
                                           scope("vec2", {amplitude})}),
                             pivot});
    }
    return scope("mx_noise_float", {texcoord, amplitude, pivot});
}

JSValue mx_fractal_noise_materialx_2d(const Scope& scope, const Args& args) {
    const auto texcoord = arg(args, 0);
    const auto octaves = arg(args, 1);
    const auto lacunarity = arg(args, 2);
    const auto diminish = arg(args, 3);
    const auto amplitude = arg(args, 4);
    const auto nodeX = arg(args, 5);
    if ((scope("usesVec4Noise", {nodeX})).toBoolean()) {
        const auto noise =
            scope("vec4", {scope("mx_fractal_noise_vec3_materialx_2d",
                                 {texcoord, octaves, lacunarity, diminish, scope("vec3", {1})}),
                           scope("mx_fractal_noise_float_materialx_2d",
                                 {scope("add", {texcoord, scope("fractalOffset2d", {})}), octaves,
                                  lacunarity, diminish, scope("float", {1})})});
        return scope("mul", {noise, scope("vec4", {amplitude})});
    }
    if ((scope("usesVec3Noise", {nodeX})).toBoolean())
        return scope("mx_fractal_noise_vec3_materialx_2d",
                     {texcoord, octaves, lacunarity, diminish, amplitude});
    if ((scope("usesVec2Noise", {nodeX})).toBoolean()) {
        const auto noise =
            scope("vec2", {scope("mx_fractal_noise_float_materialx_2d",
                                 {texcoord, octaves, lacunarity, diminish, scope("float", {1})}),
                           scope("mx_fractal_noise_float_materialx_2d",
                                 {scope("add", {texcoord, scope("fractalOffset2d", {})}), octaves,
                                  lacunarity, diminish, scope("float", {1})})});
        return scope("mul", {noise, scope("vec2", {amplitude})});
    }
    return scope("mx_fractal_noise_float_materialx_2d",
                 {texcoord, octaves, lacunarity, diminish, amplitude});
}

JSValue mx_fractal_noise_materialx_3d(const Scope& scope, const Args& args) {
    const auto position = arg(args, 0);
    const auto octaves = arg(args, 1);
    const auto lacunarity = arg(args, 2);
    const auto diminish = arg(args, 3);
    const auto amplitude = arg(args, 4);
    const auto nodeX = arg(args, 5);
    if ((scope("usesVec4Noise", {nodeX})).toBoolean())
        return scope("mx_fractal_noise_vec4",
                     {position, octaves, lacunarity, diminish, scope("vec4", {amplitude})});
    if ((scope("usesVec3Noise", {nodeX})).toBoolean())
        return scope("mx_fractal_noise_vec3",
                     {position, octaves, lacunarity, diminish, scope("vec3", {amplitude})});
    if ((scope("usesVec2Noise", {nodeX})).toBoolean())
        return scope("mx_fractal_noise_vec2",
                     {position, octaves, lacunarity, diminish, scope("vec2", {amplitude})});
    return scope("mx_fractal_noise_float", {position, octaves, lacunarity, diminish, amplitude});
}

JSValue mx_randomfloat(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    const auto minNode = arg(args, 1);
    const auto maxNode = arg(args, 2);
    const auto seed = arg(args, 3);
    auto scale = arg(args, 4);
    if (scale.isUndefined())
        scale = 4096;
    const auto noise = scope(
        "mx_cell_noise_float",
        {scope("vec2", {scope("mul", {scope("float", {inNode}), scale}), scope("float", {seed})})});
    return scope("clamp",
                 {scope("add", {minNode, scope("mul", {noise, scope("sub", {maxNode, minNode})})}),
                  minNode, maxNode});
}

JSValue mx_randomfloat_materialx(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    const auto minNode = arg(args, 1);
    const auto maxNode = arg(args, 2);
    const auto seed = arg(args, 3);
    const auto nodeX = arg(args, 4);
    const auto input = invoke(nodeX, "getChildByName")({"in"});
    return scope("mx_randomfloat",
                 {inNode, minNode, maxNode, seed,
                  (((input).toBoolean() && input.get("type").strictEquals("integer")) ? 1 : 4096)});
}

JSValue mx_randomcolor(const Scope& scope, const Args& args) {
    const auto inNode = arg(args, 0);
    const auto hueLow = arg(args, 1);
    const auto hueHigh = arg(args, 2);
    const auto saturationLow = arg(args, 3);
    const auto saturationHigh = arg(args, 4);
    const auto brightnessLow = arg(args, 5);
    const auto brightnessHigh = arg(args, 6);
    const auto seed = arg(args, 7);
    const auto randomInRange = [&](const JSValue& offset, const JSValue& low,
                                   const JSValue& high) -> JSValue {
        return scope(
            "add",
            {low,
             scope("mul", {scope("mx_randomfloat",
                                 {inNode, scope("float", {0}), scope("float", {1}),
                                  scope("ceil", {scope("add", {scope("float", {seed}), offset})})}),
                           scope("sub", {high, low})})});
    };
    return scope("mx_hsvtorgb",
                 {scope("vec3", {randomInRange(413.3, hueLow, hueHigh),
                                 randomInRange(1522.4, saturationLow, saturationHigh),
                                 randomInRange(1813.8, brightnessLow, brightnessHigh)})});
}

JSValue mx_cell_noise_materialx(const Scope& scope, const Args& args) {
    const auto position = arg(args, 0);
    const auto nodeX = arg(args, 1);
    return ((scope("usesVec3Noise", {nodeX})).toBoolean()
                ? scope("mx_cell_noise_vec3", {position})
                : scope("mx_cell_noise_float", {position}));
}

JSValue mx_worley_noise_vec2_style(const Scope& scope, const Args& args) {
    const auto position = arg(args, 0);
    const auto jitter = arg(args, 1);
    const auto style = arg(args, 2);
    const auto result = scope("mx_worley_noise_vec3_style", {position, jitter, style, 0});
    return scope("vec2", {scope("element", {result, 0}), scope("element", {result, 1})});
}

JSValue mx_worley_noise_materialx_2d(const Scope& scope, const Args& args) {
    const auto texcoord = arg(args, 0);
    const auto jitter = arg(args, 1);
    const auto style = arg(args, 2);
    const auto nodeX = arg(args, 3);
    return ((scope("usesVec3Noise", {nodeX})).toBoolean()
                ? scope("mx_worley_noise_vec3_style", {texcoord, jitter, style, 0})
                : ((scope("usesVec2Noise", {nodeX})).toBoolean()
                       ? scope("mx_worley_noise_vec2_style", {texcoord, jitter, style})
                       : scope("mx_worley_noise_float_2d", {texcoord, jitter, style})));
}

JSValue mx_worley_noise_materialx_3d(const Scope& scope, const Args& args) {
    const auto position = arg(args, 0);
    const auto jitter = arg(args, 1);
    const auto style = arg(args, 2);
    const auto nodeX = arg(args, 3);
    return ((scope("usesVec3Noise", {nodeX})).toBoolean()
                ? scope("mx_worley_noise_vec3_style", {position, jitter, style, 0})
                : ((scope("usesVec2Noise", {nodeX})).toBoolean()
                       ? scope("mx_worley_noise_vec2_style", {position, jitter, style})
                       : scope("mx_worley_noise_float_3d", {position, jitter, style})));
}

// Both 2D fractal shaders accumulate one octave per iteration. Their layout,
// accumulator and inner noise function differ by channel count.
JSValue fractalShader(const JSValue& bindings, bool vectorResult) {
    const char* type = vectorResult ? "vec3" : "float";
    auto layout = JSValue::object();
    own(layout, "texcoord", "vec2");
    own(layout, "octaves", "int");
    own(layout, "lacunarity", "float");
    own(layout, "diminish", "float");
    own(layout, "amplitude", type);
    own(layout, "return", type);
    auto body = JSValue::function(
        +[](const JSValue&, const Args& args, const Args& caps) -> JSValue {
            const Scope scope{caps[0]};
            const char* type = caps[1].toBoolean() ? "vec3" : "float";
            auto iterator = getJSIterator(arg(args, 0));
            Args inputs;
            for (unsigned i = 0; i < 5; ++i)
                inputs.push_back(nextParameter(iterator));
            if (!iterator.done)
                closeJSIterator(iterator);
            const auto variable = [&](const char* nodeType, const JSValue& value) {
                return invoke(scope(nodeType, {value}), "toVar")();
            };
            const auto texcoord = variable("vec2", inputs[0]);
            const auto octaves = variable("int", inputs[1]);
            const auto lacunarity = variable("float", inputs[2]);
            const auto diminish = variable("float", inputs[3]);
            const auto amplitude = variable(type, inputs[4]);
            const auto result = variable(type, 0);
            const auto octaveAmplitude = variable("float", 1);
            auto loop = JSValue::function(
                +[](const JSValue&, const Args&, const Args& c) -> JSValue {
                    const Scope scope{c[0]};
                    const bool vectorResult = c[1].toBoolean();
                    const auto& result = c[2];
                    const auto& octaveAmplitude = c[3];
                    const auto& texcoord = c[4];
                    const auto add = invoke(result, "addAssign");
                    const auto noise = scope(vectorResult ? "mx_noise_vec3" : "mx_noise_float",
                                             {texcoord, scope(vectorResult ? "vec3" : "float", {1}),
                                              scope("float", {0})});
                    add({scope("mul", {octaveAmplitude, noise})});
                    invoke(octaveAmplitude, "mulAssign")({c[5]});
                    invoke(texcoord, "mulAssign")({c[6]});
                    return {};
                },
                {caps[0], caps[1], result, octaveAmplitude, texcoord, diminish, lacunarity});
            loop.setFunctionSourceText(caps[1].toBoolean()
                                           ? mx_fractal_noise_vec3_materialx_2dLoopSource
                                           : mx_fractal_noise_float_materialx_2dLoopSource);
            scope("Loop", {octaves, loop});
            return scope("mul", {result, amplitude});
        },
        {bindings, vectorResult}, "", 1);
    body.setFunctionSourceText(vectorResult ? mx_fractal_noise_vec3_materialx_2dSource
                                            : mx_fractal_noise_float_materialx_2dSource);
    return bindings.get("Fn").call({}, {body, layout});
}
} // namespace

JSValue library() {
    static thread_local JSWeakValue cached;
    if (auto previous = cached.lock(); previous && previous->isObject())
        return *previous;
    static thread_local bool initializing = false;
    JSModuleInitializationScope initialization(initializing, "MaterialXNodeLibrary");
    auto bindings = JSValue::object(nullptr);

    own(bindings, "abs", nativeTSLBaseBinding("abs"));
    own(bindings, "add", nativeTSLBaseBinding("add"));
    own(bindings, "clamp", nativeTSLBaseBinding("clamp"));
    own(bindings, "floor", nativeTSLBaseBinding("floor"));
    own(bindings, "ceil", nativeTSLBaseBinding("ceil"));
    own(bindings, "round", nativeTSLBaseBinding("round"));
    own(bindings, "sign", nativeTSLBaseBinding("sign"));
    own(bindings, "sin", nativeTSLBaseBinding("sin"));
    own(bindings, "cos", nativeTSLBaseBinding("cos"));
    own(bindings, "tan", nativeTSLBaseBinding("tan"));
    own(bindings, "asin", nativeTSLBaseBinding("asin"));
    own(bindings, "acos", nativeTSLBaseBinding("acos"));
    own(bindings, "sqrt", nativeTSLBaseBinding("sqrt"));
    own(bindings, "log", nativeTSLBaseBinding("log"));
    own(bindings, "exp", nativeTSLBaseBinding("exp"));
    own(bindings, "min", nativeTSLBaseBinding("min"));
    own(bindings, "max", nativeTSLBaseBinding("max"));
    own(bindings, "normalize", nativeTSLBaseBinding("normalize"));
    own(bindings, "length", nativeTSLBaseBinding("length"));
    own(bindings, "dot", nativeTSLBaseBinding("dot"));
    own(bindings, "cross", nativeTSLBaseBinding("cross"));
    own(bindings, "mul", nativeTSLBaseBinding("mul"));
    own(bindings, "div", nativeTSLBaseBinding("div"));
    own(bindings, "pow", nativeTSLBaseBinding("pow"));
    own(bindings, "distance", nativeTSLBaseBinding("distance"));
    own(bindings, "remap", nativeTSLBaseBinding("remap"));
    own(bindings, "luminance", nativeColorAdjustmentBinding("luminance"));
    own(bindings, "mx_rgbtohsv", nativeMaterialXNodesBinding("mx_rgbtohsv"));
    own(bindings, "mx_hsvtorgb", nativeMaterialXNodesBinding("mx_hsvtorgb"));
    own(bindings, "mix", nativeTSLBaseBinding("mix"));
    own(bindings, "mx_saturation", nativeColorAdjustmentBinding("saturation"));
    own(bindings, "transpose", nativeTSLBaseBinding("transpose"));
    own(bindings, "determinant", nativeTSLBaseBinding("determinant"));
    own(bindings, "inverse", nativeTSLBaseBinding("inverse"));
    own(bindings, "mat3", nativeTSLBaseBinding("mat3"));
    own(bindings, "mx_ramp4", nativeMaterialXNodesBinding("mx_ramp4"));
    own(bindings, "mx_ramplr", nativeMaterialXNodesBinding("mx_ramplr"));
    own(bindings, "mx_ramptb", nativeMaterialXNodesBinding("mx_ramptb"));
    own(bindings, "mx_splitlr", nativeMaterialXNodesBinding("mx_splitlr"));
    own(bindings, "mx_splittb", nativeMaterialXNodesBinding("mx_splittb"));
    own(bindings, "mx_fractal_noise_float", nativeMaterialXNodesBinding("mx_fractal_noise_float"));
    own(bindings, "mx_fractal_noise_vec2", nativeMaterialXNodesBinding("mx_fractal_noise_vec2"));
    own(bindings, "mx_fractal_noise_vec3", nativeMaterialXNodesBinding("mx_fractal_noise_vec3"));
    own(bindings, "mx_fractal_noise_vec4", nativeMaterialXNodesBinding("mx_fractal_noise_vec4"));
    own(bindings, "mx_noise_float", nativeMaterialXNodesBinding("mx_noise_float"));
    own(bindings, "mx_noise_vec3", nativeMaterialXNodesBinding("mx_noise_vec3"));
    own(bindings, "mx_noise_vec4", nativeMaterialXNodesBinding("mx_noise_vec4"));
    own(bindings, "mx_cell_noise_float", nativeMaterialXNodesBinding("mx_cell_noise_float"));
    own(bindings, "mx_cell_noise_vec3", nativeMaterialXNodesBinding("mx_cell_noise_vec3"));
    own(bindings, "mx_smoothstep", nativeMaterialXNodesBinding("mx_smoothstep"));
    own(bindings, "mx_worley_noise_float_2d",
        nativeMaterialXNodesBinding("mx_worley_noise_float_2d"));
    own(bindings, "mx_worley_noise_float_3d",
        nativeMaterialXNodesBinding("mx_worley_noise_float_3d"));
    own(bindings, "mx_worley_noise_vec3_style",
        nativeMaterialXNodesBinding("mx_worley_noise_vec3_style"));
    own(bindings, "mx_unifiednoise2d", nativeMaterialXNodesBinding("mx_unifiednoise2d"));
    own(bindings, "mx_unifiednoise3d", nativeMaterialXNodesBinding("mx_unifiednoise3d"));
    own(bindings, "mx_modulo", nativeMaterialXNodesBinding("mx_modulo"));
    own(bindings, "mx_invert", nativeMaterialXNodesBinding("mx_invert"));
    own(bindings, "mx_place2d", nativeMaterialXNodesBinding("mx_place2d"));
    own(bindings, "mx_rotate2d", nativeMaterialXNodesBinding("mx_rotate2d"));
    own(bindings, "mx_rotate3d", nativeMaterialXNodesBinding("mx_rotate3d"));
    own(bindings, "mx_safepower", nativeMaterialXNodesBinding("mx_safepower"));
    own(bindings, "mx_contrast", nativeMaterialXNodesBinding("mx_contrast"));
    own(bindings, "element", nativeTSLBaseBinding("element"));
    own(bindings, "reflect", nativeTSLBaseBinding("reflect"));
    own(bindings, "refract", nativeTSLBaseBinding("refract"));
    own(bindings, "mx_timer", nativeMaterialXNodesBinding("mx_timer"));
    own(bindings, "mx_frame", nativeMaterialXNodesBinding("mx_frame"));
    own(bindings, "mx_ifgreater", nativeMaterialXNodesBinding("mx_ifgreater"));
    own(bindings, "mx_ifgreatereq", nativeMaterialXNodesBinding("mx_ifgreatereq"));
    own(bindings, "mx_ifequal", nativeMaterialXNodesBinding("mx_ifequal"));
    own(bindings, "mx_atan2", nativeMaterialXNodesBinding("mx_atan2"));
    own(bindings, "positionWorld", nativePositionBinding("positionWorld"));
    own(bindings, "cameraPosition", nativeCameraBinding("cameraPosition"));
    own(bindings, "mx_heighttonormal", nativeMaterialXNodesBinding("mx_heighttonormal"));
    own(bindings, "float", nativeTSLBaseBinding("float"));
    own(bindings, "int", nativeTSLBaseBinding("int"));
    own(bindings, "modelNormalMatrix", nativeModelNodeBinding("modelNormalMatrix"));
    own(bindings, "modelWorldMatrix", nativeModelNodeBinding("modelWorldMatrix"));
    own(bindings, "modelWorldMatrixInverse", nativeModelNodeBinding("modelWorldMatrixInverse"));
    own(bindings, "vec2", nativeTSLBaseBinding("vec2"));
    own(bindings, "vec3", nativeTSLBaseBinding("vec3"));
    own(bindings, "vec4", nativeTSLBaseBinding("vec4"));
    own(bindings, "fract", nativeTSLBaseBinding("fract"));
    own(bindings, "sub", nativeTSLBaseBinding("sub"));
    own(bindings, "step", nativeTSLBaseBinding("step"));
    own(bindings, "tslAnd", nativeTSLBaseBinding("and"));
    own(bindings, "tslOr", nativeTSLBaseBinding("or"));
    own(bindings, "tslXor", nativeTSLBaseBinding("xor"));
    own(bindings, "tslNot", nativeTSLBaseBinding("not"));
    own(bindings, "Fn", nativeTSLBaseBinding("Fn"));
    own(bindings, "Loop", nativeLoopNodeBinding("Loop"));
    define<mx_range>(bindings, "mx_range", 5, mx_rangeSource);
    define<mx_open_pbr_anisotropy>(bindings, "mx_open_pbr_anisotropy", 0,
                                   mx_open_pbr_anisotropySource);
    define<mx_boolean>(bindings, "mx_boolean", 1, mx_booleanSource);
    define<mx_and>(bindings, "mx_and", 2, mx_andSource);
    define<mx_or>(bindings, "mx_or", 2, mx_orSource);
    define<mx_xor>(bindings, "mx_xor", 2, mx_xorSource);
    define<mx_not>(bindings, "mx_not", 1, mx_notSource);
    define<mx_checkerboard>(bindings, "mx_checkerboard", 5, mx_checkerboardSource);
    define<mx_circle>(bindings, "mx_circle", 3, mx_circleSource);
    define<mx_normalmap>(bindings, "mx_normalmap", 0, mx_normalmapSource);
    define<mx_bump>(bindings, "mx_bump", 1, mx_bumpSource);
    define<mx_dot>(bindings, "mx_dot", 1, mx_dotSource);
    define<mx_viewdirection>(bindings, "mx_viewdirection", 0, mx_viewdirectionSource);
    define<mx_blackbody>(bindings, "mx_blackbody", 0, mx_blackbodySource);
    define<mx_unpremult>(bindings, "mx_unpremult", 1, mx_unpremultSource);
    define<mx_colorcorrect>(bindings, "mx_colorcorrect", 1, mx_colorcorrectSource);
    define<mx_minus>(bindings, "mx_minus", 2, mx_minusSource);
    define<mx_difference>(bindings, "mx_difference", 2, mx_differenceSource);
    define<mx_screen>(bindings, "mx_screen", 2, mx_screenSource);
    define<mx_overlay>(bindings, "mx_overlay", 2, mx_overlaySource);
    define<mx_transformnormal>(bindings, "mx_transformnormal", 0, mx_transformnormalSource);
    define<mx_transformvector>(bindings, "mx_transformvector", 0, mx_transformvectorSource);
    define<mx_transformpoint>(bindings, "mx_transformpoint", 0, mx_transformpointSource);
    define<mx_burn_channel>(bindings, "mx_burn_channel", 2, mx_burn_channelSource);
    define<mx_dodge_channel>(bindings, "mx_dodge_channel", 2, mx_dodge_channelSource);
    define<isVec3Like>(bindings, "isVec3Like", 1, isVec3LikeSource);
    define<isVec4Like>(bindings, "isVec4Like", 1, isVec4LikeSource);
    define<applyBlendByChannel>(bindings, "applyBlendByChannel", 3, applyBlendByChannelSource);
    define<mx_burn>(bindings, "mx_burn", 2, mx_burnSource);
    define<mx_dodge>(bindings, "mx_dodge", 2, mx_dodgeSource);
    define<mixColor4>(bindings, "mixColor4", 3, mixColor4Source);
    define<mxRampSegment>(bindings, "mxRampSegment", 6, mxRampSegmentSource);
    define<mx_ramp_gradient>(bindings, "mx_ramp_gradient", 0, mx_ramp_gradientSource);
    define<mx_ramp>(bindings, "mx_ramp", 0, mx_rampSource);
    define<usesVec2Noise>(bindings, "usesVec2Noise", 1, usesVec2NoiseSource);
    define<usesVec3Noise>(bindings, "usesVec3Noise", 1, usesVec3NoiseSource);
    define<usesVec4Noise>(bindings, "usesVec4Noise", 1, usesVec4NoiseSource);
    define<fractalOffset2d>(bindings, "fractalOffset2d", 0, fractalOffset2dSource);
    define<mx_noise_materialx>(bindings, "mx_noise_materialx", 4, mx_noise_materialxSource);
    define<mx_fractal_noise_materialx_2d>(bindings, "mx_fractal_noise_materialx_2d", 6,
                                          mx_fractal_noise_materialx_2dSource);
    define<mx_fractal_noise_materialx_3d>(bindings, "mx_fractal_noise_materialx_3d", 6,
                                          mx_fractal_noise_materialx_3dSource);
    define<mx_randomfloat>(bindings, "mx_randomfloat", 4, mx_randomfloatSource);
    define<mx_randomfloat_materialx>(bindings, "mx_randomfloat_materialx", 5,
                                     mx_randomfloat_materialxSource);
    define<mx_randomcolor>(bindings, "mx_randomcolor", 8, mx_randomcolorSource);
    define<mx_cell_noise_materialx>(bindings, "mx_cell_noise_materialx", 2,
                                    mx_cell_noise_materialxSource);
    define<mx_worley_noise_vec2_style>(bindings, "mx_worley_noise_vec2_style", 3,
                                       mx_worley_noise_vec2_styleSource);
    define<mx_worley_noise_materialx_2d>(bindings, "mx_worley_noise_materialx_2d", 4,
                                         mx_worley_noise_materialx_2dSource);
    define<mx_worley_noise_materialx_3d>(bindings, "mx_worley_noise_materialx_3d", 4,
                                         mx_worley_noise_materialx_3dSource);
    own(bindings, "mx_fractal_noise_float_materialx_2d", fractalShader(bindings, false));
    own(bindings, "mx_fractal_noise_vec3_materialx_2d", fractalShader(bindings, true));

    auto registry = JSValue::object();
    const auto registerNode = [&](const char* name, const char* binding,
                                  std::initializer_list<const char*> parameterNames,
                                  bool usesNode) {
        auto entry = JSValue::object(), params = JSValue::array();
        unsigned index = 0;
        for (const auto* param : parameterNames)
            own(params, std::to_string(index++).c_str(), param);
        own(entry, "name", name);
        own(entry, "nodeFunc", bindings.get(binding));
        own(entry, "params", params);
        own(entry, "usesNode", usesNode);
        own(registry, name, entry);
    };

    registerNode("add", "add", {"in1", "in2"}, false);
    registerNode("subtract", "sub", {"in1", "in2"}, false);
    registerNode("multiply", "mul", {"in1", "in2"}, false);
    registerNode("divide", "div", {"in1", "in2"}, false);
    registerNode("modulo", "mx_modulo", {"in1", "in2"}, false);
    registerNode("absval", "abs", {"in"}, false);
    registerNode("sign", "sign", {"in"}, false);
    registerNode("floor", "floor", {"in"}, false);
    registerNode("ceil", "ceil", {"in"}, false);
    registerNode("round", "round", {"in"}, false);
    registerNode("power", "pow", {"in1", "in2"}, false);
    registerNode("sin", "sin", {"in"}, false);
    registerNode("cos", "cos", {"in"}, false);
    registerNode("tan", "tan", {"in"}, false);
    registerNode("asin", "asin", {"in"}, false);
    registerNode("acos", "acos", {"in"}, false);
    registerNode("atan2", "mx_atan2", {"iny", "inx"}, false);
    registerNode("sqrt", "sqrt", {"in"}, false);
    registerNode("ln", "log", {"in"}, false);
    registerNode("exp", "exp", {"in"}, false);
    registerNode("fract", "fract", {"in"}, false);
    registerNode("clamp", "clamp", {"in", "low", "high"}, false);
    registerNode("min", "min", {"in1", "in2"}, false);
    registerNode("max", "max", {"in1", "in2"}, false);
    registerNode("normalize", "normalize", {"in"}, false);
    registerNode("magnitude", "length", {"in"}, false);
    registerNode("dot", "mx_dot", {"in"}, false);
    registerNode("dotproduct", "dot", {"in1", "in2"}, false);
    registerNode("viewdirection", "mx_viewdirection", {"space"}, false);
    registerNode("crossproduct", "cross", {"in1", "in2"}, false);
    registerNode("distance", "distance", {"in1", "in2"}, false);
    registerNode("invert", "mx_invert", {"in", "amount"}, false);
    registerNode("transformmatrix", "mul", {"in", "mat"}, false);
    registerNode("transformnormal", "mx_transformnormal", {"in", "fromspace", "tospace"}, false);
    registerNode("transformpoint", "mx_transformpoint", {"in", "fromspace", "tospace"}, false);
    registerNode("transformvector", "mx_transformvector", {"in", "fromspace", "tospace"}, false);
    registerNode("normalmap", "mx_normalmap", {"in", "scale", "normal", "tangent", "bitangent"},
                 false);
    registerNode("transpose", "transpose", {"in"}, false);
    registerNode("determinant", "determinant", {"in"}, false);
    registerNode("invertmatrix", "inverse", {"in"}, false);
    registerNode("creatematrix", "mat3", {"in1", "in2", "in3"}, false);
    registerNode("remap", "remap", {"in", "inlow", "inhigh", "outlow", "outhigh"}, false);
    registerNode("range", "mx_range", {"in", "inlow", "inhigh", "outlow", "outhigh", "gamma"},
                 false);
    registerNode("open_pbr_anisotropy", "mx_open_pbr_anisotropy", {"roughness", "anisotropy"},
                 false);
    registerNode("smoothstep", "mx_smoothstep", {"in", "low", "high"}, false);
    registerNode("luminance", "luminance", {"in", "lumacoeffs"}, false);
    registerNode("rgbtohsv", "mx_rgbtohsv", {"in"}, false);
    registerNode("hsvtorgb", "mx_hsvtorgb", {"in"}, false);
    registerNode("mix", "mix", {"bg", "fg", "mix"}, false);
    registerNode("minus", "mx_minus", {"fg", "bg", "mix"}, false);
    registerNode("difference", "mx_difference", {"fg", "bg", "mix"}, false);
    registerNode("screen", "mx_screen", {"fg", "bg", "mix"}, false);
    registerNode("overlay", "mx_overlay", {"fg", "bg", "mix"}, false);
    registerNode("burn", "mx_burn", {"fg", "bg", "mix"}, false);
    registerNode("dodge", "mx_dodge", {"fg", "bg", "mix"}, false);
    registerNode("colorcorrect", "mx_colorcorrect",
                 {"in", "hue", "saturation", "gamma", "lift", "gain", "contrast", "contrastpivot",
                  "exposure"},
                 false);
    registerNode("unpremult", "mx_unpremult", {"in"}, false);
    registerNode("combine2", "vec2", {"in1", "in2"}, false);
    registerNode("combine3", "vec3", {"in1", "in2", "in3"}, false);
    registerNode("combine4", "vec4", {"in1", "in2", "in3", "in4"}, false);
    registerNode("ramplr", "mx_ramplr", {"valuel", "valuer", "texcoord"}, false);
    registerNode("ramptb", "mx_ramptb", {"valueb", "valuet", "texcoord"}, false);
    registerNode("ramp4", "mx_ramp4", {"valuetl", "valuetr", "valuebl", "valuebr", "texcoord"},
                 false);
    registerNode("ramp_gradient", "mx_ramp_gradient",
                 {"x", "interval1", "interval2", "color1", "color2", "interpolation", "prev_color",
                  "interval_num", "num_intervals"},
                 false);
    registerNode("ramp", "mx_ramp",
                 {"texcoord",  "type",   "interpolation", "num_intervals", "interval1",  "color1",
                  "interval2", "color2", "interval3",     "color3",        "interval4",  "color4",
                  "interval5", "color5", "interval6",     "color6",        "interval7",  "color7",
                  "interval8", "color8", "interval9",     "color9",        "interval10", "color10"},
                 false);
    registerNode("splitlr", "mx_splitlr", {"valuel", "valuer", "center", "texcoord"}, false);
    registerNode("splittb", "mx_splittb", {"valueb", "valuet", "center", "texcoord"}, false);
    registerNode("noise2d", "mx_noise_materialx", {"texcoord", "amplitude", "pivot"}, true);
    registerNode("noise3d", "mx_noise_materialx", {"position", "amplitude", "pivot"}, true);
    registerNode("fractal2d", "mx_fractal_noise_materialx_2d",
                 {"texcoord", "octaves", "lacunarity", "diminish", "amplitude"}, true);
    registerNode("fractal3d", "mx_fractal_noise_materialx_3d",
                 {"position", "octaves", "lacunarity", "diminish", "amplitude"}, true);
    registerNode("cellnoise2d", "mx_cell_noise_materialx", {"texcoord"}, true);
    registerNode("cellnoise3d", "mx_cell_noise_materialx", {"position"}, true);
    registerNode("randomfloat", "mx_randomfloat_materialx", {"in", "min", "max", "seed"}, true);
    registerNode("randomcolor", "mx_randomcolor",
                 {"in", "huelow", "huehigh", "saturationlow", "saturationhigh", "brightnesslow",
                  "brightnesshigh", "seed"},
                 false);
    registerNode("worleynoise2d", "mx_worley_noise_materialx_2d", {"texcoord", "jitter", "style"},
                 true);
    registerNode("worleynoise3d", "mx_worley_noise_materialx_3d", {"position", "jitter", "style"},
                 true);
    registerNode("unifiednoise2d", "mx_unifiednoise2d",
                 {"type", "texcoord", "freq", "offset", "jitter", "outmin", "outmax", "clampoutput",
                  "octaves", "lacunarity", "diminish", "style"},
                 false);
    registerNode("unifiednoise3d", "mx_unifiednoise3d",
                 {"type", "position", "freq", "offset", "jitter", "outmin", "outmax", "clampoutput",
                  "octaves", "lacunarity", "diminish", "style"},
                 false);
    registerNode("place2d", "mx_place2d",
                 {"texcoord", "pivot", "scale", "rotate", "offset", "operationorder"}, false);
    registerNode("safepower", "mx_safepower", {"in1", "in2"}, false);
    registerNode("contrast", "mx_contrast", {"in", "amount", "pivot"}, false);
    registerNode("saturate", "mx_saturation", {"in", "amount"}, false);
    registerNode("extract", "element", {"in", "index"}, false);
    registerNode("separate2", "element", {"in"}, false);
    registerNode("separate3", "element", {"in"}, false);
    registerNode("separate4", "element", {"in"}, false);
    registerNode("reflect", "reflect", {"in", "normal"}, false);
    registerNode("refract", "refract", {"in", "normal", "ior"}, false);
    registerNode("time", "mx_timer", {}, false);
    registerNode("frame", "mx_frame", {}, false);
    registerNode("ifgreater", "mx_ifgreater", {"value1", "value2", "in1", "in2"}, false);
    registerNode("ifgreatereq", "mx_ifgreatereq", {"value1", "value2", "in1", "in2"}, false);
    registerNode("ifequal", "mx_ifequal", {"value1", "value2", "in1", "in2"}, false);
    registerNode("rotate2d", "mx_rotate2d", {"in", "amount"}, false);
    registerNode("rotate3d", "mx_rotate3d", {"in", "amount", "axis"}, false);
    registerNode("heighttonormal", "mx_heighttonormal", {"in", "scale", "texcoord"}, false);
    registerNode("and", "mx_and", {"in1", "in2"}, false);
    registerNode("or", "mx_or", {"in1", "in2"}, false);
    registerNode("xor", "mx_xor", {"in1", "in2"}, false);
    registerNode("not", "mx_not", {"in"}, false);
    registerNode("checkerboard", "mx_checkerboard",
                 {"color1", "color2", "uvtiling", "uvoffset", "texcoord"}, false);
    registerNode("circle", "mx_circle", {"texcoord", "center", "radius"}, false);
    registerNode("bump", "mx_bump", {"height", "scale", "normal", "tangent", "bitangent"}, false);
    registerNode("blackbody", "mx_blackbody", {"temperature"}, false);
    registry.retainForHeapLifetime();
    cached = JSWeakValue(registry);
    return registry;
}
} // namespace MaterialXNodeLibrary
