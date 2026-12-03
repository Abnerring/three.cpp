#include "lighting/ClusteredLighting.h"

#include "nodes/utils/UtilityNodeRuntime.h"
#include "tsl/lighting/ClusteredLightsNode.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = superConstruct(target, captures);
    self.set("maxLights", arg(args, 0, 1024));
    self.set("tileSize", arg(args, 1, 32));
    self.set("zSlices", arg(args, 2, 24));
    self.set("maxLightsPerCluster", arg(args, 3, 64));
    return self;
}

JSValue createNode(const JSValue& self, const Args& args, const Args&) {
    const auto node = nativeClusteredLightsNodeConstructor().construct({
        self.get("maxLights"), self.get("tileSize"), self.get("zSlices"), self.get("maxLightsPerCluster")});
    return invoke(node, "setLights")({arg(args, 0, JSValue::array())});
}
}

JSValue nativeClusteredLightingModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    auto module = JSValue::object();
    auto holder = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor(construct, {holder}, "ClusteredLighting", 0);
    holder.set("constructor", ctor);
    const auto base = nativeLightingConstructor();
    ctor.setPrototype(base);
    auto prototype = ctor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    JSPropertyDescriptor method;
    method.value = JSValue::function(createNode, {}, "createNode", 0);
    method.writable = method.configurable = true;
    prototype.defineProperty("createNode", method);
    module.set("ClusteredLighting", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeClusteredLightingBinding(const std::string& name) { return nativeClusteredLightingModule().get(name); }
JSValue nativeClusteredLightingConstructor() { return nativeClusteredLightingBinding("ClusteredLighting"); }
