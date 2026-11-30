#include "postprocessing/EffectComposer.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "math/Vector2.h"
#include "postprocessing/MaskPass.h"
#include "postprocessing/ShaderPass.h"
#include "renderers/WebGLRenderTarget.h"
#include "shaders/CopyShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;
using GeometryRuntime::setReference;

// Keep method lookup ahead of argument evaluation, including renderer and pass
// property reads that can call back into the composer.
struct Method {
    JSValue receiver;
    JSValue function;

    Method(JSValue object, const char* name)
        : receiver(std::move(object)), function(receiver.get(name)) {}

    JSValue operator()(const Args& args = {}) const {
        return function.call(receiver, args);
    }
};

JSValue scaled(const JSValue& self, const char* dimension) {
    const auto size = self.get(dimension);
    return binary("*", size, self.get("_pixelRatio"));
}

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback) {
    JSPropertyDescriptor descriptor;
    descriptor.value = JSValue::function(callback, {}, name, arity);
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

JSValue nowMilliseconds() {
    return Method(nativeGlobalBinding("performance"), "now")();
}

// Timer's managed facade exposes the same properties and methods to a pass or
// caller while using the existing native performance clock.
JSValue timerConstructor() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;

    auto constructor = JSValue::constructor(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        setReference(self, "_previousTime", 0);
        setReference(self, "_currentTime", 0);
        setReference(self, "_startTime", nowMilliseconds());
        setReference(self, "_delta", 0);
        setReference(self, "_elapsed", 0);
        setReference(self, "_timescale", 1);
        setReference(self, "_document", nullptr);
        setReference(self, "_pageVisibilityHandler", nullptr);
        return {};
    }, {}, "Timer", 0);
    const auto prototype = constructor.get("prototype");
    method(prototype, "connect", 1, +[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        const auto document = arg(args, 0);
        setReference(self, "_document", document);
        if (!document.get("hidden").isUndefined()) {
            const auto handler = JSValue::function(+[](const JSValue& owner, const Args&, const Args&) -> JSValue {
                if (owner.get("_document").get("hidden").strictEquals(false)) {
                    Method(owner, "reset")();
                }
                return {};
            }, {}, "handleVisibilityChange").bind(self);
            setReference(self, "_pageVisibilityHandler", handler);
            Method(document, "addEventListener")({"visibilitychange", self.get("_pageVisibilityHandler"), false});
        }
        return {};
    });
    method(prototype, "disconnect", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        if (!self.get("_pageVisibilityHandler").isNull()) {
            Method(self.get("_document"), "removeEventListener")({"visibilitychange", self.get("_pageVisibilityHandler")});
            setReference(self, "_pageVisibilityHandler", nullptr);
        }
        setReference(self, "_document", nullptr);
        return {};
    });
    method(prototype, "getDelta", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        return binary("/", self.get("_delta"), 1000);
    });
    method(prototype, "getElapsed", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        return binary("/", self.get("_elapsed"), 1000);
    });
    method(prototype, "getTimescale", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        return self.get("_timescale");
    });
    method(prototype, "setTimescale", 1, +[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        setReference(self, "_timescale", arg(args, 0));
        return self;
    });
    method(prototype, "reset", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        const auto now = nowMilliseconds();
        setReference(self, "_currentTime", binary("-", now, self.get("_startTime")));
        return self;
    });
    method(prototype, "dispose", 0, +[](const JSValue& self, const Args&, const Args&) -> JSValue {
        Method(self, "disconnect")();
        return {};
    });
    method(prototype, "update", 1, +[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        if (!self.get("_pageVisibilityHandler").isNull() && self.get("_document").get("hidden").strictEquals(true)) {
            setReference(self, "_delta", 0);
        } else {
            setReference(self, "_previousTime", self.get("_currentTime"));
            const auto timestamp = arg(args, 0);
            const auto now = timestamp.isUndefined() ? nowMilliseconds() : timestamp;
            setReference(self, "_currentTime", binary("-", now, self.get("_startTime")));
            const auto current = self.get("_currentTime");
            const auto difference = binary("-", current, self.get("_previousTime"));
            setReference(self, "_delta", binary("*", difference, self.get("_timescale")));
            const auto elapsed = self.get("_elapsed");
            setReference(self, "_elapsed", binary("+", elapsed, self.get("_delta")));
        }
        return self;
    });

    constructor.retainForHeapLifetime();
    cache = JSWeakValue(constructor);
    return constructor;
}

JSValue construct(const JSValue& self, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    auto target = arg(args, 1);
    setReference(self, "renderer", renderer);
    setReference(self, "_pixelRatio", Method(renderer, "getPixelRatio")());
    if (target.isUndefined()) {
        const auto size = Method(renderer, "getSize")({nativeVector2Constructor().construct()});
        setReference(self, "_width", size.get("width"));
        setReference(self, "_height", size.get("height"));
        auto options = JSValue::object();
        own(options, "type", HalfFloatType);
        target = nativeWebGLRenderTargetConstructor().construct({scaled(self, "_width"), scaled(self, "_height"), options});
        setReference(target.get("texture"), "name", "EffectComposer.rt1");
    } else {
        setReference(self, "_width", target.get("width"));
        setReference(self, "_height", target.get("height"));
    }
    setReference(self, "renderTarget1", target);
    setReference(self, "renderTarget2", Method(target, "clone")());
    setReference(self.get("renderTarget2").get("texture"), "name", "EffectComposer.rt2");
    setReference(self, "writeBuffer", self.get("renderTarget1"));
    setReference(self, "readBuffer", self.get("renderTarget2"));
    setReference(self, "renderToScreen", true);
    setReference(self, "passes", JSValue::array());
    setReference(self, "copyPass", nativeShaderPassConstructor().construct({CopyShader::nativeCopyShader().get("CopyShader")}));
    setReference(self.get("copyPass").get("material"), "blending", NoBlending);
    setReference(self, "timer", timerConstructor().construct());
    return {};
}

JSValue swapBuffers(const JSValue& self, const Args&, const Args&) {
    const auto previousRead = self.get("readBuffer");
    setReference(self, "readBuffer", self.get("writeBuffer"));
    setReference(self, "writeBuffer", previousRead);
    return {};
}

JSValue addPass(const JSValue& self, const Args& args, const Args&) {
    const auto pass = arg(args, 0);
    Method(self.get("passes"), "push")({pass});
    Method(pass, "setSize")({scaled(self, "_width"), scaled(self, "_height")});
    return {};
}

JSValue insertPass(const JSValue& self, const Args& args, const Args&) {
    const auto pass = arg(args, 0);
    Method(self.get("passes"), "splice")({arg(args, 1), 0, pass});
    Method(pass, "setSize")({scaled(self, "_width"), scaled(self, "_height")});
    return {};
}

JSValue removePass(const JSValue& self, const Args& args, const Args&) {
    const auto index = Method(self.get("passes"), "indexOf")({arg(args, 0)});
    if (!index.strictEquals(-1)) Method(self.get("passes"), "splice")({index, 1});
    return {};
}

JSValue isLastEnabledPass(const JSValue& self, const Args& args, const Args&) {
    for (auto i = binary("+", arg(args, 0), 1); JSOperators::less(i, self.get("passes").get("length"));
         i = i.toNumber() + 1) {
        if (self.get("passes").get(i).get("enabled").toBoolean()) return false;
    }
    return true;
}

JSValue render(const JSValue& self, const Args& args, const Args&) {
    auto deltaTime = arg(args, 0);
    Method(self.get("timer"), "update")();
    if (deltaTime.isUndefined()) deltaTime = Method(self.get("timer"), "getDelta")();

    const auto currentRenderTarget = Method(self.get("renderer"), "getRenderTarget")();
    bool maskActive = false;
    const auto length = self.get("passes").get("length");
    for (double i = 0; JSOperators::less(i, length); ++i) {
        const auto pass = self.get("passes").get(JSValue(i));
        if (pass.get("enabled").strictEquals(false)) continue;

        const auto renderToScreen = self.get("renderToScreen");
        setReference(pass, "renderToScreen", renderToScreen.toBoolean()
            ? Method(self, "isLastEnabledPass")({i}) : renderToScreen);
        Method(pass, "render")({
            self.get("renderer"), self.get("writeBuffer"), self.get("readBuffer"), deltaTime, maskActive
        });

        if (pass.get("needsSwap").toBoolean()) {
            if (maskActive) {
                const auto context = Method(self.get("renderer"), "getContext")();
                const auto stencil = self.get("renderer").get("state").get("buffers").get("stencil");
                Method(stencil, "setFunc")({context.get("NOTEQUAL"), 1, 0xffffffffu});
                Method(self.get("copyPass"), "render")({
                    self.get("renderer"), self.get("writeBuffer"), self.get("readBuffer"), deltaTime
                });
                Method(stencil, "setFunc")({context.get("EQUAL"), 1, 0xffffffffu});
            }
            Method(self, "swapBuffers")();
        }

        const auto maskPass = nativeMaskPassConstructor();
        if (!maskPass.isUndefined()) {
            if (pass.instanceOf(maskPass)) maskActive = true;
            else if (pass.instanceOf(nativeClearMaskPassConstructor())) maskActive = false;
        }
    }
    Method(self.get("renderer"), "setRenderTarget")({currentRenderTarget});
    return {};
}

JSValue reset(const JSValue& self, const Args& args, const Args&) {
    auto target = arg(args, 0);
    if (target.isUndefined()) {
        const auto size = Method(self.get("renderer"), "getSize")({nativeVector2Constructor().construct()});
        setReference(self, "_pixelRatio", Method(self.get("renderer"), "getPixelRatio")());
        setReference(self, "_width", size.get("width"));
        setReference(self, "_height", size.get("height"));
        target = Method(self.get("renderTarget1"), "clone")();
        Method(target, "setSize")({scaled(self, "_width"), scaled(self, "_height")});
    }
    Method(self.get("renderTarget1"), "dispose")();
    Method(self.get("renderTarget2"), "dispose")();
    setReference(self, "renderTarget1", target);
    setReference(self, "renderTarget2", Method(target, "clone")());
    setReference(self, "writeBuffer", self.get("renderTarget1"));
    setReference(self, "readBuffer", self.get("renderTarget2"));
    return {};
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    setReference(self, "_width", arg(args, 0));
    setReference(self, "_height", arg(args, 1));
    const auto width = scaled(self, "_width");
    const auto height = scaled(self, "_height");
    Method(self.get("renderTarget1"), "setSize")({width, height});
    Method(self.get("renderTarget2"), "setSize")({width, height});
    for (double i = 0; JSOperators::less(i, self.get("passes").get("length")); ++i) {
        Method(self.get("passes").get(JSValue(i)), "setSize")({width, height});
    }
    return {};
}

JSValue setPixelRatio(const JSValue& self, const Args& args, const Args&) {
    setReference(self, "_pixelRatio", arg(args, 0));
    Method(self, "setSize")({self.get("_width"), self.get("_height")});
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    Method(self.get("renderTarget1"), "dispose")();
    Method(self.get("renderTarget2"), "dispose")();
    Method(self.get("copyPass"), "dispose")();
    return {};
}
} // namespace

JSValue nativeEffectComposerModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope initialization(initializing, "EffectComposer");

    const auto constructor = JSValue::constructor(construct, {}, "EffectComposer", 2);
    const auto prototype = constructor.get("prototype");
    method(prototype, "swapBuffers", 0, swapBuffers);
    method(prototype, "addPass", 1, addPass);
    method(prototype, "insertPass", 2, insertPass);
    method(prototype, "removePass", 1, removePass);
    method(prototype, "isLastEnabledPass", 1, isLastEnabledPass);
    method(prototype, "render", 1, render);
    method(prototype, "reset", 1, reset);
    method(prototype, "setSize", 2, setSize);
    method(prototype, "setPixelRatio", 1, setPixelRatio);
    method(prototype, "dispose", 0, dispose);

    auto module = JSValue::object();
    own(module, "EffectComposer", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeEffectComposerBinding(const std::string& name) {
    return nativeEffectComposerModule().get(name);
}

JSValue nativeEffectComposerConstructor() {
    return nativeEffectComposerBinding("EffectComposer");
}
