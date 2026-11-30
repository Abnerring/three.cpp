// Pinned examples/jsm/postprocessing/ClearPass.js SHA-256: 254707d087749411206691eb9b5fa27f4b7224c8c8ffd42ba87bafbe2267ec75
#include "postprocessing/ClearPass.h"

#include "core/JSModuleObject.h"
#include "math/Color.h"
#include "postprocessing/Pass.h"

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto clearColor = arg(args, 0);
    const auto clearAlpha = arg(args, 1);
    pass.set("needsSwap", false);
    pass.set("clearColor", clearColor.isUndefined() ? JSValue(0) : clearColor);
    pass.set("clearAlpha", clearAlpha.isUndefined() ? JSValue(0) : clearAlpha);
    pass.set("_oldClearColor", captures[1].construct());
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    JSValue oldClearAlpha;
    if (pass.get("clearColor").toBoolean()) {
        renderer.get("getClearColor").call(renderer, {pass.get("_oldClearColor")});
        oldClearAlpha = renderer.get("getClearAlpha").call(renderer);
        renderer.get("setClearColor").call(renderer, {pass.get("clearColor"), pass.get("clearAlpha")});
    }

    renderer.get("setRenderTarget").call(renderer, {
        pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : arg(args, 2)
    });
    renderer.get("clear").call(renderer);

    if (pass.get("clearColor").toBoolean()) {
        renderer.get("setClearColor").call(renderer, {pass.get("_oldClearColor"), oldClearAlpha});
    }
    return {};
}

constexpr auto classSource =
    "class ClearPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new clear pass.\r\n"
    "\t *\r\n"
    "\t * @param {(number|Color|string)} [clearColor=0x000000] - The clear color.\r\n"
    "\t * @param {number} [clearAlpha=0] - The clear alpha.\r\n"
    "\t */\r\n"
    "\tconstructor( clearColor = 0x000000, clearAlpha = 0 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten to disable the swap.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.needsSwap = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The clear color.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {(number|Color|string)}\r\n"
    "\t\t * @default 0x000000\r\n"
    "\t\t */\r\n"
    "\t\tthis.clearColor = clearColor;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The clear alpha.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.clearAlpha = clearAlpha;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the clear operation. This affects the current read or the default framebuffer.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tlet oldClearAlpha;\r\n"
    "\r\n"
    "\t\tif ( this.clearColor ) {\r\n"
    "\r\n"
    "\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\t\toldClearAlpha = renderer.getClearAlpha();\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this.clearColor, this.clearAlpha );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\tif ( this.clearColor ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this._oldClearColor, oldClearAlpha );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tlet oldClearAlpha;\r\n"
    "\r\n"
    "\t\tif ( this.clearColor ) {\r\n"
    "\r\n"
    "\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\t\toldClearAlpha = renderer.getClearAlpha();\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this.clearColor, this.clearAlpha );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\tif ( this.clearColor ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this._oldClearColor, oldClearAlpha );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction body, const char* source) {
    auto function = JSValue::function(body, {}, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeClearPassConstructor() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isConstructible()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "ClearPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeColorConstructor()}, "ClearPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}
