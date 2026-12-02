#include "capabilities/WebGL.h"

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

JSValue hostCanvas() {
    const auto document = nativeControlsHostBinding("document");
    return document.get("createElement").call(document, {"canvas"});
}

bool hasWebGL2Context() {
    try {
        const auto window = nativeControlsHostBinding("window");
        if (!window.get("WebGL2RenderingContext").toBoolean()) return false;
        const auto canvas = hostCanvas();
        return canvas.get("getContext").call(canvas, {"webgl2"}).toBoolean();
    } catch (...) {
        return false;
    }
}

JSValue isWebGL2Available(const JSValue&, const Args&, const Args&) {
    return hasWebGL2Context();
}

JSValue isColorSpaceAvailable(const JSValue&, const Args& args, const Args&) {
    try {
        const auto colorSpace = args.empty() ? JSValue{} : args[0];
        const auto window = nativeControlsHostBinding("window");
        if (!window.get("WebGL2RenderingContext").toBoolean()) return false;
        const auto canvas = hostCanvas();
        auto context = canvas.get("getContext").call(canvas, {"webgl2"});
        context.set("drawingBufferColorSpace", colorSpace);
        return context.get("drawingBufferColorSpace").strictEquals(colorSpace);
    } catch (...) {
        return false;
    }
}

JSValue errorMessage(const JSValue&, const Args& args, const Args&) {
    const int version = args.empty() ? 2 : static_cast<int>(args[0].toNumber());
    const std::string name = version == 1 ? "WebGL" : "WebGL 2";
    bool contextAvailable = false;
    try {
        const auto window = nativeControlsHostBinding("window");
        contextAvailable = window.get(version == 1 ? "WebGLRenderingContext" : "WebGL2RenderingContext").toBoolean();
    } catch (...) {
        contextAvailable = false;
    }

    auto message = JSValue::object();
    message.set("id", "webglmessage");
    auto style = JSValue::object();
    style.set("fontFamily", "monospace");
    style.set("fontSize", "13px");
    style.set("fontWeight", "normal");
    style.set("textAlign", "center");
    style.set("background", "#fff");
    style.set("color", "#000");
    style.set("padding", "1.5em");
    style.set("width", "400px");
    style.set("margin", "5em auto 0");
    message.set("style", style);
    auto html = std::string("Your ") + (contextAvailable ? "graphics card" : "browser") +
        " does not seem to support <a href=\"http://khronos.org/webgl/wiki/Getting_a_WebGL_Implementation\" style=\"color:#000\">" +
        name + "</a>";
    message.set("innerHTML", html);
    return message;
}

JSValue constructorBody(const JSValue& receiver, const Args&, const Args&) {
    auto target = receiver;
    target.set("isWebGL", true);
    return {};
}

JSValue makeMethod(const char* name, unsigned arity, JSValue::NativeFunction callback) {
    return JSValue::function(callback, {}, name, arity);
}
} // namespace

JSValue nativeWebGLModule() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isObject()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "WebGL capability module");

    auto constructor = JSValue::builtinConstructor(constructorBody, {}, "WebGL", 0);
    constructor.setFunctionSourceText("class WebGL {}");
    own(constructor, "isWebGL2Available", makeMethod("isWebGL2Available", 0, isWebGL2Available));
    own(constructor, "isColorSpaceAvailable", makeMethod("isColorSpaceAvailable", 1, isColorSpaceAvailable));
    own(constructor, "getWebGL2ErrorMessage", makeMethod("getWebGL2ErrorMessage", 0, [](const JSValue&, const Args&, const Args&) {
        return errorMessage({}, {2}, {});
    }));

    auto module = JSValue::object(nullptr);
    own(module, "WebGL", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeWebGLBinding(const std::string& name) {
    return nativeWebGLModule().get(name);
}

JSValue nativeWebGLConstructor() {
    return nativeWebGLBinding("WebGL");
}
