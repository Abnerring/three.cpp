// Pinned src/renderers/common/ReadbackBuffer.js SHA-256: bb93f8dd08e6513a3fb929851a7979245f5576086049e98cecd35fd46548f78d
#include "renderers/common/ReadbackBuffer.h"

#include "core/EventDispatcher.h"

namespace {
using Args = std::vector<JSValue>;

JSValue dispatch(const JSValue& self, const Args&, const Args& captures) {
    const auto dispatchEvent = self.get("dispatchEvent");
    auto event = JSValue::object();
    JSPropertyDescriptor type;
    type.value = captures[0];
    type.writable = type.enumerable = type.configurable = true;
    event.defineProperty("type", type);
    dispatchEvent.call(self, {event});
    return {};
}
}

JSValue nativeReadbackBufferConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isConstructible()) return *existing;

    const auto base = EventDispatcher::runtimeConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(+[](const JSValue& target, const Args& args,
                                                       const Args& captures) -> JSValue {
        auto self = captures[0].get("constructor").getPrototype().construct({}, target);
        self.set("name", "");
        self.set("buffer", nullptr);
        self.set("maxByteLength", args.empty() ? JSValue{} : args[0]);
        self.set("isReadbackBuffer", true);
        self.set("_mapped", false);
        return self;
    }, {holder}, "ReadbackBuffer", 1);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    for (const auto* name : {"release", "dispose"}) {
        JSPropertyDescriptor method;
        method.value = JSValue::function(dispatch, {name}, name, 0);
        method.writable = method.configurable = true;
        prototype.defineProperty(name, method);
    }
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

JSValue nativeReadbackBufferModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;

    auto module = JSValue::object();
    JSPropertyDescriptor binding;
    binding.value = nativeReadbackBufferConstructor();
    binding.writable = binding.enumerable = binding.configurable = true;
    module.defineProperty("default", binding);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeReadbackBufferBinding(const std::string& name) {
    return name == "default" ? nativeReadbackBufferConstructor() : JSValue{};
}
