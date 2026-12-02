#pragma once

#include "lights/SpotLight.h"

namespace WebGPULightDetail {
inline JSValue spotLightClass(JSWeakValue& cache, const char* name, const char* field) {
    using Args = std::vector<JSValue>;
    if (auto ctor = cache.lock(); ctor && ctor->isConstructible()) return *ctor;
    auto home = JSValue::object(nullptr);
    auto base = nativeSpotLightConstructor();
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        Args six = args;
        six.resize(6);
        auto self = captures[0].get("ctor").getPrototype().construct(six, target);
        self.set(captures[1], nullptr);
        return self;
    }, {home, field}, name, 6);
    home.set("ctor", ctor);
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor copy;
    copy.writable = copy.configurable = true;
    copy.value = JSValue::function([](const JSValue& receiver, const Args& args, const Args& captures) {
        auto self = receiver;
        const auto source = args.empty() ? JSValue{} : args[0];
        const auto inherited = captures[0].getPrototype();
        inherited.get("copy", self).call(self, {source, args.size() > 1 ? args[1] : JSValue{}});
        self.set(captures[1], source.get(captures[1]));
        return self;
    }, {proto, field}, "copy", 2);
    proto.defineProperty("copy", copy);
    ctor.retainForHeapLifetime();
    cache = JSWeakValue(ctor);
    return ctor;
}
} // namespace WebGPULightDetail
