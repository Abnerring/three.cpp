#include "tsl/lighting/data/DirectionalLightDataNode.h"

#include <algorithm>

#include "math/Color.h"
#include "math/Matrix4.h"
#include "math/Vector3.h"
#include "nodes/accessors/UniformArrayNode.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/core/constants.h"
#include "nodes/lighting/LightingNodeRuntime.h"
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
    ThreeUtils::warn({"DirectionalLightDataNode: " + lights.get("length").toString() +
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

    for (std::size_t i = 0; i < count; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));
        const auto color = self.get("_colors").get(JSValue(static_cast<double>(i)));
        invoke(color, "copy")({light.get("color")});
        invoke(color, "multiplyScalar")({light.get("intensity")});

        const auto direction = self.get("_directions").get(JSValue(static_cast<double>(i)));
        const auto target = self.get("_targets").get(JSValue(static_cast<double>(i)));
        invoke(direction, "setFromMatrixPosition")({light.get("matrixWorld")});
        invoke(target, "setFromMatrixPosition")({light.get("target").get("matrixWorld")});
        invoke(direction, "sub")({target});
        invoke(direction, "transformDirection")({camera.get("matrixWorldInverse")});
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
    const auto lightingModel = context.get("lightingModel");
    const auto reflectedLight = context.get("reflectedLight");

    const auto vec3 = nativeTSLBaseBinding("vec3");
    auto dynamicDiffuse = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynDirectionalDiffuse"});
    auto dynamicSpecular = invoke(vec3.call({}, {JSValue(0.0)}), "toVar")({"dynDirectionalSpecular"});

    const auto callback = JSValue::function(
        +[](const JSValue&, const Args& callbackArgs, const Args& captures) -> JSValue {
            const auto inputs = arg(callbackArgs, 0);
            const auto index = inputs.get("i");
            const auto self = captures[0];
            const auto builder = captures[1];
            const auto lightColor = invoke(self.get("colorsNode"), "element")({index});
            const auto lightDirection = invoke(self.get("directionsNode"), "element")({index});

            auto lightNode = JSValue::object(nullptr);
            lightNode.set("light", JSValue::object(nullptr));
            lightNode.set("shadowNode", nullptr);

            auto direct = JSValue::object(nullptr);
            direct.set("lightDirection", invoke(lightDirection, "normalize")());
            direct.set("lightColor", invoke(lightColor, "toVar")());
            direct.set("lightNode", lightNode);

            auto reflected = JSValue::object(nullptr);
            reflected.set("directDiffuse", captures[2]);
            reflected.set("directSpecular", captures[3]);
            direct.set("reflectedLight", reflected);
            invoke(captures[4], "direct")({direct, builder});
            return {};
        },
        {self, builder, dynamicDiffuse, dynamicSpecular, lightingModel}, "", 1);

    nativeLoopNodeBinding("Loop").call({}, {self.get("countNode"), callback});
    invoke(reflectedLight.get("directDiffuse"), "addAssign")({dynamicDiffuse});
    invoke(reflectedLight.get("directSpecular"), "addAssign")({dynamicSpecular});
    return {};
}

JSValue isCacheable(const JSValue&, const Args&, const Args&) { return JSValue(false); }

}  // namespace

JSValue nativeDirectionalLightDataNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "DirectionalLightDataNode module");

    nativeUniformArrayNodeModule();
    nativeLoopNodeModule();
    const auto base = nativeNodeConstructor();
    const auto ctor = LightingNodeRuntime::makeClass(
        "DirectionalLightDataNode", 1, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto maxCount = arg(args, 0, JSValue(8.0));
            auto self = UtilityNodeRuntime::superConstruct(target, captures, {});
            self.set("maxCount", maxCount);
            self.set("_lights", JSValue::array());

            auto colors = JSValue::array();
            auto directions = JSValue::array();
            auto targets = JSValue::array();
            const auto count = static_cast<std::size_t>(maxCount.toNumber());
            for (std::size_t i = 0; i < count; ++i) {
                colors.set(JSValue(static_cast<double>(i)), nativeColorConstructor().construct());
                directions.set(JSValue(static_cast<double>(i)), nativeVector3Constructor().construct());
                targets.set(JSValue(static_cast<double>(i)), nativeVector3Constructor().construct());
            }
            self.set("_colors", colors);
            self.set("_directions", directions);
            self.set("_targets", targets);

            const auto uniformArray = nativeUniformArrayNodeBinding("uniformArray");
            self.set("colorsNode", uniformArray.call({}, {colors, "color"}));
            self.set("directionsNode", uniformArray.call({}, {directions, "vec3"}));
            self.set("colorsNode", invoke(self.get("colorsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("directionsNode", invoke(self.get("directionsNode"), "setGroup")({nativeRenderGroup()}));
            self.set("countNode", nativeUniformFactory().call({}, {0, "int"}));
            self.set("countNode", invoke(self.get("countNode"), "setGroup")({nativeRenderGroup()}));
            self.set("updateType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            self.set("isDirectionalLightDataNode", true);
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

JSValue nativeDirectionalLightDataNodeBinding(const std::string& name) {
    return nativeDirectionalLightDataNodeModule().get(name);
}

JSValue nativeDirectionalLightDataNodeConstructor() {
    return nativeDirectionalLightDataNodeBinding("default");
}
