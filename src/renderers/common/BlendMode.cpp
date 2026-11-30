#include "renderers/common/BlendMode.h"

#include "../../constants.h"
#include "renderers/common/BlendModeSource.inc"

namespace {
using Args = std::vector<JSValue>;

constexpr const char* fields[] = {
    "blending", "blendSrc", "blendDst", "blendEquation",
    "blendSrcAlpha", "blendDstAlpha", "blendEquationAlpha", "premultiplyAlpha"
};

JSValue initialize(const JSValue& receiver, const Args& args, const Args&) {
    auto mode = receiver;
    mode.set("blending", args.empty() || args[0].isUndefined() ? JSValue(NormalBlending) : args[0]);
    mode.set("blendSrc", SrcAlphaFactor);
    mode.set("blendDst", OneMinusSrcAlphaFactor);
    mode.set("blendEquation", AddEquation);
    mode.set("blendSrcAlpha", nullptr);
    mode.set("blendDstAlpha", nullptr);
    mode.set("blendEquationAlpha", nullptr);
    mode.set("premultiplyAlpha", false);
    return {};
}

JSValue copy(const JSValue& receiver, const Args& args, const Args&) {
    auto mode = receiver;
    const auto source = args.empty() ? JSValue{} : args[0];
    for (const auto* field : fields) mode.set(field, source.get(field));
    return mode;
}

JSValue clone(const JSValue& mode, const Args&, const Args&) {
    const auto result = mode.get("constructor").construct();
    return result.get("copy").call(result, {mode});
}

void defineMethod(JSValue prototype, const char* name, JSValue::NativeFunction callback,
                  unsigned arity, const char* source) {
    auto method = JSValue::function(callback, {}, name, arity);
    method.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
}

JSValue nativeBlendModeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;

    auto constructor = JSValue::constructor(initialize, {}, "BlendMode", 0);
    constructor.setFunctionSourceText(BlendModeSource::BlendMode);
    auto prototype = constructor.get("prototype");
    defineMethod(prototype, "copy", copy, 1, BlendModeSource::copy);
    defineMethod(prototype, "clone", clone, 0, BlendModeSource::clone);

    auto module = JSValue::object(nullptr);
    module.set("default", constructor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeBlendModeBinding(const std::string& name) {
    return nativeBlendModeModule().get(name);
}

JSValue nativeBlendModeConstructor() {
    return nativeBlendModeBinding("default");
}
