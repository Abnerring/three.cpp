#include "tsl/lighting/data/PointLightDataNode.h"

#include <algorithm>

#include "math/Color.h"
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
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "utils.h"

namespace {
using namespace LightingNodeRuntime;
using namespace UtilityNodeRuntime;

void warnTooMany(const JSValue& lights, const JSValue& maxCount) {
    ThreeUtils::warn({"PointLightDataNode: " + lights.get("length").toString() +
                      " lights exceed the configured max of " + maxCount.toString() +
                      ". Excess lights are ignored."});
}

JSValue update(const JSValue& self, const Args& args, const Args&) {
    const auto frame = arg(args, 0);
    const auto camera = frame.get("camera");
    const auto lights = self.get("_lights");
    const auto count = std::min<std::size_t>(lights.length(),
                                             static_cast<std::size_t>(self.get("maxCount").toNumber()));
    self.get("countNode").set("value", static_cast<double>(count));

    const auto position = self.get("_position");
    for (std::size_t i = 0; i < count; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));
        const auto color = self.get("_colors").get(JSValue(static_cast<double>(i)));
        invoke(color, "copy")({light.get("color")});
        invoke(color, "multiplyScalar")({light.get("intensity")});

        invoke(position, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(position, "applyMatrix4")({camera.get("matrixWorldInverse")});

        auto positionAndCutoff = self.get("_positionsAndCutoff").get(JSValue(static_cast<double>(i)));
        positionAndCutoff.set("x", position.get("x"));
        positionAndCutoff.set("y", position.get("y"));
        positionAndCutoff.set("z", position.get("z"));
        positionAndCutoff.set("w", light.get("distance"));

        auto decay = self.get("_decays").get(JSValue(static_cast<double>(i)));
        decay.set("x", light.get("decay"));
    }
    return {};
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    const auto lights = arg(args, 0, JSValue::array());
    if (lights.length() > self.get("maxCount").toNumber()) warnTooMany(lights, self.get("maxCount"));
    auto result = self;
    result.set("_lights", lights);
    return result;
}

JSValue setup(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto context = builder.get("context");
    auto surfacePosition = context.get("positionView");
    if (!surfacePosition.toBoolean()) surfacePosition = nativePositionBinding("positionView");
    const auto lightingModel = context.get("lightingModel");
    const auto reflectedLight = context.get("reflectedLight");
    const auto attenuation = nativeGetDistanceAttenuation();

    const auto vec3 = nativeTSLBaseBinding("vec3");
    auto dynamicDiffuse = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynPointDiffuse"});
    auto dynamicSpecular = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynPointSpecular"});

    const auto callback = JSValue::function(
        +[](const JSValue&, const Args& callbackArgs, const Args& captures) -> JSValue {
            const auto inputs = arg(callbackArgs, 0);
            const auto index = inputs.get("i");
            const auto self = captures[0];
            const auto builder = captures[1];
            const auto surfacePosition = captures[2];
            const auto attenuation = captures[3];
            const auto positionAndCutoff = invoke(self.get("positionsAndCutoffNode"), "element")({index});
            const auto lightViewPosition = positionAndCutoff.get("xyz");
            const auto cutoffDistance = positionAndCutoff.get("w");
            const auto decayExponent = invoke(self.get("decaysNode"), "element")({index}).get("x");

            const auto lightVector = invoke(invoke(lightViewPosition, "sub")({surfacePosition}), "toVar")();
            const auto lightDirection = invoke(invoke(lightVector, "normalize")(), "toVar")();
            const auto lightDistance = invoke(lightVector, "length")();

            auto attenuationInputs = JSValue::object(nullptr);
            attenuationInputs.set("lightDistance", lightDistance);
            attenuationInputs.set("cutoffDistance", cutoffDistance);
            attenuationInputs.set("decayExponent", decayExponent);
            const auto lightAttenuation = attenuation.call({}, {attenuationInputs});
            const auto lightColor = invoke(
                invoke(invoke(self.get("colorsNode"), "element")({index}), "mul")({lightAttenuation}),
                "toVar")();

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
        {self, builder, surfacePosition, attenuation, dynamicDiffuse, dynamicSpecular, lightingModel}, "", 1);

    nativeLoopNodeBinding("Loop").call({}, {self.get("countNode"), callback});
    invoke(reflectedLight.get("directDiffuse"), "addAssign")({dynamicDiffuse});
    invoke(reflectedLight.get("directSpecular"), "addAssign")({dynamicSpecular});
    return {};
}

JSValue isCacheable(const JSValue&, const Args&, const Args&) { return JSValue(false); }

}  // namespace

JSValue nativePointLightDataNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "PointLightDataNode module");

    nativeUniformArrayNodeModule();
    nativeLoopNodeModule();
    nativeLightUtilsModule();
    nativePositionModule();
    const auto base = nativeNodeConstructor();
    const auto ctor = LightingNodeRuntime::makeClass(
        "PointLightDataNode", 1, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxCount = arg(args, 0, JSValue(16.0));
            auto self = UtilityNodeRuntime::superConstruct(target, captures, {});
            self.set("maxCount", maxCount);
            self.set("_lights", JSValue::array());
            self.set("_position", nativeVector3Constructor().construct());

            auto colors = JSValue::array();
            auto positionsAndCutoff = JSValue::array();
            auto decays = JSValue::array();
            const auto count = static_cast<std::size_t>(maxCount.toNumber());
            for (std::size_t i = 0; i < count; ++i) {
                colors.set(JSValue(static_cast<double>(i)), nativeColorConstructor().construct());
                positionsAndCutoff.set(JSValue(static_cast<double>(i)), nativeVector4Constructor().construct());
                decays.set(JSValue(static_cast<double>(i)), nativeVector4Constructor().construct());
            }
            self.set("_colors", colors);
            self.set("_positionsAndCutoff", positionsAndCutoff);
            self.set("_decays", decays);

            const auto uniformArray = nativeUniformArrayNodeBinding("uniformArray");
            self.set("colorsNode", uniformArray.call({}, {colors, "color"}));
            self.set("positionsAndCutoffNode", uniformArray.call({}, {positionsAndCutoff, "vec4"}));
            self.set("decaysNode", uniformArray.call({}, {decays, "vec4"}));
            self.set("colorsNode", invoke(self.get("colorsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("positionsAndCutoffNode", invoke(self.get("positionsAndCutoffNode"), "setGroup")({nativeRenderGroup()}));
            self.set("decaysNode", invoke(self.get("decaysNode"), "setGroup")({nativeRenderGroup()}));
            self.set("countNode", nativeUniformFactory().call({}, {0, "int"}));
            self.set("countNode", invoke(self.get("countNode"), "setGroup")({nativeRenderGroup()}));
            self.set("updateType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            self.set("isPointLightDataNode", true);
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

JSValue nativePointLightDataNodeBinding(const std::string& name) {
    return nativePointLightDataNodeModule().get(name);
}

JSValue nativePointLightDataNodeConstructor() {
    return nativePointLightDataNodeBinding("default");
}
