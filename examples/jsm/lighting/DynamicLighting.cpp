#include "lighting/DynamicLighting.h"

#include "core/JSWeakMap.h"
#include "nodes/lighting/LightsNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "tsl/lighting/DynamicLightsNode.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = superConstruct(target, captures);
    auto options = JSValue::object();
    options.set("maxDirectionalLights", 8);
    options.set("maxPointLights", 16);
    options.set("maxSpotLights", 16);
    options.set("maxHemisphereLights", 4);
    const auto overrides = arg(args, 0);
    if (!overrides.isUndefined() && !overrides.isNull()) {
        const auto source = overrides.toObject();
        for (const auto& key : source.ownPropertyKeys()) {
            const auto descriptor = source.getOwnPropertyDescriptor(key);
            if (descriptor && descriptor->enumerable.value_or(false)) {
                JSPropertyDescriptor value;
                value.value = source.get(key);
                value.writable = value.enumerable = value.configurable = true;
                options.defineProperty(key, value);
            }
        }
    }
    self.set("options", options);
    self.set("_nodes", createNativeWeakMap());
    return self;
}

JSValue createNode(const JSValue& self, const Args& args, const Args&) {
    const auto node = nativeDynamicLightsNodeConstructor().construct({self.get("options")});
    return invoke(node, "setLights")({arg(args, 0, JSValue::array())});
}

JSValue getNode(const JSValue& self, const Args& args, const Args& captures) {
    const auto scene = arg(args, 0);
    if (scene.get("isQuadMesh").toBoolean()) return captures[0];
    const auto nodes = self.get("_nodes");
    auto node = invoke(nodes, "get")({scene});
    if (node.isUndefined()) {
        node = invoke(self, "createNode")();
        invoke(nodes, "set")({scene, node});
    }
    return node;
}
}

JSValue nativeDynamicLightingModule() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    auto module = JSValue::object();
    auto holder = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor(construct, {holder}, "DynamicLighting", 0);
    holder.set("constructor", ctor);
    const auto base = nativeLightingConstructor();
    ctor.setPrototype(base);
    auto prototype = ctor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    JSPropertyDescriptor method;
    method.writable = method.configurable = true;
    method.value = JSValue::function(createNode, {}, "createNode", 0);
    prototype.defineProperty("createNode", method);
    method.value = JSValue::function(getNode, {nativeLightsNodeConstructor().construct()}, "getNode", 1);
    prototype.defineProperty("getNode", method);
    own(module, "default", ctor);
    own(module, "DynamicLighting", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeDynamicLightingBinding(const std::string& name) { return nativeDynamicLightingModule().get(name); }
JSValue nativeDynamicLightingConstructor() { return nativeDynamicLightingBinding("DynamicLighting"); }
