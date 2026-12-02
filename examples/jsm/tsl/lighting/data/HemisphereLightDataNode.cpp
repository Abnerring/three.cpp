#include "tsl/lighting/data/HemisphereLightDataNode.h"

#include <algorithm>

#include "math/Color.h"
#include "math/Matrix4.h"
#include "math/Vector3.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/UniformArrayNode.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/core/constants.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/LoopNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "utils.h"

namespace {
using namespace LightingNodeRuntime;
using namespace UtilityNodeRuntime;

void warnTooMany(const JSValue& lights, const JSValue& maxCount) {
    ThreeUtils::warn({"HemisphereLightDataNode: " + lights.get("length").toString() +
                      " lights exceed the configured max of " + maxCount.toString() +
                      ". Excess lights are ignored."});
}

JSValue update(const JSValue& self, const Args&, const Args&) {
    const auto lights = self.get("_lights");
    const auto count = std::min<std::size_t>(lights.length(),
                                             static_cast<std::size_t>(self.get("maxCount").toNumber()));
    self.get("countNode").set("value", static_cast<double>(count));

    for (std::size_t i = 0; i < count; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));
        const auto intensity = light.get("intensity");
        auto sky = self.get("_skyColors").get(JSValue(static_cast<double>(i)));
        invoke(sky, "copy")({light.get("color")});
        invoke(sky, "multiplyScalar")({intensity});
        auto ground = self.get("_groundColors").get(JSValue(static_cast<double>(i)));
        invoke(ground, "copy")({light.get("groundColor")});
        invoke(ground, "multiplyScalar")({intensity});
        auto direction = self.get("_directions").get(JSValue(static_cast<double>(i)));
        invoke(direction, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(direction, "normalize")();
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
    const auto irradiance = builder.get("context").get("irradiance");
    const auto normalWorld = nativeNormalBinding("normalWorld");
    const auto mix = nativeMathNodeBinding("mix");

    const auto callback = JSValue::function(
        +[](const JSValue&, const Args& callbackArgs, const Args& captures) -> JSValue {
            const auto inputs = arg(callbackArgs, 0);
            const auto index = inputs.get("i");
            const auto sky = invoke(captures[0].get("skyColorsNode"), "element")({index});
            const auto ground = invoke(captures[0].get("groundColorsNode"), "element")({index});
            const auto direction = invoke(captures[0].get("directionsNode"), "element")({index});
            const auto weight = invoke(captures[1], "dot")({direction});
            const auto hemiWeight = invoke(invoke(weight, "mul")({JSValue(0.5)}), "add")({JSValue(0.5)});
            const auto addAssign = invoke(captures[2], "addAssign");
            addAssign({captures[3].call({}, {ground, sky, hemiWeight})});
            return {};
        },
        {self, normalWorld, irradiance, mix}, "", 1);

    nativeLoopNodeBinding("Loop").call({}, {self.get("countNode"), callback});
    return {};
}

JSValue isCacheable(const JSValue&, const Args&, const Args&) { return JSValue(false); }

}  // namespace

JSValue nativeHemisphereLightDataNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "HemisphereLightDataNode module");

    nativeUniformArrayNodeModule();
    nativeLoopNodeModule();
    nativeNormalModule();
    nativeMathNodeModule();
    const auto base = nativeNodeConstructor();
    const auto ctor = LightingNodeRuntime::makeClass(
        "HemisphereLightDataNode", 1, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxCount = arg(args, 0, JSValue(4.0));
            auto self = UtilityNodeRuntime::superConstruct(target, captures, {});
            self.set("maxCount", maxCount);
            self.set("_lights", JSValue::array());
            auto sky = JSValue::array();
            auto ground = JSValue::array();
            auto directions = JSValue::array();
            const auto count = static_cast<std::size_t>(maxCount.toNumber());
            for (std::size_t i = 0; i < count; ++i) {
                sky.set(JSValue(static_cast<double>(i)), nativeColorConstructor().construct());
                ground.set(JSValue(static_cast<double>(i)), nativeColorConstructor().construct());
                directions.set(JSValue(static_cast<double>(i)), nativeVector3Constructor().construct());
            }
            self.set("_skyColors", sky);
            self.set("_groundColors", ground);
            self.set("_directions", directions);
            const auto uniformArray = nativeUniformArrayNodeBinding("uniformArray");
            self.set("skyColorsNode", uniformArray.call({}, {sky, "color"}));
            self.set("groundColorsNode", uniformArray.call({}, {ground, "color"}));
            self.set("directionsNode", uniformArray.call({}, {directions, "vec3"}));
            self.set("skyColorsNode", invoke(self.get("skyColorsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("groundColorsNode", invoke(self.get("groundColorsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("directionsNode", invoke(self.get("directionsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("countNode", nativeUniformFactory().call({}, {0, "int"}));
            self.set("countNode", invoke(self.get("countNode"), "setGroup")({nativeRenderGroup()}));
            self.set("updateType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            self.set("isHemisphereLightDataNode", true);
            return self;
        },
        {}, "", "");

    const auto prototype = ctor.get("prototype");
    LightingNodeRuntime::method(prototype, "isCacheable", 0, isCacheable, {}, "");
    LightingNodeRuntime::method(prototype, "setLights", 1, setLights, {}, "");
    LightingNodeRuntime::method(prototype, "update", 0, update, {}, "");
    LightingNodeRuntime::method(prototype, "setup", 1, setup, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeHemisphereLightDataNodeBinding(const std::string& name) {
    return nativeHemisphereLightDataNodeModule().get(name);
}

JSValue nativeHemisphereLightDataNodeConstructor() {
    return nativeHemisphereLightDataNodeBinding("default");
}
