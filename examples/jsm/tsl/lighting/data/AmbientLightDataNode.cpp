#include "tsl/lighting/data/AmbientLightDataNode.h"

#include "math/Color.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/core/constants.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue update(const JSValue& self, const Args&, const Args&) {
    auto color = self.get("_color");
    invoke(color, "setScalar")({JSValue(0.0)});

    const auto lights = self.get("_lights");
    const auto length = static_cast<std::size_t>(lights.length());
    for (std::size_t i = 0; i < length; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));
        const auto lightColor = light.get("color");
        const auto intensity = light.get("intensity").toNumber();
        for (const char* channel : {"r", "g", "b"}) {
            const auto value = color.get(channel).toNumber() + lightColor.get(channel).toNumber() * intensity;
            color.set(channel, value);
        }
    }
    return {};
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    auto result = self;
    result.set("_lights", arg(args, 0));
    return result;
}

JSValue isCacheable(const JSValue&, const Args&, const Args&) { return JSValue(false); }

JSValue setup(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto context = builder.get("context");
    const auto irradiance = context.get("irradiance");
    invoke(irradiance, "addAssign")({self.get("colorNode")});
    return {};
}

} // namespace

JSValue nativeAmbientLightDataNodeModule() {
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "AmbientLightDataNode module");

    const auto base = nativeNodeConstructor();
    const auto ctor = LightingNodeRuntime::makeClass(
        "AmbientLightDataNode", 0, base,
        +[](const JSValue& target, const Args&, const Args& captures) -> JSValue {
            auto self = UtilityNodeRuntime::superConstruct(target, captures, {});
            self.set("_color", nativeColorConstructor().construct());
            self.set("_lights", JSValue::array());
            auto colorNode = nativeUniformFactory().call({}, {self.get("_color")});
            self.set("colorNode", invoke(colorNode, "setGroup")({nativeRenderGroup()}));
            self.set("updateType", nativeNodeConstantsBinding("NodeUpdateType").get("RENDER"));
            self.set("isAmbientLightDataNode", true);
            return self;
        }, {}, "", "");

    auto prototype = ctor.get("prototype");
    prototype.set("isCacheable", JSValue::function(isCacheable, {}, "isCacheable", 0));
    LightingNodeRuntime::method(prototype, "setLights", 1, setLights, {}, "");
    LightingNodeRuntime::method(prototype, "update", 0, update, {}, "");
    LightingNodeRuntime::method(prototype, "setup", 1, setup, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeAmbientLightDataNodeBinding(const std::string& name) {
    return nativeAmbientLightDataNodeModule().get(name);
}

JSValue nativeAmbientLightDataNodeConstructor() {
    return nativeAmbientLightDataNodeBinding("default");
}
