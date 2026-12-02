#include "tsl/lighting/DynamicLightsNode.h"

#include <algorithm>
#include <string>
#include <vector>

#include "nodes/core/NodeUtils.h"
#include "nodes/lighting/LightsNode.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "tsl/lighting/data/AmbientLightDataNode.h"
#include "tsl/lighting/data/DirectionalLightDataNode.h"
#include "tsl/lighting/data/HemisphereLightDataNode.h"
#include "tsl/lighting/data/PointLightDataNode.h"
#include "tsl/lighting/data/SpotLightDataNode.h"

namespace {
using namespace LightingNodeRuntime;
using namespace UtilityNodeRuntime;

const char* const kLightTypes[] = {
    "AmbientLight", "DirectionalLight", "PointLight", "SpotLight", "HemisphereLight"};

std::string typeName(const JSValue& light) {
    const auto constructor = light.get("constructor");
    const auto name = constructor.get("name");
    return name.isUndefined() ? std::string{} : name.toString();
}

bool isSpecialSpotLight(const JSValue& light) {
    if (!light.get("isSpotLight").strictEquals(true)) return false;
    return !light.get("map").isNull() || !light.get("colorNode").isUndefined();
}

bool isBatchable(const JSValue& light, const std::string& name) {
    if (light.get("isNode").strictEquals(true)) return false;
    if (light.get("castShadow").strictEquals(true)) return false;
    if (isSpecialSpotLight(light)) return false;
    return std::find(std::begin(kLightTypes), std::end(kLightTypes), name) != std::end(kLightTypes);
}

JSValue dataNodeConstructor(const std::string& name) {
    if (name == "AmbientLight") return nativeAmbientLightDataNodeConstructor();
    if (name == "DirectionalLight") return nativeDirectionalLightDataNodeConstructor();
    if (name == "PointLight") return nativePointLightDataNodeConstructor();
    if (name == "SpotLight") return nativeSpotLightDataNodeConstructor();
    if (name == "HemisphereLight") return nativeHemisphereLightDataNodeConstructor();
    return JSValue{};
}

JSValue maxCountFor(JSValue self, const JSValue& options, const char* property, double fallback) {
    const auto value = options.get(property);
    const auto maxCount = value.isUndefined() ? JSValue(fallback) : value;
    self.set(property, maxCount);
    return maxCount;
}

JSValue customCacheKey(const JSValue& self, const Args&, const Args&) {
    const auto basePrototype = nativeLightsNodeConstructor().get("prototype");
    const auto baseKey = basePrototype.get("customCacheKey").call(self);

    std::vector<std::string> names;
    for (const auto& name : self.get("_dataNodes").ownPropertyNames()) names.push_back(name);
    std::sort(names.begin(), names.end());

    auto values = JSValue::array();
    values.set(values.length(), baseKey);
    for (const auto& name : names) {
        values.set(values.length(), nativeNodeUtilsBinding("hashString").call({}, {name}));
    }
    const auto result = nativeNodeUtilsBinding("hashArray").call({}, {values});
    values.set("length", JSValue(0.0));
    return result;
}

JSValue setupLightsNode(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto parent = nativeLightsNodeConstructor().get("prototype").get("setupLightsNode");
    auto lightNodes = parent.call(self, {builder});
    for (const auto& name : self.get("_dataNodes").ownPropertyNames()) {
        lightNodes.set(lightNodes.length(), self.get("_dataNodes").get(name));
    }
    return lightNodes;
}

JSValue setLights(const JSValue& self, const Args& args, const Args&) {
    const auto lights = arg(args, 0, JSValue::array());
    auto builtinLights = self.get("_builtinLights");
    builtinLights.set("length", JSValue(0.0));
    auto lightsByType = JSValue::object(nullptr);

    const auto count = lights.length();
    for (unsigned i = 0; i < count; ++i) {
        const auto light = lights.get(JSValue(static_cast<double>(i)));
        const auto name = typeName(light);
        if (!isBatchable(light, name)) {
            builtinLights.set(builtinLights.length(), light);
            continue;
        }

        auto typeLights = lightsByType.get(name);
        if (typeLights.isUndefined()) {
            typeLights = JSValue::array();
            lightsByType.set(name, typeLights);
        }
        typeLights.set(typeLights.length(), light);
    }

    auto dataNodes = self.get("_dataNodes");
    for (const auto& name : lightsByType.ownPropertyNames()) {
        if (!dataNodes.has(name)) {
            const auto constructor = dataNodeConstructor(name);
            if (name == "AmbientLight") {
                dataNodes.set(name, constructor.construct());
            } else {
                const auto maxProperty = name == "DirectionalLight"
                                             ? "maxDirectionalLights"
                                             : name == "PointLight" ? "maxPointLights"
                                             : name == "SpotLight" ? "maxSpotLights"
                                                                   : "maxHemisphereLights";
                dataNodes.set(name, constructor.construct({self.get(maxProperty)}));
            }
        }
    }

    for (const auto& name : dataNodes.ownPropertyNames()) {
        const auto typeLights = lightsByType.get(name);
        const auto value = typeLights.isUndefined() ? JSValue::array() : typeLights;
        invoke(dataNodes.get(name), "setLights")({value});
    }

    const auto parent = nativeLightsNodeConstructor().get("prototype").get("setLights");
    return parent.call(self, {lights});
}

JSValue getBuiltinLights(const JSValue& self, const Args&, const Args&) {
    return self.get("_builtinLights");
}

JSValue hasLights(const JSValue& self, const Args&, const Args&) {
    return JSValue(self.get("_builtinLights").length() > 0 ||
                   self.get("_dataNodes").ownPropertyNames().size() > 0);
}

JSValue dynamicLightsFactory(const JSValue&, const Args& args, const Args& captures) {
    const auto options = arg(args, 0, JSValue::object());
    return captures[0].construct({options});
}

}  // namespace

JSValue nativeDynamicLightsNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "DynamicLightsNode module");

    nativeLightsNodeModule();
    nativeNodeUtils();
    nativeAmbientLightDataNodeModule();
    nativeDirectionalLightDataNodeModule();
    nativeHemisphereLightDataNodeModule();
    nativePointLightDataNodeModule();
    nativeSpotLightDataNodeModule();

    const auto base = nativeLightsNodeConstructor();
    const auto ctor = makeClass(
        "DynamicLightsNode", 1, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            const auto options = arg(args, 0, JSValue::object());
            auto self = superConstruct(target, captures, {});
            maxCountFor(self, options, "maxDirectionalLights", 8.0);
            maxCountFor(self, options, "maxPointLights", 16.0);
            maxCountFor(self, options, "maxSpotLights", 16.0);
            maxCountFor(self, options, "maxHemisphereLights", 4.0);
            self.set("_builtinLights", JSValue::array());
            self.set("_dataNodes", JSValue::object(nullptr));
            return self;
        },
        {}, "", "");

    auto prototype = ctor.get("prototype");
    method(prototype, "customCacheKey", 0, customCacheKey, {}, "");
    method(prototype, "setupLightsNode", 1, setupLightsNode, {}, "");
    method(prototype, "setLights", 1, setLights, {}, "");
    method(prototype, "getBuiltinLights", 0, getBuiltinLights, {}, "");
    JSPropertyDescriptor hasLightsDescriptor;
    hasLightsDescriptor.configurable = true;
    hasLightsDescriptor.getter = JSValue::function(hasLights, {}, "get hasLights", 0);
    prototype.defineProperty("hasLights", hasLightsDescriptor);

    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "dynamicLights", JSValue::function(dynamicLightsFactory, {ctor}, "dynamicLights", 0));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeDynamicLightsNodeBinding(const std::string& name) {
    return nativeDynamicLightsNodeModule().get(name);
}

JSValue nativeDynamicLightsNodeConstructor() {
    return nativeDynamicLightsNodeBinding("default");
}

JSValue nativeDynamicLightsFactory() {
    return nativeDynamicLightsNodeBinding("dynamicLights");
}
