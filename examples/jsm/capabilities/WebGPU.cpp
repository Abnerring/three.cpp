#include "capabilities/WebGPU.h"

#include "extras/ControlsHost.h"

#include <string>

namespace {
using Args = std::vector<JSValue>;

void own(JSValue object, const JSValue& key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(key, descriptor);
}

bool queryAvailability() {
    try {
        const auto window = nativeControlsHostBinding("window");
        const auto navigator = window.get("navigator");
        const auto gpu = navigator.get("gpu");
        if (!gpu.toBoolean()) return false;
        if (!window.get("requestAnimationFrame").toBoolean() && !gpu.get("requestAdapter").isCallable()) return false;
        if (!gpu.get("requestAdapter").isCallable()) return false;
        return gpu.get("requestAdapter").call(gpu, {}).toBoolean();
    } catch (...) {
        return false;
    }
}

JSValue isAvailable(const JSValue&, const Args&, const Args& captures) {
    return captures[0];
}

JSValue getErrorMessage(const JSValue&, const Args&, const Args&) {
    auto element = JSValue::object();
    element.set("id", "webgpumessage");
    auto style = JSValue::object();
    style.set("fontFamily", "monospace");
    style.set("fontSize", "13px");
    style.set("fontWeight", "normal");
    style.set("textAlign", "center");
    style.set("background", "#fff");
    style.set("color", "#000");
    style.set("padding", "1.5em");
    style.set("maxWidth", "400px");
    style.set("margin", "5em auto 0");
    element.set("style", style);
    element.set("innerHTML", "Your browser does not support <a href=\"https://gpuweb.github.io/gpuweb/\" style=\"color:blue\">WebGPU</a> yet");
    return element;
}

JSValue constructorBody(const JSValue&, const Args&, const Args&) { return {}; }
} // namespace

JSValue nativeWebGPUModule() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isObject()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "WebGPU capability module");
    const bool available = queryAvailability();
    auto constructor = JSValue::builtinConstructor(constructorBody, {}, "WebGPU", 0);
    constructor.setFunctionSourceText("class WebGPU {}");
    auto availableFunction = JSValue::function(isAvailable, {JSValue(available)}, "isAvailable", 0);
    auto errorFunction = JSValue::function(getErrorMessage, {}, "getErrorMessage", 0);
    own(constructor, "isAvailable", availableFunction);
    own(constructor, "getErrorMessage", errorFunction);
    auto module = JSValue::object(nullptr);
    own(module, "WebGPU", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeWebGPUBinding(const std::string& name) {
    return nativeWebGPUModule().get(name);
}

JSValue nativeWebGPUConstructor() {
    return nativeWebGPUBinding("WebGPU");
}
