#include "tsl/lighting/data/SpotLightDataNode.h"

#include <algorithm>

#include "math/Color.h"
#include "math/JSNumberMath.h"
#include "math/Matrix4.h"
#include "math/Vector3.h"
#include "math/Vector4.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/UniformArrayNode.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/core/constants.h"
#include "nodes/lighting/LightUtils.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "utils.h"

namespace {
using namespace LightingNodeRuntime;
using namespace UtilityNodeRuntime;

JSValue warnTooMany(const JSValue&, const Args& args, const Args&) {
    const auto lights = arg(args, 0);
    const auto maxCount = arg(args, 1);
    ThreeUtils::warn({"SpotLightDataNode: " + lights.get("length").toString() +
                      " lights exceed the configured max of " + maxCount.toString() +
                      ". Excess lights are ignored."});
    return {};
}

JSValue update(const JSValue& self, const Args& args, const Args&) {
    const auto frame = arg(args, 0);
    const auto camera = frame.get("camera");
    const auto lights = self.get("_lights");
    const auto count = std::min<std::size_t>(lights.length(),
                                             static_cast<std::size_t>(self.get("maxCount").toNumber()));
    self.get("countNode").set("value", static_cast<double>(count));

    const auto matrixWorldInverse = camera.get("matrixWorldInverse");
    for (std::size_t i = 0; i < count; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));

        const auto color = self.get("_colors").get(JSValue(static_cast<double>(i)));
        invoke(color, "copy")({light.get("color")});
        invoke(color, "multiplyScalar")({light.get("intensity")});

        auto lightPosition = nativeVector3Constructor().construct();
        invoke(lightPosition, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(lightPosition, "applyMatrix4")({matrixWorldInverse});

        auto positionAndCutoff = self.get("_positionsAndCutoff").get(JSValue(static_cast<double>(i)));
        positionAndCutoff.set("x", lightPosition.get("x"));
        positionAndCutoff.set("y", lightPosition.get("y"));
        positionAndCutoff.set("z", lightPosition.get("z"));
        positionAndCutoff.set("w", light.get("distance"));

        invoke(lightPosition, "setFromMatrixPosition")({light.get("matrixWorld")});
        auto targetPosition = nativeVector3Constructor().construct();
        invoke(targetPosition, "setFromMatrixPosition")({light.get("target").get("matrixWorld")});
        invoke(lightPosition, "sub")({targetPosition});
        invoke(lightPosition, "transformDirection")({matrixWorldInverse});

        auto directionAndDecay = self.get("_directionsAndDecay").get(JSValue(static_cast<double>(i)));
        directionAndDecay.set("x", lightPosition.get("x"));
        directionAndDecay.set("y", lightPosition.get("y"));
        directionAndDecay.set("z", lightPosition.get("z"));
        directionAndDecay.set("w", light.get("decay"));

        auto cone = self.get("_cones").get(JSValue(static_cast<double>(i)));
        const auto angle = light.get("angle").toNumber();
        const auto penumbra = light.get("penumbra").toNumber();
        cone.set("x", JSNumberMath::cos(angle));
        cone.set("y", JSNumberMath::cos(angle * (1.0 - penumbra)));
    }
    return {};
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    const auto lights = arg(args, 0, JSValue::array());
    if (lights.length() > self.get("maxCount").toNumber()) {
        warnTooMany({}, {lights, self.get("maxCount")}, {});
    }
    auto result = self;
    result.set("_lights", lights);
    return result;
}

JSValue setup(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto context = builder.get("context");
    const auto surfacePositionValue = context.get("positionView");
    const auto surfacePosition = surfacePositionValue.toBoolean()
                                     ? surfacePositionValue
                                     : nativePositionBinding("positionView");
    const auto lightingModel = context.get("lightingModel");
    const auto reflectedLight = context.get("reflectedLight");
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto smoothstep = nativeMathNodeBinding("smoothstep");

    auto dynamicDiffuse = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynSpotDiffuse"});
    auto dynamicSpecular = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynSpotSpecular"});

    const auto callback = JSValue::function(
        +[](const JSValue&, const Args& callbackArgs, const Args& captures) -> JSValue {
            const auto inputs = arg(callbackArgs, 0);
            const auto index = inputs.get("i");
            const auto self = captures[0];
            const auto builder = captures[1];
            const auto surfacePosition = captures[2];
            const auto smoothstep = captures[3];
            const auto lightPositionAndCutoff =
                invoke(self.get("positionsAndCutoffNode"), "element")({index});
            const auto lightViewPosition = lightPositionAndCutoff.get("xyz");
            const auto cutoffDistance = lightPositionAndCutoff.get("w");

            const auto directionAndDecay = invoke(self.get("directionsAndDecayNode"), "element")({index});
            const auto spotDirection = directionAndDecay.get("xyz");
            const auto decayExponent = directionAndDecay.get("w");

            const auto cone = invoke(self.get("conesNode"), "element")({index});
            const auto coneCos = cone.get("x");
            const auto penumbraCos = cone.get("y");

            auto lightVector = invoke(lightViewPosition, "sub")({surfacePosition});
            lightVector = invoke(lightVector, "toVar")({"spotLightVector"});
            auto lightDirection = invoke(lightVector, "normalize")();
            lightDirection = invoke(lightDirection, "toVar")({"spotLightDirection"});
            const auto lightDistance = invoke(lightVector, "length")();
            const auto angleCos = invoke(lightDirection, "dot")({spotDirection});
            const auto spotAttenuation = smoothstep.call({}, {coneCos, penumbraCos, angleCos});

            auto attenuationInputs = JSValue::object(nullptr);
            attenuationInputs.set("lightDistance", lightDistance);
            attenuationInputs.set("cutoffDistance", cutoffDistance);
            attenuationInputs.set("decayExponent", decayExponent);
            const auto distanceAttenuation = nativeGetDistanceAttenuation().call({}, {attenuationInputs});

            auto lightColor = invoke(self.get("colorsNode"), "element")({index});
            lightColor = invoke(lightColor, "mul")({spotAttenuation});
            lightColor = invoke(lightColor, "mul")({distanceAttenuation});
            lightColor = invoke(lightColor, "toVar")({"spotLightColor"});

            auto lightNode = JSValue::object(nullptr);
            lightNode.set("light", JSValue::object(nullptr));
            lightNode.set("shadowNode", nullptr);

            auto direct = JSValue::object(nullptr);
            direct.set("lightDirection", lightDirection);
            direct.set("lightColor", lightColor);
            direct.set("lightNode", lightNode);

            auto reflected = JSValue::object(nullptr);
            reflected.set("directDiffuse", captures[4]);
            reflected.set("directSpecular", captures[5]);
            direct.set("reflectedLight", reflected);
            invoke(captures[6], "direct")({direct, builder});
            return {};
        },
        {self, builder, surfacePosition, smoothstep, dynamicDiffuse, dynamicSpecular, lightingModel}, "", 1);

    nativeLoopNodeBinding("Loop").call({}, {self.get("countNode"), callback});
    invoke(reflectedLight.get("directDiffuse"), "addAssign")({dynamicDiffuse});
    invoke(reflectedLight.get("directSpecular"), "addAssign")({dynamicSpecular});
    return {};
}

JSValue isCacheable(const JSValue&, const Args&, const Args&) { return JSValue(false); }

}  // namespace

JSValue nativeSpotLightDataNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SpotLightDataNode module");

    nativeUniformArrayNodeModule();
    nativeLoopNodeModule();
    nativePositionModule();
    nativeLightUtilsModule();
    nativeMathNodeModule();
    const auto base = nativeNodeConstructor();
    const auto ctor = LightingNodeRuntime::makeClass(
        "SpotLightDataNode", 1, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxCount = arg(args, 0, JSValue(16.0));
            auto self = UtilityNodeRuntime::superConstruct(target, captures, {});
            self.set("maxCount", maxCount);
            self.set("_lights", JSValue::array());

            auto colors = JSValue::array();
            auto positionsAndCutoff = JSValue::array();
            auto directionsAndDecay = JSValue::array();
            auto cones = JSValue::array();
            const auto count = static_cast<std::size_t>(maxCount.toNumber());
            for (std::size_t i = 0; i < count; ++i) {
                colors.set(JSValue(static_cast<double>(i)), nativeColorConstructor().construct());
                positionsAndCutoff.set(JSValue(static_cast<double>(i)), nativeVector4Constructor().construct());
                directionsAndDecay.set(JSValue(static_cast<double>(i)), nativeVector4Constructor().construct());
                cones.set(JSValue(static_cast<double>(i)), nativeVector4Constructor().construct());
            }
            self.set("_colors", colors);
            self.set("_positionsAndCutoff", positionsAndCutoff);
            self.set("_directionsAndDecay", directionsAndDecay);
            self.set("_cones", cones);

            const auto uniformArray = nativeUniformArrayNodeBinding("uniformArray");
            self.set("colorsNode", uniformArray.call({}, {colors, "color"}));
            self.set("positionsAndCutoffNode", uniformArray.call({}, {positionsAndCutoff, "vec4"}));
            self.set("directionsAndDecayNode", uniformArray.call({}, {directionsAndDecay, "vec4"}));
            self.set("conesNode", uniformArray.call({}, {cones, "vec4"}));
            self.set("colorsNode", invoke(self.get("colorsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("positionsAndCutoffNode", invoke(self.get("positionsAndCutoffNode"), "setGroup")({nativeRenderGroup()}));
            self.set("directionsAndDecayNode", invoke(self.get("directionsAndDecayNode"), "setGroup")({nativeRenderGroup()}));
            self.set("conesNode", invoke(self.get("conesNode"), "setGroup")({nativeRenderGroup()}));
            self.set("countNode", nativeUniformFactory().call({}, {JSValue(0.0), "int"}));
            self.set("countNode", invoke(self.get("countNode"), "setGroup")({nativeRenderGroup()}));
            self.set("updateType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            self.set("isSpotLightDataNode", true);
            return self;
        },
        {}, "", "");

    const auto prototype = ctor.get("prototype");
    LightingNodeRuntime::method(prototype, "isCacheable", 0, isCacheable, {}, "");
    LightingNodeRuntime::method(prototype, "setLights", 1, setLights, {}, "");
    LightingNodeRuntime::method(prototype, "update", 1, update, {}, "");
    LightingNodeRuntime::method(prototype, "setup", 1, setup, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeSpotLightDataNodeBinding(const std::string& name) {
    return nativeSpotLightDataNodeModule().get(name);
}

JSValue nativeSpotLightDataNodeConstructor() {
    return nativeSpotLightDataNodeBinding("default");
}
