#include "loaders/materialx/MaterialXSurfaceMappings.h"
#include "constants.h"
#include "core/JSMap.h"
#include "core/JSSet.h"
#include "loaders/materialx/MaterialXLog.h"
#include "nodes/accessors/Bitangent.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Tangent.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include <cmath>

namespace MaterialXSurfaceMappings {
namespace {
using namespace TSLFunctionRuntime;

JSValue tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}

JSValue toView(const JSValue& value) {
    return nativeNormalBinding("transformNormalToView").call({}, {value});
}

bool hasNodeValue(const JSValue& value) {
    return !value.isUndefined() && !value.isNull();
}

JSValue getConstNumber(const JSValue& node) {
    if (node.type() == JSValue::Type::Number)
        return node;
    if (!node.isObject() || node.isCallable())
        return nullptr;
    JSSet visited;
    for (auto cursor = node; cursor.isObject() && !cursor.isCallable();
         cursor = cursor.get("node")) {
        if (visited.has(cursor))
            break;
        visited.add(cursor);
        if (cursor.get("value").type() == JSValue::Type::Number)
            return cursor.get("value");
        if (cursor.get("value").toBoolean() && cursor.get("value").get("isColor").toBoolean() &&
            cursor.get("value").get("r").strictEquals(cursor.get("value").get("g")) &&
            cursor.get("value").get("g").strictEquals(cursor.get("value").get("b")))
            return cursor.get("value").get("r");
    }
    return nullptr;
}

bool near(const JSValue& node, double target = 0) {
    const auto value = getConstNumber(node);
    return !value.isNull() && std::abs(value.toNumber() - target) <= 1e-6;
}

bool meaningful(const JSValue& node, double target = 0) {
    return hasNodeValue(node) && !near(node, target);
}

void setAnisotropy(JSValue material, const JSValue& strength, const JSValue& rotation) {
    if ((!hasNodeValue(strength) && !hasNodeValue(rotation)) || (near(strength) && near(rotation)))
        return;
    const auto s = hasNodeValue(strength) ? strength : tsl("float", {0});
    const auto r = hasNodeValue(rotation) ? rotation : tsl("float", {0});
    material.set("anisotropyNode",
                 invoke(tsl("vec2", {tsl("cos", {r}), tsl("sin", {r})}), "mul")({s}));
    material.set("anisotropyRotationNode", r);
}

void setTransmissionFlags(JSValue material, const JSValue& transmission, const JSValue& opacity,
                          bool allowTransparency = true) {
    if (allowTransparency && meaningful(opacity, 1))
        material.set("transparent", true);
    if (meaningful(transmission)) {
        material.set("side", DoubleSide);
        material.set("transparent", true);
    }
}

void warnIgnored(const JSValue& authored, const char* inputsSet, const JSValue& log,
                 const char* category, const JSValue& name) {
    const auto mapped = module().get(inputsSet);
    for (const auto& key : authored.toObject().keys()) {
        if (invoke(mapped, "has")({key}).strictEquals(false)) {
            invoke(log, "add")({nativeMaterialXLogCodes().get("IGNORED_SURFACE_INPUT"),
                                std::string(category) + " input \"" + key +
                                    "\" is currently ignored in MaterialX translation.",
                                name});
        }
    }
}
} // namespace

JSValue applyStandardSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                             const JSValue& nodeName, const JSValue& authored) {
    const auto coat = meaningful(inputs.get("coat"));
    const auto sheen = meaningful(inputs.get("sheen"));
    const auto transmission = meaningful(inputs.get("transmission"));
    const auto thinFilm = meaningful(inputs.get("thin_film_thickness"));
    auto color = tsl("mul", {inputs.get("base"), inputs.get("base_color")});
    if (coat)
        color = tsl("mul", {color, inputs.get("coat_color")});
    if (transmission)
        color = tsl("mix", {color, inputs.get("transmission_color"), inputs.get("transmission")});
    const auto opacity = tsl("element", {inputs.get("opacity"), 0});
    material.set("colorNode", color);
    material.set("roughnessNode", inputs.get("specular_roughness"));
    material.set("specularColorNode", inputs.get("specular_color"));
    if (meaningful(opacity, 1))
        material.set("opacityNode", opacity);
    if (meaningful(inputs.get("metalness")))
        material.set("metalnessNode", inputs.get("metalness"));
    if (meaningful(inputs.get("specular"), 1))
        material.set("specularIntensityNode", inputs.get("specular"));
    if (meaningful(inputs.get("specular_IOR"), 1.5))
        material.set("iorNode", inputs.get("specular_IOR"));
    const auto strength = inputs.get("specular_anisotropy");
    setAnisotropy(material, strength, inputs.get("specular_rotation"));
    if (transmission) {
        material.set("transmissionNode", inputs.get("transmission"));
        material.set("transmissionColorNode", inputs.get("transmission_color"));
        if (meaningful(inputs.get("transmission_depth")))
            material.set("thicknessNode", inputs.get("transmission_depth"));
        else
            material.set("thickness", 1);
    }
    if (thinFilm) {
        material.set("iridescenceNode", tsl("float", {1}));
        material.set("iridescenceThicknessNode", inputs.get("thin_film_thickness"));
        material.set(
            "iridescenceIORNode",
            tsl("clamp", {inputs.get("thin_film_IOR"), tsl("float", {1}), tsl("float", {2.333})}));
    }
    if (sheen) {
        material.set("sheenNode", tsl("mul", {inputs.get("sheen"), inputs.get("sheen_color")}));
        material.set("sheenRoughnessNode", inputs.get("sheen_roughness"));
    }
    if (coat) {
        material.set("clearcoatNode", inputs.get("coat"));
        material.set("clearcoatRoughnessNode", inputs.get("coat_roughness"));
        if (hasNodeValue(inputs.get("coat_normal")))
            material.set("clearcoatNormalNode", toView(inputs.get("coat_normal")));
    }
    if (hasNodeValue(inputs.get("normal")))
        material.set("normalNode", toView(inputs.get("normal")));
    if (!near(inputs.get("emission")))
        material.set("emissiveNode",
                     tsl("mul", {inputs.get("emission"), inputs.get("emission_color")}));
    setTransmissionFlags(material, inputs.get("transmission"), opacity);
    warnIgnored(authored, "mappedStandardSurfaceInputs", log, "standard_surface", nodeName);
    return {};
}

JSValue applyGltfPbrSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                            const JSValue& nodeName, const JSValue& authored) {
    const auto literal = getConstNumber(inputs.get("alpha_mode"));
    double mode = 2;
    if (!literal.isNull()) {
        const double x = literal.toNumber(), lower = std::floor(x);
        mode = x - lower >= 0.5 ? lower + 1 : lower;
    }
    const auto opacity = mode == 0 ? tsl("float", {1}) : inputs.get("alpha");
    const bool authoredTint = hasNodeValue(authored.get("attenuation_color"));
    const bool transmission = meaningful(inputs.get("transmission"));
    const bool coat = meaningful(inputs.get("clearcoat"));
    const bool sheen =
        meaningful(inputs.get("sheen_color")) || meaningful(inputs.get("sheen_roughness"));
    const bool iridescence = meaningful(inputs.get("iridescence"));
    material.set("colorNode", inputs.get("base_color"));
    material.set("roughnessNode", inputs.get("roughness"));
    material.set("metalnessNode", inputs.get("metallic"));
    material.set("specularColorNode", inputs.get("specular_color"));
    material.set("attenuationColorNode", inputs.get("attenuation_color"));
    const auto distance = inputs.get("attenuation_distance");
    material.set("attenuationDistanceNode", hasNodeValue(distance) ? distance
                                            : authoredTint         ? tsl("float", {1})
                                                                   : JSValue{});
    if (meaningful(inputs.get("occlusion"), 1))
        material.set("aoNode", inputs.get("occlusion"));
    if (meaningful(inputs.get("specular"), 1))
        material.set("specularIntensityNode", inputs.get("specular"));
    if (meaningful(inputs.get("ior"), 1.5))
        material.set("iorNode", inputs.get("ior"));
    if (meaningful(opacity, 1))
        material.set("opacityNode", opacity);
    if (mode == 1) {
        material.set("alphaTestNode", inputs.get("alpha_cutoff"));
        const auto cutoff = getConstNumber(inputs.get("alpha_cutoff"));
        if (!cutoff.isNull())
            material.set("alphaTest", cutoff);
    }
    if (transmission)
        material.set("transmissionNode", inputs.get("transmission"));
    if (coat) {
        material.set("clearcoatNode", inputs.get("clearcoat"));
        material.set("clearcoatRoughnessNode", inputs.get("clearcoat_roughness"));
        if (hasNodeValue(inputs.get("clearcoat_normal")))
            material.set("clearcoatNormalNode", toView(inputs.get("clearcoat_normal")));
    }
    if (sheen) {
        material.set("sheenNode", inputs.get("sheen_color"));
        material.set("sheenRoughnessNode", inputs.get("sheen_roughness"));
    }
    if (iridescence) {
        material.set("iridescenceNode", inputs.get("iridescence"));
        material.set("iridescenceIORNode", inputs.get("iridescence_ior"));
        material.set("iridescenceThicknessNode", inputs.get("iridescence_thickness"));
    }
    if (meaningful(inputs.get("thickness")))
        material.set("thicknessNode", inputs.get("thickness"));
    else if (transmission)
        material.set("thickness", 1);
    if (meaningful(inputs.get("dispersion")))
        material.set("dispersionNode", inputs.get("dispersion"));
    const auto strength = inputs.get("anisotropy_strength");
    setAnisotropy(material, strength, inputs.get("anisotropy_rotation"));
    if (hasNodeValue(inputs.get("normal")))
        material.set("normalNode", toView(inputs.get("normal")));
    if (!near(inputs.get("emissive")))
        material.set("emissiveNode",
                     tsl("mul", {inputs.get("emissive"), inputs.get("emissive_strength")}));
    setTransmissionFlags(material, inputs.get("transmission"), opacity, mode == 2);
    warnIgnored(authored, "mappedGltfPbrInputs", log, "gltf_pbr", nodeName);
    return {};
}

JSValue applyOpenPbrSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                            const JSValue& nodeName, const JSValue& authored) {
    const bool coat = meaningful(inputs.get("coat_weight"));
    const bool fuzz = meaningful(inputs.get("fuzz_weight"));
    const bool transmission = meaningful(inputs.get("transmission_weight"));
    const bool thinFilm = meaningful(inputs.get("thin_film_weight"));
    material.set("colorNode", tsl("mul", {inputs.get("base_weight"), inputs.get("base_color")}));
    material.set("roughnessNode", inputs.get("specular_roughness"));
    material.set("specularColorNode", inputs.get("specular_color"));
    if (meaningful(inputs.get("base_metalness")))
        material.set("metalnessNode", inputs.get("base_metalness"));
    if (meaningful(inputs.get("specular_weight"), 1))
        material.set("specularIntensityNode", inputs.get("specular_weight"));
    if (meaningful(inputs.get("specular_ior"), 1.5))
        material.set("iorNode", inputs.get("specular_ior"));
    const auto strength = inputs.get("specular_roughness_anisotropy");
    setAnisotropy(material, strength, tsl("float", {0}));
    if (coat) {
        const auto difference = invoke(inputs.get("coat_ior"), "sub")({tsl("float", {1})});
        const auto coatF0 =
            invoke(difference, "div")({invoke(inputs.get("coat_ior"), "add")({tsl("float", {1})})});
        const auto normalized =
            invoke(invoke(coatF0, "mul")({coatF0}), "div")({tsl("float", {0.04})});
        material.set("clearcoatNode",
                     tsl("clamp", {invoke(inputs.get("coat_weight"), "mul")({normalized}),
                                   tsl("float", {0}), tsl("float", {1})}));
        material.set("clearcoatRoughnessNode", inputs.get("coat_roughness"));
        if (hasNodeValue(inputs.get("geometry_coat_normal")))
            material.set("clearcoatNormalNode", toView(inputs.get("geometry_coat_normal")));
    }
    if (fuzz) {
        material.set("sheenNode",
                     tsl("mul", {inputs.get("fuzz_weight"), inputs.get("fuzz_color")}));
        material.set("sheenRoughnessNode",
                     tsl("pow", {inputs.get("fuzz_roughness"), tsl("float", {1.5})}));
    }
    if (transmission) {
        material.set("transmissionNode", inputs.get("transmission_weight"));
        material.set("attenuationColorNode", inputs.get("transmission_color"));
        if (meaningful(inputs.get("transmission_depth"))) {
            material.set("thicknessNode",
                         hasNodeValue(inputs.get("geometry_thin_walled"))
                             ? invoke(inputs.get("geometry_thin_walled"), "select")(
                                   {tsl("float", {0}), inputs.get("transmission_depth")})
                             : inputs.get("transmission_depth"));
            material.set("attenuationDistanceNode", inputs.get("transmission_depth"));
        } else
            material.set("thickness", 1);
        if (meaningful(inputs.get("transmission_dispersion_scale"))) {
            const auto scaled =
                invoke(inputs.get("transmission_dispersion_scale"), "mul")({tsl("float", {20})});
            material.set(
                "dispersionNode",
                invoke(scaled, "div")({inputs.get("transmission_dispersion_abbe_number")}));
        }
    }
    if (meaningful(inputs.get("geometry_opacity"), 1))
        material.set("opacityNode", inputs.get("geometry_opacity"));
    if (hasNodeValue(inputs.get("geometry_normal")))
        material.set("normalNode", toView(inputs.get("geometry_normal")));
    if (thinFilm) {
        material.set("iridescenceNode", inputs.get("thin_film_weight"));
        material.set("iridescenceThicknessNode",
                     invoke(inputs.get("thin_film_thickness"), "mul")({tsl("float", {1000})}));
        material.set("iridescenceIORNode", inputs.get("thin_film_ior"));
    }
    if (!near(inputs.get("emission_luminance")))
        material.set("emissiveNode",
                     tsl("mul", {inputs.get("emission_color"), inputs.get("emission_luminance")}));
    if (meaningful(inputs.get("geometry_opacity"), 1))
        material.set("transparent", true);
    if (transmission)
        material.set("transparent", true);
    const auto weight = inputs.get("transmission_weight");
    setTransmissionFlags(material, weight, inputs.get("geometry_opacity"));
    warnIgnored(authored, "mappedOpenPbrInputs", log, "open_pbr_surface", nodeName);
    return {};
}

JSValue applyDisplacement(JSValue material, const JSValue& inputs, const JSValue& log,
                          const JSValue& nodeName, const JSValue& authored,
                          const JSValue& inputTypes) {
    const auto types = inputTypes.isUndefined() ? JSValue::object() : inputTypes;
    const auto displacement = inputs.get("displacement");
    if (!hasNodeValue(displacement) || near(displacement))
        return {};
    const auto scale = hasNodeValue(inputs.get("scale")) ? inputs.get("scale") : tsl("float", {1});
    JSValue offset;
    if (types.get("displacement").strictEquals("vector3")) {
        const auto vector = invoke(tsl("vec3", {displacement}), "mul")({scale});
        auto body = JSValue::function(
            +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                const auto& vector = captures[0];
                const auto geometry = arg(args, 0).get("geometry");
                if (invoke(geometry, "hasAttribute")({"tangent"}).toBoolean()) {
                    auto tangent =
                        invoke(nativeTangentBinding("tangentLocal"), "mul")({vector.get("x")});
                    auto xy = invoke(tangent, "add")({invoke(
                        nativeBitangentBinding("bitangentLocal"), "mul")({vector.get("y")})});
                    return invoke(xy, "add")(
                        {invoke(nativeNormalBinding("normalLocal"), "mul")({vector.get("z")})});
                }
                return invoke(invoke(nativeNormalBinding("normalLocal"), "normalize")(),
                              "mul")({vector.get("z")});
            },
            {vector}, "", 1);
        body.setFunctionSourceText(R"MXS(( builder ) => {

			if ( builder.geometry.hasAttribute( 'tangent' ) ) {

				return tangentLocal.mul( vector.x ).add( bitangentLocal.mul( vector.y ) ).add( normalLocal.mul( vector.z ) );

			}

			return normalLocal.normalize().mul( vector.z );

		})MXS");
        offset = tsl("Fn", {body}).call();
    } else {
        const auto normal = invoke(nativeNormalBinding("normalLocal"), "normalize")();
        offset = invoke(normal, "mul")({invoke(tsl("float", {displacement}), "mul")({scale})});
    }
    material.set("positionNode", invoke(nativePositionBinding("positionLocal"), "add")({offset}));
    return {};
}

JSValue getSurfaceMapper(const JSValue& category) {
    return invoke(module().get("surfaceMapperRegistry"), "get")({category});
}

JSValue getSupportedSurfaceCategories() {
    auto iterator = getJSIterator(invoke(module().get("surfaceMapperRegistry"), "keys")());
    auto result = JSValue::array();
    while (const auto key = stepJSIterator(iterator))
        own(result, std::to_string(result.length()).c_str(), *key);
    return result;
}

JSValue module() {
    static thread_local JSWeakValue cached;
    if (const auto m = cached.lock(); m && m->isObject())
        return *m;
    static thread_local bool initializing = false;
    JSModuleInitializationScope initialization(initializing, "MaterialXSurfaceMappings");
    auto mod = JSValue::object(nullptr);
    const auto addExport = [&](const char* name, const JSValue& value) {
        JSPropertyDescriptor property;
        property.value = value;
        property.enumerable = true;
        mod.defineProperty(name, property);
    };
    const auto addSet = [&](const char* name, std::initializer_list<const char*> values) {
        JSSet set;
        for (const auto* value : values)
            set.add(value);
        addExport(name, set.object());
    };
    addSet("mappedStandardSurfaceInputs", {"base",
                                           "base_color",
                                           "specular_roughness",
                                           "metalness",
                                           "specular",
                                           "specular_color",
                                           "specular_anisotropy",
                                           "specular_rotation",
                                           "transmission",
                                           "transmission_color",
                                           "transmission_depth",
                                           "thin_film_thickness",
                                           "thin_film_IOR",
                                           "sheen",
                                           "sheen_color",
                                           "sheen_roughness",
                                           "coat",
                                           "coat_color",
                                           "coat_roughness",
                                           "coat_normal",
                                           "normal",
                                           "opacity",
                                           "specular_IOR",
                                           "emission",
                                           "emission_color"});
    addSet("mappedGltfPbrInputs", {"base_color",
                                   "occlusion",
                                   "roughness",
                                   "metallic",
                                   "normal",
                                   "transmission",
                                   "specular",
                                   "specular_color",
                                   "ior",
                                   "alpha",
                                   "alpha_mode",
                                   "alpha_cutoff",
                                   "iridescence",
                                   "iridescence_ior",
                                   "iridescence_thickness",
                                   "sheen_color",
                                   "sheen_roughness",
                                   "clearcoat",
                                   "clearcoat_roughness",
                                   "clearcoat_normal",
                                   "emissive",
                                   "emissive_strength",
                                   "attenuation_distance",
                                   "attenuation_color",
                                   "thickness",
                                   "dispersion",
                                   "anisotropy_strength",
                                   "anisotropy_rotation"});
    addSet("mappedOpenPbrInputs", {"base_weight",
                                   "base_color",
                                   "specular_weight",
                                   "specular_color",
                                   "specular_roughness",
                                   "base_metalness",
                                   "specular_roughness_anisotropy",
                                   "specular_ior",
                                   "coat_weight",
                                   "coat_ior",
                                   "coat_color",
                                   "coat_roughness",
                                   "geometry_coat_normal",
                                   "fuzz_weight",
                                   "fuzz_color",
                                   "fuzz_roughness",
                                   "transmission_weight",
                                   "transmission_color",
                                   "transmission_depth",
                                   "transmission_dispersion_scale",
                                   "transmission_dispersion_abbe_number",
                                   "geometry_normal",
                                   "geometry_opacity",
                                   "geometry_thin_walled",
                                   "thin_film_weight",
                                   "thin_film_thickness",
                                   "thin_film_ior",
                                   "emission_color",
                                   "emission_luminance"});
    const auto addFunction = [&](const char* name, unsigned arity, const char* source,
                                 JSValue::NativeFunction body) {
        auto function =
            JSValue::constructor(body, {}, name, arity, JSValue::ConstructorKind::Callable);
        function.setFunctionSourceText(source);
        addExport(name, function);
    };
    addFunction(
        "applyStandardSurface", 5,
        R"MXS(function applyStandardSurface( material, inputs, log, nodeName, authored ) {

	const coatEnabled = isEnabledWeightNode( inputs.coat );
	const sheenEnabled = isEnabledWeightNode( inputs.sheen );
	const transmissionEnabled = isEnabledWeightNode( inputs.transmission );
	const thinFilmEnabled = isEnabledWeightNode( inputs.thin_film_thickness );

	let colorNode = mul( inputs.base, inputs.base_color );
	if ( coatEnabled ) colorNode = mul( colorNode, inputs.coat_color );

	if ( transmissionEnabled ) {

		// Suppress diffuse/base tint as transmission ramps up.
		colorNode = mix( colorNode, inputs.transmission_color, inputs.transmission );

	}

	const opacityNode = element( inputs.opacity, 0 );

	material.colorNode = colorNode;
	material.roughnessNode = inputs.specular_roughness;
	material.specularColorNode = inputs.specular_color;

	if ( isMeaningfulNode( opacityNode, 1 ) ) material.opacityNode = opacityNode;
	if ( isMeaningfulNode( inputs.metalness ) ) material.metalnessNode = inputs.metalness;
	if ( isMeaningfulNode( inputs.specular, 1 ) ) material.specularIntensityNode = inputs.specular;
	if ( isMeaningfulNode( inputs.specular_IOR, 1.5 ) ) material.iorNode = inputs.specular_IOR;

	setAnisotropy( material, inputs.specular_anisotropy, inputs.specular_rotation );

	if ( transmissionEnabled ) {

		material.transmissionNode = inputs.transmission;
		material.transmissionColorNode = inputs.transmission_color;

		if ( isMeaningfulNode( inputs.transmission_depth ) ) {

			material.thicknessNode = inputs.transmission_depth;

		} else {

			// Keep transmissive standard_surface materials volumetric when
			// transmission_depth is omitted or authored as zero.
			material.thickness = 1;

		}

	}

	if ( thinFilmEnabled ) {

		material.iridescenceNode = float( 1 );
		material.iridescenceThicknessNode = inputs.thin_film_thickness;
		material.iridescenceIORNode = clamp( inputs.thin_film_IOR, float( 1.0 ), float( 2.333 ) );

	}

	if ( sheenEnabled ) {

		material.sheenNode = mul( inputs.sheen, inputs.sheen_color );
		material.sheenRoughnessNode = inputs.sheen_roughness;

	}

	if ( coatEnabled ) {

		material.clearcoatNode = inputs.coat;
		material.clearcoatRoughnessNode = inputs.coat_roughness;
		if ( hasNodeValue( inputs.coat_normal ) ) material.clearcoatNormalNode = transformNormalToView( inputs.coat_normal );

	}

	if ( hasNodeValue( inputs.normal ) ) material.normalNode = transformNormalToView( inputs.normal );
	if ( isEffectivelyZero( inputs.emission ) === false ) material.emissiveNode = mul( inputs.emission, inputs.emission_color );

	setTransmissionFlags( material, inputs.transmission, opacityNode );
	warnIgnoredInputs( authored, mappedStandardSurfaceInputs, log, 'standard_surface', nodeName );

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return applyStandardSurface(arg(a, 0), arg(a, 1), arg(a, 2), arg(a, 3), arg(a, 4));
        });
    addFunction(
        "applyGltfPbrSurface", 5,
        R"MXS(function applyGltfPbrSurface( material, inputs, log, nodeName, authored ) {

	// alpha_mode: 0 = OPAQUE, 1 = MASK, 2 = BLEND. A connected alpha_mode is treated as BLEND.
	const alphaModeLiteral = getConstNumber( inputs.alpha_mode );
	const alphaMode = alphaModeLiteral === null ? 2 : Math.round( alphaModeLiteral );
	const isAlphaMaskMode = alphaMode === 1;
	const isAlphaBlendMode = alphaMode === 2;
	const opacityNode = alphaMode === 0 ? float( 1 ) : inputs.alpha;
	const hasAttenuationColorInput = hasNodeValue( authored.attenuation_color );
	const transmissionEnabled = isEnabledWeightNode( inputs.transmission );
	const clearcoatEnabled = isEnabledWeightNode( inputs.clearcoat );
	const sheenEnabled = isMeaningfulNode( inputs.sheen_color ) || isEnabledWeightNode( inputs.sheen_roughness );
	const iridescenceEnabled = isEnabledWeightNode( inputs.iridescence );

	material.colorNode = inputs.base_color;
	material.roughnessNode = inputs.roughness;
	material.metalnessNode = inputs.metallic;
	material.specularColorNode = inputs.specular_color;
	material.attenuationColorNode = inputs.attenuation_color;
	material.attenuationDistanceNode = toAttenuationDistance( inputs.attenuation_distance, hasAttenuationColorInput );

	if ( isMeaningfulNode( inputs.occlusion, 1 ) ) material.aoNode = inputs.occlusion;
	if ( isMeaningfulNode( inputs.specular, 1 ) ) material.specularIntensityNode = inputs.specular;
	if ( isMeaningfulNode( inputs.ior, 1.5 ) ) material.iorNode = inputs.ior;
	if ( isMeaningfulNode( opacityNode, 1 ) ) material.opacityNode = opacityNode;

	if ( isAlphaMaskMode ) {

		material.alphaTestNode = inputs.alpha_cutoff;
		const alphaCutoff = getConstNumber( inputs.alpha_cutoff );
		if ( alphaCutoff !== null ) material.alphaTest = alphaCutoff;

	}

	if ( transmissionEnabled ) material.transmissionNode = inputs.transmission;

	if ( clearcoatEnabled ) {

		material.clearcoatNode = inputs.clearcoat;
		material.clearcoatRoughnessNode = inputs.clearcoat_roughness;
		if ( hasNodeValue( inputs.clearcoat_normal ) ) material.clearcoatNormalNode = transformNormalToView( inputs.clearcoat_normal );

	}

	if ( sheenEnabled ) {

		material.sheenNode = inputs.sheen_color;
		material.sheenRoughnessNode = inputs.sheen_roughness;

	}

	if ( iridescenceEnabled ) {

		material.iridescenceNode = inputs.iridescence;
		material.iridescenceIORNode = inputs.iridescence_ior;
		material.iridescenceThicknessNode = inputs.iridescence_thickness;

	}

	if ( isMeaningfulNode( inputs.thickness ) ) {

		material.thicknessNode = inputs.thickness;

	} else if ( transmissionEnabled ) {

		// Keep transmissive glTF materials volumetric even when thickness is omitted.
		material.thickness = 1;

	}

	if ( isMeaningfulNode( inputs.dispersion ) ) material.dispersionNode = inputs.dispersion;

	setAnisotropy( material, inputs.anisotropy_strength, inputs.anisotropy_rotation );

	if ( hasNodeValue( inputs.normal ) ) material.normalNode = transformNormalToView( inputs.normal );
	if ( isEffectivelyZero( inputs.emissive ) === false ) material.emissiveNode = mul( inputs.emissive, inputs.emissive_strength );

	setTransmissionFlags( material, inputs.transmission, opacityNode, isAlphaBlendMode );
	warnIgnoredInputs( authored, mappedGltfPbrInputs, log, 'gltf_pbr', nodeName );

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return applyGltfPbrSurface(arg(a, 0), arg(a, 1), arg(a, 2), arg(a, 3), arg(a, 4));
        });
    addFunction(
        "applyOpenPbrSurface", 5,
        R"MXS(function applyOpenPbrSurface( material, inputs, log, nodeName, authored ) {

	const coatEnabled = isEnabledWeightNode( inputs.coat_weight );
	const fuzzEnabled = isEnabledWeightNode( inputs.fuzz_weight );
	const transmissionEnabled = isEnabledWeightNode( inputs.transmission_weight );
	const thinFilmEnabled = isEnabledWeightNode( inputs.thin_film_weight );

	material.colorNode = mul( inputs.base_weight, inputs.base_color );
	material.roughnessNode = inputs.specular_roughness;
	material.specularColorNode = inputs.specular_color;

	if ( isMeaningfulNode( inputs.base_metalness ) ) material.metalnessNode = inputs.base_metalness;
	if ( isMeaningfulNode( inputs.specular_weight, 1 ) ) material.specularIntensityNode = inputs.specular_weight;
	if ( isMeaningfulNode( inputs.specular_ior, 1.5 ) ) material.iorNode = inputs.specular_ior;

	setAnisotropy( material, inputs.specular_roughness_anisotropy, float( 0 ) );

	if ( coatEnabled ) {

		// Scale the coat weight by the coat's Fresnel reflectance at normal incidence relative
		// to the fixed F0 of 0.04 that the three.js clearcoat model assumes.
		const coatF0Node = inputs.coat_ior.sub( float( 1 ) ).div( inputs.coat_ior.add( float( 1 ) ) );
		const normalizedClearcoatNode = coatF0Node.mul( coatF0Node ).div( float( 0.04 ) );
		material.clearcoatNode = clamp( inputs.coat_weight.mul( normalizedClearcoatNode ), float( 0 ), float( 1 ) );
		material.clearcoatRoughnessNode = inputs.coat_roughness;
		if ( hasNodeValue( inputs.geometry_coat_normal ) ) material.clearcoatNormalNode = transformNormalToView( inputs.geometry_coat_normal );

	}

	if ( fuzzEnabled ) {

		material.sheenNode = mul( inputs.fuzz_weight, inputs.fuzz_color );
		material.sheenRoughnessNode = pow( inputs.fuzz_roughness, float( 1.5 ) );

	}

	if ( transmissionEnabled ) {

		material.transmissionNode = inputs.transmission_weight;
		material.attenuationColorNode = inputs.transmission_color;

		if ( isMeaningfulNode( inputs.transmission_depth ) ) {

			material.thicknessNode = hasNodeValue( inputs.geometry_thin_walled )
				? inputs.geometry_thin_walled.select( float( 0 ), inputs.transmission_depth )
				: inputs.transmission_depth;
			material.attenuationDistanceNode = inputs.transmission_depth;

		} else {

			// Keep transmissive OpenPBR materials volumetric even when depth is omitted.
			material.thickness = 1;

		}

		if ( isMeaningfulNode( inputs.transmission_dispersion_scale ) ) {

			material.dispersionNode = inputs.transmission_dispersion_scale.mul( float( 20 ) ).div( inputs.transmission_dispersion_abbe_number );

		}

	}

	if ( isMeaningfulNode( inputs.geometry_opacity, 1 ) ) material.opacityNode = inputs.geometry_opacity;
	if ( hasNodeValue( inputs.geometry_normal ) ) material.normalNode = transformNormalToView( inputs.geometry_normal );

	if ( thinFilmEnabled ) {

		material.iridescenceNode = inputs.thin_film_weight;
		// OpenPBR thin film thickness is in micrometers, three.js expects nanometers.
		material.iridescenceThicknessNode = inputs.thin_film_thickness.mul( float( 1000 ) );
		material.iridescenceIORNode = inputs.thin_film_ior;

	}

	if ( isEffectivelyZero( inputs.emission_luminance ) === false ) material.emissiveNode = mul( inputs.emission_color, inputs.emission_luminance );

	if ( isMeaningfulNode( inputs.geometry_opacity, 1 ) ) material.transparent = true;
	if ( transmissionEnabled ) material.transparent = true;

	setTransmissionFlags( material, inputs.transmission_weight, inputs.geometry_opacity );
	warnIgnoredInputs( authored, mappedOpenPbrInputs, log, 'open_pbr_surface', nodeName );

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return applyOpenPbrSurface(arg(a, 0), arg(a, 1), arg(a, 2), arg(a, 3), arg(a, 4));
        });
    addFunction(
        "applyDisplacement", 5,
        R"MXS(function applyDisplacement( material, inputs, log, nodeName, authored, inputTypes = {} ) {

	const displacementNode = inputs.displacement;
	if ( ! hasNodeValue( displacementNode ) || isEffectivelyZero( displacementNode ) ) return;

	const scaleNode = hasNodeValue( inputs.scale ) ? inputs.scale : float( 1 );
	let offsetNode;

	if ( inputTypes.displacement === 'vector3' ) {

		const vector = vec3( displacementNode ).mul( scaleNode );

		// tangentLocal/bitangentLocal need a tangent attribute; without one the
		// bitangent is NaN, so fall back to displacing along the normal only.
		offsetNode = Fn( ( builder ) => {

			if ( builder.geometry.hasAttribute( 'tangent' ) ) {

				return tangentLocal.mul( vector.x ).add( bitangentLocal.mul( vector.y ) ).add( normalLocal.mul( vector.z ) );

			}

			return normalLocal.normalize().mul( vector.z );

		} )();

	} else {

		offsetNode = normalLocal.normalize().mul( float( displacementNode ).mul( scaleNode ) );

	}

	material.positionNode = positionLocal.add( offsetNode );

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return applyDisplacement(arg(a, 0), arg(a, 1), arg(a, 2), arg(a, 3), arg(a, 4),
                                     arg(a, 5));
        });
    addFunction(
        "getSurfaceMapper", 1, R"MXS(function getSurfaceMapper( category ) {

	return surfaceMapperRegistry.get( category );

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return getSurfaceMapper(arg(a, 0));
        });
    addFunction(
        "getSupportedSurfaceCategories", 0, R"MXS(function getSupportedSurfaceCategories() {

	return [ ...surfaceMapperRegistry.keys() ];

})MXS",
        +[](const JSValue&, const Args& a, const Args&) -> JSValue {
            return getSupportedSurfaceCategories();
        });
    auto mappings = JSValue::object();
    JSMap registry;
    const auto registerMapper = [&](const char* category, const char* name) {
        const auto fn = mod.get(name);
        own(mappings, category, fn);
        auto entry = JSValue::object();
        own(entry, "category", category);
        own(entry, "apply", fn);
        registry.set(category, entry);
    };
    registerMapper("standard_surface", "applyStandardSurface");
    registerMapper("gltf_pbr", "applyGltfPbrSurface");
    registerMapper("open_pbr_surface", "applyOpenPbrSurface");
    registerMapper("displacement", "applyDisplacement");
    addExport("MaterialXSurfaceMappings", mappings);
    addExport("surfaceMapperRegistry", registry.object());
    mod.preventExtensions();
    mod.retainForHeapLifetime();
    cached = JSWeakValue(mod);
    return mod;
}
} // namespace MaterialXSurfaceMappings
