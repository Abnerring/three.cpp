#include "renderers/common/Lighting.h"

#include "core/JSGlobal.h"
#include "nodes/lighting/LightsNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue construct(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    self.set("enabled", true);
    self.set("_cache", JSValue::array());
    self.set("_lightsNodeMap", nativeGlobalBinding("WeakMap").construct());
    return self;
}

JSValue createNode(const JSValue&, const Args& args, const Args&) {
    const auto node = nativeLightsNodeConstructor().construct();
    return invoke(node, "setLights")({arg(args, 0, JSValue::array())});
}

JSValue getNode(const JSValue& self, const Args& args, const Args& captures) {
    const auto scene = arg(args, 0);
    if (!scene.get("isScene").strictEquals(true) && !scene.get("isGroup").strictEquals(true))
        return captures[0];
    const auto map = self.get("_lightsNodeMap");
    auto node = invoke(map, "get")({scene});
    if (node.isUndefined()) {
        node = invoke(self, "createNode")();
        invoke(map, "set")({scene, node});
    }
    return node;
}

JSValue beginRender(const JSValue& self, const Args& args, const Args&) {
    const auto node = invoke(self, "getNode")({arg(args, 0)});
    invoke(self.get("_cache"), "push")({invoke(node, "getLights")()});
    return {};
}

JSValue finishRender(const JSValue& self, const Args& args, const Args&) {
    const auto node = invoke(self, "getNode")({arg(args, 0)});
    invoke(node, "setLights")({invoke(self.get("_cache"), "pop")()});
    return {};
}
}

JSValue nativeLightingModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    auto module = JSValue::object();
    const auto ctor = JSValue::constructor(construct, {}, "Lighting", 0);
    auto prototype = ctor.get("prototype");
    const auto define = [&](const char* name, unsigned length, JSValue::NativeFunction fn,
                            const Args& captures = {}) {
        JSPropertyDescriptor method;
        method.value = JSValue::function(fn, captures, name, length);
        method.writable = method.configurable = true;
        prototype.defineProperty(name, method);
    };
    define("createNode", 0, createNode);
    define("getNode", 1, getNode, {nativeLightsNodeConstructor().construct()});
    define("beginRender", 1, beginRender);
    define("finishRender", 1, finishRender);
    module.set("default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeLightingBinding(const std::string& name) { return nativeLightingModule().get(name); }
JSValue nativeLightingConstructor() { return nativeLightingBinding("default"); }
