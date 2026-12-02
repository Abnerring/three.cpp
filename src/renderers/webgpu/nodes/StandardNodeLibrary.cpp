#include "renderers/webgpu/nodes/StandardNodeLibrary.h"
#include "renderers/common/nodes/NodeLibrary.h"
#include "constants.h"
#include "loaders/ObjectLoader.h"
#include "lights/PointLight.h"
#include "lights/DirectionalLight.h"
#include "lights/SpotLight.h"
#include "lights/AmbientLight.h"
#include "lights/HemisphereLight.h"
#include "lights/webgpu/IESSpotLight.h"
#include "lights/webgpu/ProjectorLight.h"
#include "nodes/lighting/PointLightNode.h"
#include "nodes/lighting/DirectionalLightNode.h"
#include "nodes/lighting/RectAreaLightNode.h"
#include "nodes/lighting/SpotLightNode.h"
#include "nodes/lighting/AmbientLightNode.h"
#include "nodes/lighting/HemisphereLightNode.h"
#include "nodes/lighting/LightProbeNode.h"
#include "nodes/lighting/IESSpotLightNode.h"
#include "nodes/lighting/ProjectorLightNode.h"
#include "materials/nodes/MeshPhongNodeMaterial.h"
#include "materials/nodes/MeshStandardNodeMaterial.h"
#include "materials/nodes/MeshPhysicalNodeMaterial.h"
#include "materials/nodes/MeshToonNodeMaterial.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "materials/nodes/MeshLambertNodeMaterial.h"
#include "materials/nodes/MeshNormalNodeMaterial.h"
#include "materials/nodes/MeshMatcapNodeMaterial.h"
#include "materials/nodes/LineBasicNodeMaterial.h"
#include "materials/nodes/LineDashedNodeMaterial.h"
#include "materials/nodes/PointsNodeMaterial.h"
#include "materials/nodes/SpriteNodeMaterial.h"
#include "materials/nodes/ShadowNodeMaterial.h"
#include "nodes/display/ToneMappingFunctions.h"

namespace {
using Args = std::vector<JSValue>;
using Constructor = JSValue (*)();
void registerLight(const JSValue& light, const JSValue& node) {
    light.get("registerNode").call(light, {node});
}
} // namespace

JSValue nativeStandardNodeLibraryConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto ctor = cached.lock(); ctor && ctor->isConstructible()) return *ctor;
    // The upstream module evaluates the registrations once, before constructing any libraries.
    registerLight(nativePointLightConstructor(), nativePointLightNodeConstructor());
    registerLight(nativeDirectionalLightConstructor(), nativeDirectionalLightNodeConstructor());
    registerLight(nativeObjectLoaderBinding("RectAreaLight"), nativeRectAreaLightNodeConstructor());
    registerLight(nativeSpotLightConstructor(), nativeSpotLightNodeConstructor());
    registerLight(nativeAmbientLightConstructor(), nativeAmbientLightNodeConstructor());
    registerLight(nativeHemisphereLightConstructor(), nativeHemisphereLightNodeConstructor());
    registerLight(nativeObjectLoaderBinding("LightProbe"), nativeLightProbeNodeConstructor());
    registerLight(nativeIESSpotLightConstructor(), nativeIESSpotLightNodeConstructor());
    registerLight(nativeProjectorLightConstructor(), nativeProjectorLightNodeConstructor());

    const auto base = nativeNodeLibraryConstructor();
    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args&, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({}, target);
        static constexpr std::pair<const char*, Constructor> materials[] = {
            {"MeshPhongMaterial", nativeMeshPhongNodeMaterialConstructor},
            {"MeshStandardMaterial", nativeMeshStandardNodeMaterialConstructor},
            {"MeshPhysicalMaterial", nativeMeshPhysicalNodeMaterialConstructor},
            {"MeshToonMaterial", nativeMeshToonNodeMaterialConstructor},
            {"MeshBasicMaterial", nativeMeshBasicNodeMaterialConstructor},
            {"MeshLambertMaterial", nativeMeshLambertNodeMaterialConstructor},
            {"MeshNormalMaterial", nativeMeshNormalNodeMaterialConstructor},
            {"MeshMatcapMaterial", nativeMeshMatcapNodeMaterialConstructor},
            {"LineBasicMaterial", nativeLineBasicNodeMaterialConstructor},
            {"LineDashedMaterial", nativeLineDashedNodeMaterialConstructor},
            {"PointsMaterial", nativePointsNodeMaterialConstructor},
            {"SpriteMaterial", nativeSpriteNodeMaterialConstructor},
            {"ShadowMaterial", nativeShadowNodeMaterialConstructor},
        };
        for (const auto& [name, material] : materials) self.get("addMaterial").call(self, {material(), name});
        static constexpr std::pair<int, const char*> toneMappings[] = {
            {LinearToneMapping, "linearToneMapping"}, {ReinhardToneMapping, "reinhardToneMapping"},
            {CineonToneMapping, "cineonToneMapping"}, {ACESFilmicToneMapping, "acesFilmicToneMapping"},
            {AgXToneMapping, "agxToneMapping"}, {NeutralToneMapping, "neutralToneMapping"},
        };
        for (const auto& [mode, name] : toneMappings) {
            self.get("addToneMapping").call(self, {nativeToneMappingFunctionsBinding(name), mode});
        }
        return self;
    }, {home}, "StandardNodeLibrary", 0);
    home.set("ctor", ctor);
    ctor.setPrototype(base);
    ctor.get("prototype").setPrototype(base.get("prototype"));
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(ctor);
    return ctor;
}
