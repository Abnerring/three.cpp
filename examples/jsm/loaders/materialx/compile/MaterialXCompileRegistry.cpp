// Native port of examples/jsm/loaders/materialx/compile/MaterialXCompileRegistry.js.
#include "loaders/materialx/compile/MaterialXCompileRegistry.h"
#include "core/JSMap.h"
#include "core/JSParseInt.h"
#include "loaders/materialx/MaterialXLog.h"
#include "loaders/materialx/MaterialXUtils.h"
#include "nodes/accessors/Bitangent.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Tangent.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/accessors/VertexColorNode.h"
#include "nodes/display/NormalMapNode.h"
#include "nodes/materialx/MaterialXNodes.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace MaterialXCompileRegistry {
namespace {
using namespace TSLFunctionRuntime;
struct Scope {
    JSValue bindings;
    JSValue get(const char* name) const { return bindings.get(name); }
    JSValue operator()(const char* name, const Args& args) const {
        return get(name).call({}, args);
    }
};

template <class F> JSValue orElse(const JSValue& value, F fallback) {
    return value.toBoolean() ? value : fallback();
}
bool isScalarType(const JSValue& type) {
    return type.strictEquals("boolean") || type.strictEquals("integer") ||
           type.strictEquals("float");
}
bool isVectorType(const JSValue& type) {
    return type.strictEquals("vector2") || type.strictEquals("vector3") ||
           type.strictEquals("vector4") || type.strictEquals("color3") ||
           type.strictEquals("color4");
}
Args spread(const JSValue& value) {
    auto iterator = getJSIterator(value);
    Args result;
    while (const auto item = stepJSIterator(iterator))
        result.push_back(*item);
    return result;
}
JSValue record(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto object = JSValue::object();
    for (const auto& [key, value] : fields)
        own(object, key, value);
    return object;
}

JSValue toBooleanMaskNode(const Scope&, const Args&);
JSValue getZeroNodeForType(const Scope&, const Args&);
JSValue toTextureDefaultNode(const Scope&, const Args&);
JSValue getTextureInputs(const Scope&, const Args&);
JSValue applyTextureAddressModeDefault(const Scope&, const Args&);
JSValue sampleTexture(const Scope&, const Args&);
JSValue applyTextureColorSpace(const Scope&, const Args&);
JSValue compileConvertNode(const Scope&, const Args&);
JSValue compileConstantNode(const Scope&, const Args&);
JSValue compileArtisticIorNode(const Scope&, const Args&);
JSValue compileBooleanConditionalNode(const Scope&, const Args&);
JSValue compileClampNode(const Scope&, const Args&);
JSValue compileNormalizeNode(const Scope&, const Args&);
JSValue compileRemapNode(const Scope&, const Args&);
JSValue compileRangeNode(const Scope&, const Args&);
JSValue getSwitchBranchNode(const Scope&, const Args&);
JSValue compileSwitchNode(const Scope&, const Args&);
JSValue compileSpaceInputNode(const Scope&, const Args&);
JSValue compileNormalizedSpaceInputNode(const Scope&, const Args&);
JSValue compileTexcoordNode(const Scope&, const Args&);
JSValue compileGeomColorNode(const Scope&, const Args&);
JSValue compileImageLikeNode(const Scope&, const Args&);
JSValue compileTiledImageNode(const Scope&, const Args&);
JSValue compileHexTiledNormalMapNode(const Scope&, const Args&);
JSValue getHextileLuminanceWeights(const Scope&, const Args&);
JSValue compileHexTiledTextureNode(const Scope&, const Args&);
JSValue compileGltfTextureNode(const Scope&, const Args&);
JSValue compileGltfColorImageNode(const Scope&, const Args&);
JSValue compileGltfAnisotropyImageNode(const Scope&, const Args&);
JSValue compileGltfIridescenceThicknessNode(const Scope&, const Args&);
JSValue compileTransformMatrixNode(const Scope&, const Args&);
JSValue compileCreateMatrixNode(const Scope&, const Args&);
JSValue getMatrixElement(const Scope&, const Args&);
JSValue determinant2(const Scope&, const Args&);
JSValue determinant3(const Scope&, const Args&);
JSValue compileInvertMatrix3Node(const Scope&, const Args&);
JSValue compileInvertMatrix4Node(const Scope&, const Args&);
JSValue compileInvertMatrixNode(const Scope&, const Args&);

JSValue toBooleanMaskNode(const Scope& scope, const Args& arguments) {
    const auto node = arg(arguments, 0);
    return invoke(JSValue(MaterialXUtils::toBooleanNode(node)),
                  "select")({scope("float", {JSValue(1)}), scope("float", {JSValue(0)})});
}

JSValue getZeroNodeForType(const Scope& scope, const Args& arguments) {
    const auto type = arg(arguments, 0);
    if (type.strictEquals(JSValue("vector2")))
        return scope("vec2", {JSValue(0), JSValue(0)});
    if ((type.strictEquals(JSValue("vector3")) || type.strictEquals(JSValue("color3"))))
        return scope("vec3", {JSValue(0), JSValue(0), JSValue(0)});
    if ((type.strictEquals(JSValue("vector4")) || type.strictEquals(JSValue("color4"))))
        return scope("vec4", {JSValue(0), JSValue(0), JSValue(0), JSValue(0)});
    return scope("float", {JSValue(0)});
}

JSValue toTextureDefaultNode(const Scope& scope, const Args& arguments) {
    const auto node = arg(arguments, 0);
    const auto type = arg(arguments, 1);
    if (type.strictEquals(JSValue("vector2")))
        return scope("vec4", {node, JSValue(0), JSValue(1)});
    if ((type.strictEquals(JSValue("vector3")) || type.strictEquals(JSValue("color3"))))
        return scope("vec4", {node, JSValue(1)});
    if ((type.strictEquals(JSValue("vector4")) || type.strictEquals(JSValue("color4"))))
        return scope("vec4", {node});
    return scope("vec4", {node, JSValue(0), JSValue(0), JSValue(1)});
}

JSValue getTextureInputs(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto file = invoke(nodeX, "getChildByName")({JSValue("file")});
    const auto uvNode = invoke(nodeX, "getNodeByName")({JSValue("texcoord")});
    const auto textureFile = (file.toBoolean() ? invoke(file, "getTexture")({}) : JSValue(nullptr));
    const auto defaultNode = invoke(nodeX, "getNodeByName")({JSValue("default")});
    const auto addressModes = invoke(nodeX, "getTextureAddressModes")({});
    return record({{"file", file},
                   {"uvNode", uvNode},
                   {"textureFile", textureFile},
                   {"defaultNode", defaultNode},
                   {"addressModes", addressModes}});
}

JSValue applyTextureAddressModeDefault(const Scope& scope, const Args& arguments) {
    const auto node = arg(arguments, 0);
    const auto uvNode = arg(arguments, 1);
    const auto addressModes = arg(arguments, 2);
    const auto defaultNode = arg(arguments, 3);
    auto outsideBounds = JSValue(nullptr);
    if (addressModes.get("u").strictEquals(JSValue("constant"))) {
        const auto u = scope("element", {uvNode, JSValue(0)});
        outsideBounds = invoke(invoke(u, "lessThan")({JSValue(0)}),
                               "or")({invoke(u, "greaterThan")({JSValue(1)})});
    }
    if (addressModes.get("v").strictEquals(JSValue("constant"))) {
        const auto v = scope("element", {uvNode, JSValue(1)});
        const auto vOutsideBounds = invoke(invoke(v, "lessThan")({JSValue(0)}),
                                           "or")({invoke(v, "greaterThan")({JSValue(1)})});
        outsideBounds = (outsideBounds.toBoolean() ? invoke(outsideBounds, "or")({vOutsideBounds})
                                                   : vOutsideBounds);
    }
    return (outsideBounds.toBoolean() ? invoke(outsideBounds, "select")({defaultNode, node})
                                      : node);
}

JSValue sampleTexture(const Scope& scope, const Args& arguments) {
    const auto textureFile = arg(arguments, 0);
    const auto uvNode = arg(arguments, 1);
    const auto compileContext = arg(arguments, 2);
    const auto fallback = arg(arguments, 3);
    auto addressModes = arg(arguments, 4);
    if (addressModes.isUndefined())
        addressModes = JSValue(nullptr);
    auto defaultNode = arg(arguments, 5);
    if (defaultNode.isUndefined())
        defaultNode = fallback;
    if (!textureFile.toBoolean())
        return fallback;
    const auto textureUvNode = invoke(compileContext, "mxFromBottomLeftUvSpace")({uvNode});
    const auto sampled = scope("texture", {textureFile, textureUvNode});
    return (addressModes.toBoolean()
                ? applyTextureAddressModeDefault(
                      scope, {sampled, textureUvNode, addressModes, defaultNode})
                : sampled);
}

JSValue applyTextureColorSpace(const Scope& scope, const Args& arguments) {
    const auto node = arg(arguments, 0);
    const auto file = arg(arguments, 1);
    const auto colorSpaceNode =
        (file.toBoolean() ? invoke(file, "getColorSpaceNode")({}) : JSValue(nullptr));
    return (colorSpaceNode.toBoolean() ? colorSpaceNode.call({}, {node}) : node);
}

JSValue compileConvertNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto input = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto inputElement = invoke(nodeX, "getChildByName")({JSValue("in")});
    const auto inputType = ((inputElement.toBoolean() && inputElement.get("type").toBoolean())
                                ? inputElement.get("type")
                                : invoke(nodeX, "getNodeDefInputType")({JSValue("in")}));
    const auto nodeClass = orElse(invoke(nodeX, "getClassFromType")({nodeX.get("type")}),
                                  [&] { return scope.get("float"); });
    if (nodeX.get("type").strictEquals(JSValue("boolean"))) {
        return JSValue(MaterialXUtils::toBooleanNode(input));
    }
    if (inputType.strictEquals(JSValue("boolean"))) {
        const auto inputMask = toBooleanMaskNode(scope, {input});
        if (isVectorType(nodeX.get("type"))) {
            const auto componentCount =
                JSValue(MaterialXUtils::getComponentCountForType(nodeX.get("type")));
            return nodeClass.call({},
                                  Args(static_cast<size_t>(componentCount.toNumber()), inputMask));
        }
        return nodeClass.call({}, {inputMask});
    }
    if ((isScalarType(inputType) && isVectorType(nodeX.get("type")))) {
        const auto componentCount =
            JSValue(MaterialXUtils::getComponentCountForType(nodeX.get("type")));
        return nodeClass.call({}, Args(static_cast<size_t>(componentCount.toNumber()), input));
    }
    if ((isVectorType(inputType) && isScalarType(nodeX.get("type")))) {
        return nodeClass.call({}, {scope("element", {input, JSValue(0)})});
    }
    return nodeClass.call({}, {input});
}

JSValue compileConstantNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    return invoke(nodeX, "getNodeByName")({JSValue("value")});
}

JSValue compileArtisticIorNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto out = arg(arguments, 1);
    const auto reflectivity =
        scope("clamp", {invoke(nodeX, "getNodeByName")({JSValue("reflectivity")}),
                        scope("vec3", {JSValue(0), JSValue(0), JSValue(0)}),
                        scope("vec3", {JSValue(0.99), JSValue(0.99), JSValue(0.99)})});
    const auto edgeColor = invoke(nodeX, "getNodeByName")({JSValue("edge_color")});
    const auto one = scope("vec3", {JSValue(1), JSValue(1), JSValue(1)});
    const auto nMin =
        scope("div", {scope("sub", {one, reflectivity}), scope("add", {one, reflectivity})});
    const auto nMax = scope("div", {scope("add", {one, scope("sqrt", {reflectivity})}),
                                    scope("sub", {one, scope("sqrt", {reflectivity})})});
    const auto ior = scope("mix", {nMax, nMin, edgeColor});
    const auto iorPlusOne = scope("add", {ior, one});
    const auto iorMinusOne = scope("sub", {ior, one});
    const auto k2 = scope(
        "max",
        {scope("div",
               {scope("sub", {scope("mul", {scope("mul", {iorPlusOne, iorPlusOne}), reflectivity}),
                              scope("mul", {iorMinusOne, iorMinusOne})}),
                scope("sub", {one, reflectivity})}),
         scope("vec3", {JSValue(0), JSValue(0), JSValue(0)})});
    const auto extinction = scope("sqrt", {k2});
    return (out.strictEquals(JSValue("extinction")) ? extinction : ior);
}

JSValue compileBooleanConditionalNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    if (!nodeX.get("type").strictEquals(JSValue("boolean")))
        return JSValue(nullptr);
    if (((!nodeX.get("element").strictEquals(JSValue("ifgreater")) &&
          !nodeX.get("element").strictEquals(JSValue("ifgreatereq"))) &&
         !nodeX.get("element").strictEquals(JSValue("ifequal"))))
        return JSValue(nullptr);
    const auto value1 = invoke(nodeX, "getNodeByName")({JSValue("value1")});
    const auto value2 = invoke(nodeX, "getNodeByName")({JSValue("value2")});
    if (nodeX.get("element").strictEquals(JSValue("ifgreater")))
        return invoke(value1, "greaterThan")({value2});
    if (nodeX.get("element").strictEquals(JSValue("ifgreatereq")))
        return invoke(value1, "greaterThanEqual")({value2});
    if (nodeX.get("element").strictEquals(JSValue("ifequal")))
        return invoke(value1, "equal")({value2});
    return JSValue(nullptr);
}

JSValue compileClampNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto low = invoke(nodeX, "getNodeByName")({JSValue("low")});
    const auto high = invoke(nodeX, "getNodeByName")({JSValue("high")});
    return scope("min", {scope("max", {inNode, low}), high});
}

JSValue compileNormalizeNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto zeroNode = getZeroNodeForType(scope, {nodeX.get("type")});
    const auto lengthSquared = scope("dot", {inNode, inNode});
    const auto safeLengthSquared = scope("max", {lengthSquared, scope("float", {JSValue(1e-8)})});
    const auto normalized = scope(
        "mul",
        {inNode, scope("div", {scope("float", {JSValue(1)}), scope("sqrt", {safeLengthSquared})})});
    return invoke(
        invoke(scope("abs", {lengthSquared}), "lessThan")({scope("float", {JSValue(1e-8)})}),
        "select")({zeroNode, normalized});
}

JSValue compileRemapNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto inLow = invoke(nodeX, "getNodeByName")({JSValue("inlow")});
    const auto inHigh = invoke(nodeX, "getNodeByName")({JSValue("inhigh")});
    const auto outLow = invoke(nodeX, "getNodeByName")({JSValue("outlow")});
    const auto outHigh = invoke(nodeX, "getNodeByName")({JSValue("outhigh")});
    const auto denominator = scope("sub", {inHigh, inLow});
    const auto isDegenerate =
        invoke(scope("abs", {denominator}), "lessThan")({scope("float", {JSValue(1e-8)})});
    const auto safeDenominator =
        invoke(isDegenerate, "select")({scope("float", {JSValue(1)}), denominator});
    const auto remapped =
        scope("add", {scope("mul", {scope("div", {scope("sub", {inNode, inLow}), safeDenominator}),
                                    scope("sub", {outHigh, outLow})}),
                      outLow});
    return invoke(isDegenerate, "select")({outLow, remapped});
}

JSValue compileRangeNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto inLow = invoke(nodeX, "getNodeByName")({JSValue("inlow")});
    const auto inHigh = invoke(nodeX, "getNodeByName")({JSValue("inhigh")});
    const auto outLow = invoke(nodeX, "getNodeByName")({JSValue("outlow")});
    const auto outHigh = invoke(nodeX, "getNodeByName")({JSValue("outhigh")});
    const auto gamma = invoke(nodeX, "getNodeByName")({JSValue("gamma")});
    const auto doClamp = invoke(nodeX, "getNodeByName")({JSValue("doclamp")});
    const auto denominator = scope("sub", {inHigh, inLow});
    const auto isDegenerate =
        invoke(scope("abs", {denominator}), "lessThan")({scope("float", {JSValue(1e-8)})});
    const auto safeDenominator =
        invoke(isDegenerate, "select")({scope("float", {JSValue(1)}), denominator});
    const auto normalized = scope("div", {scope("sub", {inNode, inLow}), safeDenominator});
    const auto reciprocalGamma = scope("div", {scope("float", {JSValue(1)}), gamma});
    const auto gammaApplied =
        scope("mul", {scope("pow", {scope("abs", {normalized}), reciprocalGamma}),
                      scope("sign", {normalized})});
    const auto remapped =
        scope("add", {scope("mul", {gammaApplied, scope("sub", {outHigh, outLow})}), outLow});
    const auto result = invoke(isDegenerate, "select")({outLow, remapped});
    const auto clamped = scope("min", {scope("max", {result, outLow}), outHigh});
    return invoke(JSValue(MaterialXUtils::toBooleanNode(doClamp)), "select")({clamped, result});
}

JSValue compileSwitchNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto fallbackNode = getSwitchBranchNode(scope, {nodeX, JSValue(1)});
    const auto switchIndex = scope(
        "add",
        {scope("floor", {scope("float", {invoke(nodeX, "getNodeByName")({JSValue("which")})})}),
         JSValue(1)});
    const auto whichNode =
        scope("clamp", {scope("float", {switchIndex}), scope("float", {JSValue(1)}),
                        scope("float", {JSValue(10)})});
    auto result = fallbackNode;
    for (unsigned branchIndex = 2; branchIndex <= 10; ++branchIndex) {
        const auto branchNode = getSwitchBranchNode(scope, {nodeX, branchIndex});
        result = invoke(invoke(whichNode, "equal")({scope("float", {branchIndex})}),
                        "select")({branchNode, result});
    }
    return result;
}

JSValue compileSpaceInputNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto objectNode = arg(arguments, 1);
    const auto worldNode = arg(arguments, 2);
    const auto space = JSValue(MaterialXUtils::normalizeSpaceName(
        invoke(nodeX, "getNodeByName")({JSValue("space")}), JSValue("object")));
    return (space.strictEquals(JSValue("world")) ? worldNode : objectNode);
}

JSValue compileNormalizedSpaceInputNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto objectNode = arg(arguments, 1);
    const auto worldNode = arg(arguments, 2);
    return scope("normalize", {compileSpaceInputNode(scope, {nodeX, objectNode, worldNode})});
}

JSValue compileTexcoordNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto indexNode = invoke(nodeX, "getChildByName")({JSValue("index")});
    const auto index =
        (indexNode.toBoolean()
             ? nativeParseIntFunction().call({}, {indexNode.get("value"), JSValue(10)})
             : JSValue(0));
    return invoke(compileContext, "getTexcoordNode")({index});
}

JSValue compileGeomColorNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto indexNode = invoke(nodeX, "getChildByName")({JSValue("index")});
    const auto index =
        (indexNode.toBoolean()
             ? nativeParseIntFunction().call({}, {indexNode.get("value"), JSValue(10)})
             : JSValue(0));
    return scope("vertexColor", {index});
}

JSValue compileImageLikeNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto file = textureInputs.get("file");
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto defaultNode = textureInputs.get("defaultNode");
    const auto addressModes = textureInputs.get("addressModes");
    const auto textureDefault = toTextureDefaultNode(scope, {defaultNode, nodeX.get("type")});
    const auto node = sampleTexture(
        scope, {textureFile, uvNode, compileContext, textureDefault, addressModes, textureDefault});
    return applyTextureColorSpace(scope, {node, file});
}

JSValue compileTiledImageNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto file = textureInputs.get("file");
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto defaultNode = textureInputs.get("defaultNode");
    const auto addressModes = textureInputs.get("addressModes");
    const auto textureDefault = toTextureDefaultNode(scope, {defaultNode, nodeX.get("type")});
    if (!textureFile.toBoolean()) {
        return textureDefault;
    }
    const auto uvTiling = invoke(nodeX, "getNodeByName")({JSValue("uvtiling")});
    const auto uvOffset = invoke(nodeX, "getNodeByName")({JSValue("uvoffset")});
    const auto transformedUv =
        invoke(compileContext, "mxTransformUv")({uvTiling, uvOffset, uvNode});
    const auto node = sampleTexture(scope, {textureFile, transformedUv, compileContext,
                                            textureDefault, addressModes, textureDefault});
    return applyTextureColorSpace(scope, {node, file});
}

JSValue getHextileLuminanceWeights(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto c0 = arg(arguments, 1);
    const auto c1 = arg(arguments, 2);
    const auto c2 = arg(arguments, 3);
    const auto falloffContrast = invoke(nodeX, "getNodeByName")({JSValue("falloffcontrast")});
    auto lumaCoeffs = invoke(nodeX, "getNodeByName")({JSValue("lumacoeffs")});
    const auto lumaCoeffsInput = invoke(nodeX, "getChildByName")({JSValue("lumacoeffs")});
    if ((lumaCoeffsInput.toBoolean() && lumaCoeffsInput.get("isConst").toBoolean())) {
        const auto lumaCoeffValues = invoke(lumaCoeffsInput, "getVector")({});
        if (lumaCoeffValues.get("length").strictEquals(JSValue(3))) {
            lumaCoeffs =
                scope("vec3", {lumaCoeffValues.get(JSValue(0)), lumaCoeffValues.get(JSValue(1)),
                               lumaCoeffValues.get(JSValue(2))});
        }
    }
    const auto falloffContrastWeight = scope("mul", {falloffContrast, JSValue(0.5)});
    return scope(
        "mix",
        {scope("vec3", {JSValue(1), JSValue(1), JSValue(1)}),
         scope("vec3", {scope("dot", {c0, lumaCoeffs}), scope("dot", {c1, lumaCoeffs}),
                        scope("dot", {c2, lumaCoeffs})}),
         scope("vec3", {falloffContrastWeight, falloffContrastWeight, falloffContrastWeight})});
}

JSValue compileHexTiledTextureNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto category = arg(arguments, 2);
    const auto file = invoke(nodeX, "getChildByName")({JSValue("file")});
    if (!file.toBoolean()) {
        invoke(nodeX.get("materialX").get("log"), "add")(
            {nativeMaterialXLogCodes().get("INVALID_VALUE"),
             JSValue(std::string("Texture node \"") +
                     orElse(nodeX.get("name"), [&] { return nodeX.get("element"); }).toString() +
                     "\" is missing required input \"file\"."),
             nodeX.get("name")});
        if (category.strictEquals(JSValue("hextilednormalmap"))) {
            return scope("normalize", {invoke(nodeX, "getNodeByName")({JSValue("normal")})});
        }
        return scope("vec4", {JSValue(0), JSValue(0), JSValue(0), JSValue(1)});
    }
    const auto textureFile = invoke(file, "getTexture")({});
    if (!textureFile.toBoolean()) {
        if (category.strictEquals(JSValue("hextilednormalmap"))) {
            return scope("normalize", {invoke(nodeX, "getNodeByName")({JSValue("normal")})});
        }
        return scope("vec4", {JSValue(0), JSValue(0), JSValue(0), JSValue(1)});
    }
    const auto uvNode = invoke(nodeX, "getNodeByName")({JSValue("texcoord")});
    const auto tiling = invoke(nodeX, "getNodeByName")({JSValue("tiling")});
    const auto rotation = invoke(nodeX, "getNodeByName")({JSValue("rotation")});
    const auto rotationRange = invoke(nodeX, "getNodeByName")({JSValue("rotationrange")});
    const auto scale = invoke(nodeX, "getNodeByName")({JSValue("scale")});
    const auto scaleRange = invoke(nodeX, "getNodeByName")({JSValue("scalerange")});
    const auto offset = invoke(nodeX, "getNodeByName")({JSValue("offset")});
    const auto offsetRange = invoke(nodeX, "getNodeByName")({JSValue("offsetrange")});
    const auto falloff = invoke(nodeX, "getNodeByName")({JSValue("falloff")});
    const auto transformedUv =
        invoke(compileContext, "mxFromBottomLeftUvSpace")({scope("mul", {uvNode, tiling})});
    const auto tileData = invoke(compileContext, "mxHextileCoord")(
        {transformedUv, rotation, rotationRange, scale, scaleRange, offset, offsetRange});
    auto sample0 =
        invoke(scope("texture", {textureFile, tileData.get("coords").get(JSValue(0))}),
               "grad")({tileData.get("ddx").get(JSValue(0)), tileData.get("ddy").get(JSValue(0))});
    auto sample1 =
        invoke(scope("texture", {textureFile, tileData.get("coords").get(JSValue(1))}),
               "grad")({tileData.get("ddx").get(JSValue(1)), tileData.get("ddy").get(JSValue(1))});
    auto sample2 =
        invoke(scope("texture", {textureFile, tileData.get("coords").get(JSValue(2))}),
               "grad")({tileData.get("ddx").get(JSValue(2)), tileData.get("ddy").get(JSValue(2))});
    const auto sample0Raw = sample0;
    const auto sample1Raw = sample1;
    const auto sample2Raw = sample2;
    const auto colorSpaceNode = invoke(file, "getColorSpaceNode")({});
    if (colorSpaceNode.toBoolean()) {
        sample0 = colorSpaceNode.call({}, {sample0});
        sample1 = colorSpaceNode.call({}, {sample1});
        sample2 = colorSpaceNode.call({}, {sample2});
    }
    const auto c0 = JSValue(MaterialXUtils::toVec3Channels(sample0));
    const auto c1 = JSValue(MaterialXUtils::toVec3Channels(sample1));
    const auto c2 = JSValue(MaterialXUtils::toVec3Channels(sample2));
    const auto cw = (category.strictEquals(JSValue("hextilednormalmap"))
                         ? scope("vec3", {JSValue(1), JSValue(1), JSValue(1)})
                         : getHextileLuminanceWeights(scope, {nodeX, c0, c1, c2}));
    const auto blendWeights = invoke(compileContext, "mxHextileComputeBlendWeights")(
        {cw, tileData.get("weights"), falloff});
    const auto alphaWeights = invoke(compileContext, "mxHextileComputeBlendWeights")(
        {scope("vec3", {JSValue(1), JSValue(1), JSValue(1)}), tileData.get("weights"), falloff});
    const auto blendedRgb = scope(
        "add", {scope("add", {scope("mul", {scope("element", {blendWeights, JSValue(0)}), c0}),
                              scope("mul", {scope("element", {blendWeights, JSValue(1)}), c1})}),
                scope("mul", {scope("element", {blendWeights, JSValue(2)}), c2})});
    const auto blendedAlpha =
        scope("add", {scope("add", {scope("mul", {scope("element", {alphaWeights, JSValue(0)}),
                                                  scope("element", {sample0Raw, JSValue(3)})}),
                                    scope("mul", {scope("element", {alphaWeights, JSValue(1)}),
                                                  scope("element", {sample1Raw, JSValue(3)})})}),
                      scope("mul", {scope("element", {alphaWeights, JSValue(2)}),
                                    scope("element", {sample2Raw, JSValue(3)})})});
    const auto blended = scope("vec4", {blendedRgb, blendedAlpha});
    if (category.strictEquals(JSValue("hextilednormalmap"))) {
        const auto flipGNode = invoke(nodeX, "getNodeByName")({JSValue("flip_g")});
        auto normalSample = blended;
        if (flipGNode.toBoolean()) {
            const auto flippedSample =
                scope("vec4", {scope("element", {blended, JSValue(0)}),
                               scope("sub", {JSValue(1), scope("element", {blended, JSValue(1)})}),
                               scope("element", {blended, JSValue(2)}),
                               scope("element", {blended, JSValue(3)})});
            normalSample = invoke(JSValue(MaterialXUtils::toBooleanNode(flipGNode)),
                                  "select")({flippedSample, blended});
        }
        return compileHexTiledNormalMapNode(
            scope, {nodeX, compileContext, JSValue(MaterialXUtils::toVec3Channels(normalSample))});
    }
    return blended;
}

JSValue compileGltfTextureNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto category = arg(arguments, 2);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto file = textureInputs.get("file");
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto addressModes = textureInputs.get("addressModes");
    auto transformedUv = uvNode;
    const auto place2d = compileContext.get("nodeLibrary").get("place2d");
    if (place2d.toBoolean()) {
        const auto pivot = invoke(nodeX, "getNodeByName")({JSValue("pivot")});
        const auto scale = invoke(nodeX, "getNodeByName")({JSValue("scale")});
        const auto rotate = invoke(nodeX, "getNodeByName")({JSValue("rotate")});
        const auto offset = invoke(nodeX, "getNodeByName")({JSValue("offset")});
        const auto operationorder = invoke(nodeX, "getNodeByName")({JSValue("operationorder")});
        transformedUv = invoke(place2d, "nodeFunc")(
            {uvNode, pivot, scope("div", {scope("vec2", {JSValue(1), JSValue(1)}), scale}),
             scope("mul", {rotate, JSValue(-1)}),
             scope("mul", {offset, scope("vec2", {JSValue(-1), JSValue(1)})}), operationorder});
    }
    const auto defaultInput = invoke(nodeX, "getNodeByName")({JSValue("default")});
    JSValue fallback;
    if ((nodeX.get("type").strictEquals(JSValue("color3")) ||
         nodeX.get("type").strictEquals(JSValue("vector3")))) {
        const auto defaultColor = orElse(
            defaultInput, [&] { return scope("vec3", {JSValue(0), JSValue(0), JSValue(0)}); });
        fallback = scope("vec4", {scope("element", {defaultColor, JSValue(0)}),
                                  scope("element", {defaultColor, JSValue(1)}),
                                  scope("element", {defaultColor, JSValue(2)}), JSValue(1)});
    } else if ((nodeX.get("type").strictEquals(JSValue("color4")) ||
                nodeX.get("type").strictEquals(JSValue("vector4")))) {
        fallback = orElse(defaultInput, [&] {
            return scope("vec4", {JSValue(0), JSValue(0), JSValue(0), JSValue(1)});
        });
    } else {
        const auto defaultValue =
            orElse(defaultInput, [&] { return scope("float", {JSValue(0)}); });
        fallback = scope("vec4", {defaultValue, JSValue(0), JSValue(0), JSValue(1)});
    }
    const auto node = applyTextureColorSpace(
        scope, {sampleTexture(scope, {textureFile, transformedUv, compileContext, fallback,
                                      addressModes, fallback}),
                file});
    if (category.strictEquals(JSValue("gltf_normalmap"))) {
        const auto normalScale = invoke(nodeX, "getNodeByName")({JSValue("scale")});
        return scope("normalMap", {node, normalScale});
    }
    const auto factor = (invoke(nodeX, "declaresInput")({JSValue("factor")}).toBoolean()
                             ? invoke(nodeX, "getNodeByName")({JSValue("factor")})
                             : JSValue(nullptr));
    if (factor.toBoolean()) {
        if ((nodeX.get("type").strictEquals(JSValue("color3")) ||
             nodeX.get("type").strictEquals(JSValue("vector3")))) {
            return scope("mul", {factor, JSValue(MaterialXUtils::toVec3Channels(node))});
        }
        return scope("mul", {factor, node});
    }
    return node;
}

JSValue compileGltfColorImageNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto out = arg(arguments, 1);
    const auto compileContext = arg(arguments, 2);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto file = textureInputs.get("file");
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto addressModes = textureInputs.get("addressModes");
    auto transformedUv = uvNode;
    const auto place2d = compileContext.get("nodeLibrary").get("place2d");
    if (place2d.toBoolean()) {
        const auto pivot = invoke(nodeX, "getNodeByName")({JSValue("pivot")});
        const auto scale = invoke(nodeX, "getNodeByName")({JSValue("scale")});
        const auto rotate = invoke(nodeX, "getNodeByName")({JSValue("rotate")});
        const auto offset = invoke(nodeX, "getNodeByName")({JSValue("offset")});
        const auto operationorder = scope("int", {JSValue(0)});
        transformedUv = invoke(place2d, "nodeFunc")(
            {uvNode, pivot, scope("div", {scope("vec2", {JSValue(1), JSValue(1)}), scale}),
             scope("mul", {rotate, JSValue(-1)}),
             scope("mul", {offset, scope("vec2", {JSValue(-1), JSValue(1)})}), operationorder});
    }
    const auto defaultInput = invoke(nodeX, "getNodeByName")({JSValue("default")});
    const auto fallback = scope("vec4", {defaultInput});
    const auto sampled = sampleTexture(
        scope, {textureFile, transformedUv, compileContext, fallback, addressModes, fallback});
    const auto converted = applyTextureColorSpace(scope, {sampled, file});
    const auto color = invoke(nodeX, "getNodeByName")({JSValue("color")});
    const auto geomcolor = invoke(nodeX, "getNodeByName")({JSValue("geomcolor")});
    const auto modulated = scope("mul", {scope("mul", {converted, color}), geomcolor});
    if (out.strictEquals(JSValue("outa"))) {
        return scope("element", {modulated, JSValue(3)});
    }
    return JSValue(MaterialXUtils::toVec3Channels(modulated));
}

JSValue compileGltfAnisotropyImageNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto out = arg(arguments, 1);
    const auto compileContext = arg(arguments, 2);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto addressModes = textureInputs.get("addressModes");
    const auto defaultInput = invoke(nodeX, "getNodeByName")({JSValue("default")});
    const auto fallback = scope("vec4", {scope("element", {defaultInput, JSValue(0)}),
                                         scope("element", {defaultInput, JSValue(1)}),
                                         scope("element", {defaultInput, JSValue(2)}), JSValue(1)});
    const auto sampled = sampleTexture(
        scope, {textureFile, uvNode, compileContext, fallback, addressModes, fallback});
    const auto anisotropyStrengthFactor =
        invoke(nodeX, "getNodeByName")({JSValue("anisotropy_strength")});
    const auto anisotropyRotationFactor =
        invoke(nodeX, "getNodeByName")({JSValue("anisotropy_rotation")});
    const auto encodedDirection = scope(
        "vec2", {scope("sub", {scope("mul", {scope("element", {sampled, JSValue(0)}), JSValue(2)}),
                               JSValue(1)}),
                 scope("sub", {scope("mul", {scope("element", {sampled, JSValue(1)}), JSValue(2)}),
                               JSValue(1)})});
    const auto textureRotation =
        scope("mx_atan2", {scope("element", {encodedDirection, JSValue(1)}),
                           scope("element", {encodedDirection, JSValue(0)})});
    const auto anisotropyStrengthOut = scope(
        "clamp", {scope("mul", {anisotropyStrengthFactor, scope("element", {sampled, JSValue(2)})}),
                  JSValue(0), JSValue(1)});
    const auto anisotropyRotationOut = scope("add", {anisotropyRotationFactor, textureRotation});
    if (out.strictEquals(JSValue("anisotropy_rotation_out"))) {
        return anisotropyRotationOut;
    }
    return anisotropyStrengthOut;
}

JSValue compileGltfIridescenceThicknessNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto textureInputs = getTextureInputs(scope, {nodeX});
    const auto uvNode = textureInputs.get("uvNode");
    const auto textureFile = textureInputs.get("textureFile");
    const auto addressModes = textureInputs.get("addressModes");
    const auto fallback = scope("vec4", {JSValue(0), JSValue(0), JSValue(0), JSValue(1)});
    const auto sampled = sampleTexture(
        scope, {textureFile, uvNode, compileContext, fallback, addressModes, fallback});
    const auto sampledThickness = scope("element", {sampled, JSValue(0)});
    const auto thicknessMin = invoke(nodeX, "getNodeByName")({JSValue("thicknessMin")});
    const auto thicknessMax = invoke(nodeX, "getNodeByName")({JSValue("thicknessMax")});
    return scope("add", {thicknessMin, scope("mul", {sampledThickness,
                                                     scope("sub", {thicknessMax, thicknessMin})})});
}

JSValue compileTransformMatrixNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto inputType = invoke(nodeX, "getNodeDefInputType")({JSValue("in")});
    const auto matrixType = invoke(nodeX, "getNodeDefInputType")({JSValue("mat")});
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    const auto matrixNode = invoke(nodeX, "getNodeByName")({JSValue("mat")});
    if (inputType.strictEquals(JSValue("vector2"))) {
        const auto transformed =
            scope("mul", {matrixNode,
                          scope("vec3", {scope("element", {inNode, JSValue(0)}),
                                         scope("element", {inNode, JSValue(1)}), JSValue(1)})});
        return scope("vec2", {scope("element", {transformed, JSValue(0)}),
                              scope("element", {transformed, JSValue(1)})});
    }
    if ((inputType.strictEquals(JSValue("vector3")) &&
         matrixType.strictEquals(JSValue("matrix33")))) {
        return scope("mul", {matrixNode, scope("vec3", {scope("element", {inNode, JSValue(0)}),
                                                        scope("element", {inNode, JSValue(1)}),
                                                        scope("element", {inNode, JSValue(2)})})});
    }
    if (inputType.strictEquals(JSValue("vector3"))) {
        const auto transformed =
            scope("mul", {matrixNode,
                          scope("vec4", {scope("element", {inNode, JSValue(0)}),
                                         scope("element", {inNode, JSValue(1)}),
                                         scope("element", {inNode, JSValue(2)}), JSValue(1)})});
        return scope("vec3", {scope("element", {transformed, JSValue(0)}),
                              scope("element", {transformed, JSValue(1)}),
                              scope("element", {transformed, JSValue(2)})});
    }
    return scope("mul", {matrixNode, scope("vec4", {scope("element", {inNode, JSValue(0)}),
                                                    scope("element", {inNode, JSValue(1)}),
                                                    scope("element", {inNode, JSValue(2)}),
                                                    scope("element", {inNode, JSValue(3)})})});
}

JSValue compileCreateMatrixNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    if (nodeX.get("type").strictEquals(JSValue("matrix44"))) {
        const auto vector3Input = JSValue(invoke(nodeX, "getNodeDefInputType")({JSValue("in1")})
                                              .strictEquals(JSValue("vector3")));
        const auto toVec4Input = [&](const JSValue& name, const JSValue& w) -> JSValue {
            const auto input = invoke(nodeX, "getNodeByName")({name});
            return (vector3Input.toBoolean()
                        ? scope("vec4", {scope("element", {input, JSValue(0)}),
                                         scope("element", {input, JSValue(1)}),
                                         scope("element", {input, JSValue(2)}), w})
                        : input);
        };
        const auto in1 = toVec4Input(JSValue("in1"), JSValue(0));
        const auto in2 = toVec4Input(JSValue("in2"), JSValue(0));
        const auto in3 = toVec4Input(JSValue("in3"), JSValue(0));
        const auto in4 = toVec4Input(JSValue("in4"), JSValue(1));
        return scope("mat4", {in1, in2, in3, in4});
    }
    const auto in1 = invoke(nodeX, "getNodeByName")({JSValue("in1")});
    const auto in2 = invoke(nodeX, "getNodeByName")({JSValue("in2")});
    const auto in3 = invoke(nodeX, "getNodeByName")({JSValue("in3")});
    return scope("mat3", {in1, in2, in3});
}

JSValue getMatrixElement(const Scope& scope, const Args& arguments) {
    const auto matrixNode = arg(arguments, 0);
    const auto row = arg(arguments, 1);
    const auto column = arg(arguments, 2);
    return scope("element", {scope("element", {matrixNode, column}), row});
}

JSValue determinant2(const Scope& scope, const Args& arguments) {
    const auto a = arg(arguments, 0);
    const auto b = arg(arguments, 1);
    const auto c = arg(arguments, 2);
    const auto d = arg(arguments, 3);
    return scope("sub", {scope("mul", {a, d}), scope("mul", {b, c})});
}

JSValue determinant3(const Scope& scope, const Args& arguments) {
    const auto m00 = arg(arguments, 0);
    const auto m01 = arg(arguments, 1);
    const auto m02 = arg(arguments, 2);
    const auto m10 = arg(arguments, 3);
    const auto m11 = arg(arguments, 4);
    const auto m12 = arg(arguments, 5);
    const auto m20 = arg(arguments, 6);
    const auto m21 = arg(arguments, 7);
    const auto m22 = arg(arguments, 8);
    return scope("add",
                 {scope("sub", {scope("mul", {m00, determinant2(scope, {m11, m12, m21, m22})}),
                                scope("mul", {m01, determinant2(scope, {m10, m12, m20, m22})})}),
                  scope("mul", {m02, determinant2(scope, {m10, m11, m20, m21})})});
}

JSValue compileInvertMatrix3Node(const Scope& scope, const Args& arguments) {
    const auto matrixNode = arg(arguments, 0);
    const auto m00 = getMatrixElement(scope, {matrixNode, JSValue(0), JSValue(0)});
    const auto m01 = getMatrixElement(scope, {matrixNode, JSValue(0), JSValue(1)});
    const auto m02 = getMatrixElement(scope, {matrixNode, JSValue(0), JSValue(2)});
    const auto m10 = getMatrixElement(scope, {matrixNode, JSValue(1), JSValue(0)});
    const auto m11 = getMatrixElement(scope, {matrixNode, JSValue(1), JSValue(1)});
    const auto m12 = getMatrixElement(scope, {matrixNode, JSValue(1), JSValue(2)});
    const auto m20 = getMatrixElement(scope, {matrixNode, JSValue(2), JSValue(0)});
    const auto m21 = getMatrixElement(scope, {matrixNode, JSValue(2), JSValue(1)});
    const auto m22 = getMatrixElement(scope, {matrixNode, JSValue(2), JSValue(2)});
    const auto inv00 = determinant2(scope, {m11, m12, m21, m22});
    const auto inv01 = determinant2(scope, {m02, m01, m22, m21});
    const auto inv02 = determinant2(scope, {m01, m02, m11, m12});
    const auto inv10 = determinant2(scope, {m12, m10, m22, m20});
    const auto inv11 = determinant2(scope, {m00, m02, m20, m22});
    const auto inv12 = determinant2(scope, {m02, m00, m12, m10});
    const auto inv20 = determinant2(scope, {m10, m11, m20, m21});
    const auto inv21 = determinant2(scope, {m01, m00, m21, m20});
    const auto inv22 = determinant2(scope, {m00, m01, m10, m11});
    const auto determinant =
        scope("add", {scope("add", {scope("mul", {m00, inv00}), scope("mul", {m01, inv10})}),
                      scope("mul", {m02, inv20})});
    return scope("mat3", {scope("div", {inv00, determinant}), scope("div", {inv10, determinant}),
                          scope("div", {inv20, determinant}), scope("div", {inv01, determinant}),
                          scope("div", {inv11, determinant}), scope("div", {inv21, determinant}),
                          scope("div", {inv02, determinant}), scope("div", {inv12, determinant}),
                          scope("div", {inv22, determinant})});
}

JSValue compileInvertMatrixNode(const Scope& scope, const Args& arguments) {
    const auto nodeX = arg(arguments, 0);
    const auto compileContext = arg(arguments, 1);
    const auto inInput = invoke(nodeX, "getChildByName")({JSValue("in")});
    const auto matrixType = (inInput.toBoolean() ? inInput.get("type") : JSValue(nullptr));
    const auto isMatrixType = orElse(JSValue(matrixType.strictEquals(JSValue("matrix33"))), [&] {
        return JSValue(matrixType.strictEquals(JSValue("matrix44")));
    });
    if (((inInput.toBoolean() && inInput.get("isConst").toBoolean()) && isMatrixType.toBoolean())) {
        const auto size = (matrixType.strictEquals(JSValue("matrix33")) ? JSValue(3) : JSValue(4));
        const auto identityValues =
            (size.strictEquals(JSValue(3)) ? compileContext.get("IDENTITY_MAT3_VALUES")
                                           : compileContext.get("IDENTITY_MAT4_VALUES"));
        const auto matrixValues = invoke(inInput, "getVector")({});
        const auto invertedValues =
            invoke(compileContext, "invertConstantMatrixValues")({matrixValues, size});
        if (invertedValues.strictEquals(JSValue(nullptr))) {
            invoke(nodeX.get("materialX").get("log"), "add")(
                {nativeMaterialXLogCodes().get("INVALID_VALUE"),
                 JSValue(
                     std::string("Matrix input for \"") +
                     orElse(nodeX.get("name"), [&] { return nodeX.get("element"); }).toString() +
                     "\" is singular; using identity fallback."),
                 nodeX.get("name")});
            return (size.strictEquals(JSValue(3)) ? scope("mat3", spread(identityValues))
                                                  : scope("mat4", spread(identityValues)));
        }
        return (size.strictEquals(JSValue(3)) ? scope("mat3", spread(invertedValues))
                                              : scope("mat4", spread(invertedValues)));
    }
    const auto inNode = invoke(nodeX, "getNodeByName")({JSValue("in")});
    if (isMatrixType.toBoolean()) {
        return (matrixType.strictEquals(JSValue("matrix33"))
                    ? compileInvertMatrix3Node(scope, {inNode})
                    : compileInvertMatrix4Node(scope, {inNode}));
    }
    return inNode;
}

JSValue getSwitchBranchNode(const Scope&, const Args& args) {
    return invoke(arg(args, 0), "getNodeByName")({"in" + arg(args, 1).toString()});
}

JSValue compileHexTiledNormalMapNode(const Scope& scope, const Args& args) {
    const auto node = arg(args, 0), context = arg(args, 1), sample = arg(args, 2);
    const auto entry = context.get("nodeLibrary").get("normalmap");
    const auto strength = invoke(node, "getNodeByName")({"strength"});
    if (!entry.toBoolean() || !entry.get("nodeFunc").isCallable())
        return scope("normalMap", {scope("vec4", {sample, 1}), strength});
    const auto params = entry.get("params");
    auto fill = JSValue::function(
        +[](const JSValue&, const Args& a, const Args& c) -> JSValue {
            const auto key = arg(a, 0);
            if (key.strictEquals("in"))
                return c[1];
            if (key.strictEquals("scale"))
                return c[2];
            return invoke(c[0], "getNodeByName")({key});
        },
        {node, sample, strength}, "", 1);
    auto inputs = invoke(params, "map")({fill});
    for (unsigned i = 0; i < entry.get("params").get("length").toNumber(); ++i) {
        if (!inputs.get(i).isUndefined() && !inputs.get(i).isNull())
            continue;
        const auto key = entry.get("params").get(i);
        JSValue fallback;
        if (entry.get("defaults").toBoolean())
            fallback = entry.get("defaults").get(key);
        inputs.set(i, fallback.isUndefined()  ? scope("float", {0})
                      : fallback.isCallable() ? fallback.call()
                                              : scope("float", {fallback}));
    }
    return invoke(entry, "nodeFunc")(spread(inputs));
}

JSValue compileInvertMatrix4Node(const Scope& scope, const Args& args) {
    const auto matrix = arg(args, 0);
    JSValue entries[4][4], cofactors[4][4];
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col)
            entries[row][col] = getMatrixElement(scope, {matrix, row, col});
    for (unsigned row = 0; row < 4; ++row)
        for (unsigned col = 0; col < 4; ++col) {
            Args minorEntries;
            for (unsigned r = 0; r < 4; ++r)
                if (r != row)
                    for (unsigned c = 0; c < 4; ++c)
                        if (c != col)
                            minorEntries.push_back(entries[r][c]);
            const auto minor = determinant3(scope, minorEntries);
            cofactors[row][col] = (row + col) % 2 == 0 ? minor : scope("mul", {minor, -1});
        }
    const auto product = [&](unsigned i) { return scope("mul", {entries[0][i], cofactors[0][i]}); };
    const auto determinant = scope(
        "add", {scope("add", {product(0), product(1)}), scope("add", {product(2), product(3)})});
    Args values;
    for (unsigned col = 0; col < 4; ++col)
        for (unsigned row = 0; row < 4; ++row)
            values.push_back(scope("div", {cofactors[col][row], determinant}));
    return scope("mat4", values);
}

using Handler = JSValue (*)(const Scope&, const Args&);
template <Handler Body>
JSValue handler(const JSValue& bindings, unsigned arity, const char* source,
                const char* name = "") {
    auto value = JSValue::function(
        +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            return Body({c[0]}, args);
        },
        {bindings}, name, arity);
    value.setFunctionSourceText(source);
    return value;
}

JSValue lexicalBindings() {
    static thread_local JSWeakValue cached;
    if (const auto bindings = cached.lock(); bindings && bindings->isObject())
        return *bindings;
    auto bindings = JSValue::object(nullptr);

    own(bindings, "element", nativeTSLBaseBinding("element"));
    own(bindings, "float", nativeTSLBaseBinding("float"));
    own(bindings, "int", nativeTSLBaseBinding("int"));
    own(bindings, "mat3", nativeTSLBaseBinding("mat3"));
    own(bindings, "mat4", nativeTSLBaseBinding("mat4"));
    own(bindings, "mul", nativeTSLBaseBinding("mul"));
    own(bindings, "normalMap", nativeNormalMapNodeBinding("normalMap"));
    own(bindings, "texture", nativeTextureNodeBinding("texture"));
    own(bindings, "vec2", nativeTSLBaseBinding("vec2"));
    own(bindings, "vec3", nativeTSLBaseBinding("vec3"));
    own(bindings, "vec4", nativeTSLBaseBinding("vec4"));
    own(bindings, "vertexColor", nativeVertexColorNodeBinding("vertexColor"));
    own(bindings, "positionLocal", nativePositionBinding("positionLocal"));
    own(bindings, "positionWorld", nativePositionBinding("positionWorld"));
    own(bindings, "normalLocal", nativeNormalBinding("normalLocal"));
    own(bindings, "normalWorld", nativeNormalBinding("normalWorld"));
    own(bindings, "tangentLocal", nativeTangentBinding("tangentLocal"));
    own(bindings, "tangentWorld", nativeTangentBinding("tangentWorld"));
    own(bindings, "bitangentLocal", nativeBitangentBinding("bitangentLocal"));
    own(bindings, "bitangentWorld", nativeBitangentBinding("bitangentWorld"));
    own(bindings, "clamp", nativeTSLBaseBinding("clamp"));
    own(bindings, "add", nativeTSLBaseBinding("add"));
    own(bindings, "abs", nativeTSLBaseBinding("abs"));
    own(bindings, "min", nativeTSLBaseBinding("min"));
    own(bindings, "sub", nativeTSLBaseBinding("sub"));
    own(bindings, "floor", nativeTSLBaseBinding("floor"));
    own(bindings, "mix", nativeTSLBaseBinding("mix"));
    own(bindings, "dot", nativeTSLBaseBinding("dot"));
    own(bindings, "div", nativeTSLBaseBinding("div"));
    own(bindings, "max", nativeTSLBaseBinding("max"));
    own(bindings, "normalize", nativeTSLBaseBinding("normalize"));
    own(bindings, "mx_atan2", nativeMaterialXNodesBinding("mx_atan2"));
    own(bindings, "pow", nativeTSLBaseBinding("pow"));
    own(bindings, "sqrt", nativeTSLBaseBinding("sqrt"));
    own(bindings, "sign", nativeTSLBaseBinding("sign"));

    own(bindings, "compileTransformMatrixNode",
        handler<compileTransformMatrixNode>(
            bindings, 1,
            "( nodeX ) => {\r\n\r\n\tconst inputType = nodeX.getNodeDefInputType( 'in' "
            ");\r\n\tconst matrixType = nodeX.getNodeDefInputType( 'mat' );\r\n\tconst inNode = "
            "nodeX.getNodeByName( 'in' );\r\n\tconst matrixNode = nodeX.getNodeByName( 'mat' "
            ");\r\n\r\n\tif ( inputType === 'vector2' ) {\r\n\r\n\t\tconst transformed = mul( "
            "matrixNode, vec3( element( inNode, 0 ), element( inNode, 1 ), 1 ) );\r\n\t\treturn "
            "vec2( element( transformed, 0 ), element( transformed, 1 ) );\r\n\r\n\t}\r\n\r\n\tif "
            "( inputType === 'vector3' && matrixType === 'matrix33' ) {\r\n\r\n\t\treturn mul( "
            "matrixNode, vec3( element( inNode, 0 ), element( inNode, 1 ), element( inNode, 2 ) ) "
            ");\r\n\r\n\t}\r\n\r\n\tif ( inputType === 'vector3' ) {\r\n\r\n\t\tconst transformed "
            "= mul( matrixNode, vec4( element( inNode, 0 ), element( inNode, 1 ), element( inNode, "
            "2 ), 1 ) );\r\n\t\treturn vec3( element( transformed, 0 ), element( transformed, 1 ), "
            "element( transformed, 2 ) );\r\n\r\n\t}\r\n\r\n\treturn mul( matrixNode, vec4( "
            "element( inNode, 0 ), element( inNode, 1 ), element( inNode, 2 ), element( inNode, 3 "
            ") ) );\r\n\r\n}",
            "compileTransformMatrixNode"));
    bindings.retainForHeapLifetime();
    cached = JSWeakValue(bindings);
    return bindings;
}
} // namespace
JSValue createMaterialXCompileRegistry() {
    const Scope scope{lexicalBindings()};
    auto map = JSMap().object();
    const auto registerHandler = [&](std::initializer_list<const char*> keys, const JSValue& fn) {
        for (const auto* key : keys)
            invoke(map, "set")({key, fn});
    };

    registerHandler({"convert"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileConvertNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileConvertNode( nodeX )"));
    registerHandler({"constant"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileConstantNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileConstantNode( nodeX )"));
    registerHandler(
        {"artistic_ior"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            const auto out = arg(arguments, 1);
            return compileArtisticIorNode(scope, {nodeX, out});
        }>(scope.bindings, 2, "( nodeX, out ) => compileArtisticIorNode( nodeX, out )"));
    registerHandler({"clamp"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileClampNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileClampNode( nodeX )"));
    registerHandler({"normalize"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileNormalizeNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileNormalizeNode( nodeX )"));
    registerHandler({"range"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileRangeNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileRangeNode( nodeX )"));
    registerHandler({"remap"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileRemapNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileRemapNode( nodeX )"));
    registerHandler(
        {"position"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            return compileSpaceInputNode(
                scope, {nodeX, scope.get("positionLocal"), scope.get("positionWorld")});
        }>(scope.bindings, 1,
                      "( nodeX ) => compileSpaceInputNode( nodeX, positionLocal, positionWorld )"));
    registerHandler(
        {"normal"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            return compileNormalizedSpaceInputNode(
                scope, {nodeX, scope.get("normalLocal"), scope.get("normalWorld")});
        }>(scope.bindings, 1,
           "( nodeX ) => compileNormalizedSpaceInputNode( nodeX, normalLocal, normalWorld )"));
    registerHandler(
        {"tangent"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            return compileNormalizedSpaceInputNode(
                scope, {nodeX, scope.get("tangentLocal"), scope.get("tangentWorld")});
        }>(scope.bindings, 1,
           "( nodeX ) => compileNormalizedSpaceInputNode( nodeX, tangentLocal, tangentWorld )"));
    registerHandler(
        {"bitangent"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            return compileNormalizedSpaceInputNode(
                scope, {nodeX, scope.get("bitangentLocal"), scope.get("bitangentWorld")});
        }>(scope.bindings, 1,
                       "( nodeX ) => compileNormalizedSpaceInputNode( nodeX, bitangentLocal, "
                       "bitangentWorld )"));
    registerHandler(
        {"texcoord"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            const auto out = arg(arguments, 1);
            const auto compileContext = arg(arguments, 2);
            return compileTexcoordNode(scope, {nodeX, compileContext});
        }>(scope.bindings, 3,
           "( nodeX, out, compileContext ) => compileTexcoordNode( nodeX, compileContext )"));
    registerHandler({"geomcolor"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileGeomColorNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileGeomColorNode( nodeX )"));
    registerHandler(
        {"tiledimage"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            const auto out = arg(arguments, 1);
            const auto compileContext = arg(arguments, 2);
            return compileTiledImageNode(scope, {nodeX, compileContext});
        }>(scope.bindings, 3,
           "( nodeX, out, compileContext ) => compileTiledImageNode( nodeX, compileContext )"));
    registerHandler(
        {"image"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            const auto out = arg(arguments, 1);
            const auto compileContext = arg(arguments, 2);
            return compileImageLikeNode(scope, {nodeX, compileContext});
        }>(scope.bindings, 3,
           "( nodeX, out, compileContext ) => compileImageLikeNode( nodeX, compileContext )"));
    registerHandler({"hextiledimage", "hextilednormalmap"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        const auto out = arg(arguments, 1);
                        const auto compileContext = arg(arguments, 2);
                        return compileHexTiledTextureNode(
                            scope, {nodeX, compileContext, nodeX.get("element")});
                    }>(scope.bindings, 3,
                       "( nodeX, out, compileContext ) =>\r\n\t\tcompileHexTiledTextureNode( "
                       "nodeX, compileContext, nodeX.element )"));
    registerHandler({"gltf_image", "gltf_normalmap"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        const auto out = arg(arguments, 1);
                        const auto compileContext = arg(arguments, 2);
                        return compileGltfTextureNode(
                            scope, {nodeX, compileContext, nodeX.get("element")});
                    }>(scope.bindings, 3,
                       "( nodeX, out, compileContext ) =>\r\n\t\tcompileGltfTextureNode( nodeX, "
                       "compileContext, nodeX.element )"));
    registerHandler({"gltf_colorimage"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        const auto out = arg(arguments, 1);
                        const auto compileContext = arg(arguments, 2);
                        return compileGltfColorImageNode(scope, {nodeX, out, compileContext});
                    }>(scope.bindings, 3,
                       "( nodeX, out, compileContext ) => compileGltfColorImageNode( nodeX, out, "
                       "compileContext )"));
    registerHandler({"gltf_anisotropy_image"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        const auto out = arg(arguments, 1);
                        const auto compileContext = arg(arguments, 2);
                        return compileGltfAnisotropyImageNode(scope, {nodeX, out, compileContext});
                    }>(scope.bindings, 3,
                       "( nodeX, out, compileContext ) =>\r\n\t\tcompileGltfAnisotropyImageNode( "
                       "nodeX, out, compileContext )"));
    registerHandler({"gltf_iridescence_thickness"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        const auto out = arg(arguments, 1);
                        const auto compileContext = arg(arguments, 2);
                        return compileGltfIridescenceThicknessNode(scope, {nodeX, compileContext});
                    }>(scope.bindings, 3,
                       "( nodeX, out, compileContext ) "
                       "=>\r\n\t\tcompileGltfIridescenceThicknessNode( nodeX, compileContext )"));
    registerHandler({"switch"}, handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileSwitchNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileSwitchNode( nodeX )"));
    registerHandler({"transformmatrix"}, scope.get("compileTransformMatrixNode"));
    registerHandler({"creatematrix"},
                    handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
                        const auto nodeX = arg(arguments, 0);
                        return compileCreateMatrixNode(scope, {nodeX});
                    }>(scope.bindings, 1, "( nodeX ) => compileCreateMatrixNode( nodeX )"));
    registerHandler(
        {"invertmatrix"},
        handler<+[](const Scope& scope, const Args& arguments) -> JSValue {
            const auto nodeX = arg(arguments, 0);
            const auto out = arg(arguments, 1);
            const auto compileContext = arg(arguments, 2);
            return compileInvertMatrixNode(scope, {nodeX, compileContext});
        }>(scope.bindings, 3,
           "( nodeX, out, compileContext ) => compileInvertMatrixNode( nodeX, compileContext )"));

    return map;
}

JSValue compileNodeFromRegistry(const JSValue& nodeX, const JSValue& out, const JSValue& context) {
    const Scope scope{lexicalBindings()};
    const auto registered = invoke(context.get("compileRegistry"), "get")({nodeX.get("element")});
    if (registered.toBoolean())
        return registered.call({}, {nodeX, out, context});
    const auto booleanConditional = compileBooleanConditionalNode(scope, {nodeX});
    if (booleanConditional.toBoolean())
        return booleanConditional;
    const auto entry = context.get("nodeLibrary").get(nodeX.get("element"));
    if (!entry.toBoolean())
        return {};
    auto args = invoke(nodeX, "getNodesByNames")(spread(entry.get("params")));
    for (unsigned i = 0; i < entry.get("params").get("length").toNumber(); ++i) {
        if (!args.get(i).isUndefined() && !args.get(i).isNull())
            continue;
        const auto add = invoke(nodeX.get("materialX").get("log"), "add");
        const auto code = nativeMaterialXLogCodes().get("INVALID_VALUE");
        auto message =
            "Missing input \"" + entry.get("params").get(i).toString() + "\" for node \"";
        message += orElse(nodeX.get("name"), [&] { return nodeX.get("element"); }).toString();
        message += "\" (" + nodeX.get("element").toString() +
                   ") and no nodedef default. Using fallback 0.";
        add({code, message, nodeX.get("name")});
        args.set(i, scope("float", {0}));
    }
    const auto usesNode = entry.get("usesNode").toBoolean();
    const auto func = invoke(entry, "nodeFunc");
    auto values = spread(args);
    if (usesNode)
        values.push_back(nodeX);
    return func(values);
}
} // namespace MaterialXCompileRegistry
