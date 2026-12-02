// Port of the idle XRManager state from three.js 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/XRManager.h"

#include "cameras/ArrayCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "core/EventDispatcher.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "core/JSModuleObject.h"
#include "core/JSPromise.h"
#include "math/Vector2.h"
#include "math/Vector4.h"
#include "utils.h"

namespace {
using Args = std::vector<JSValue>;

JSValue argument(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

JSValue eyeCamera() {
    auto camera = nativePerspectiveCameraConstructor().construct();
    camera.set("viewport", nativeVector4Constructor().construct());
    camera.set("matrixWorldAutoUpdate", false);
    return camera;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures.front().get("constructor").getPrototype();
    auto self = base.construct({}, newTarget);
    self.set("enabled", false);
    self.set("isPresenting", false);
    self.set("cameraAutoUpdate", true);
    self.set("_renderer", argument(args, 0));
    self.set("_cameraL", eyeCamera());
    self.set("_cameraR", eyeCamera());
    auto cameras = JSValue::array(2);
    cameras.set("0", self.get("_cameraL"));
    cameras.set("1", self.get("_cameraR"));
    self.set("_cameras", cameras);
    self.set("_cameraXR", nativeArrayCameraConstructor().construct());
    self.set("_currentDepthNear", nullptr);
    self.set("_currentDepthFar", nullptr);
    self.set("_controllers", JSValue::array());
    self.set("_controllerInputSources", JSValue::array());
    self.set("_xrRenderTarget", nullptr);
    self.set("_layers", JSValue::array());
    self.set("_sessionUsesLayers", false);
    const auto global = nativeGlobalObject();
    self.set("_supportsGlBinding", !global.get("XRWebGLBinding").isUndefined());
    self.set("_supportsWebGPUBinding", !global.get("XRGPUBinding").isUndefined());
    self.set("_gl", nullptr);
    self.set("_currentAnimationContext", nullptr);
    self.set("_currentAnimationLoop", nullptr);
    self.set("_currentPixelRatio", nullptr);
    self.set("_currentSize", nativeVector2Constructor().construct());
    self.set("_currentCameraSettings", nullptr);
    self.set("_referenceSpace", nullptr);
    self.set("_referenceSpaceType", "local-floor");
    self.set("_customReferenceSpace", nullptr);
    self.set("_framebufferScaleFactor", 1);
    self.set("_foveation", 1);
    self.set("_session", nullptr);
    self.set("_glBaseLayer", nullptr);
    self.set("_glBinding", nullptr);
    self.set("_webgpuBinding", nullptr);
    self.set("_glProjLayer", nullptr);
    self.set("_xrFrame", nullptr);
    self.set("_supportsLayers", self.get("_supportsGlBinding").toBoolean() &&
             nativeGlobalBinding("XRWebGLBinding").get("prototype").has("createProjectionLayer"));
    const auto multiview = argument(args, 1);
    self.set("_useMultiviewIfPossible", multiview.isUndefined() ? JSValue(false) : multiview);
    self.set("_useMultiview", false);
    return self;
}

JSValue getField(const JSValue& self, const Args&, const Args& fields) {
    return self.get(fields[0]);
}

JSValue setField(const JSValue& receiver, const Args& args, const Args& fields) {
    auto self = receiver;
    self.set(fields[0], argument(args, 0));
    if (fields.size() > 1 && self.get("isPresenting").strictEquals(true))
        ThreeUtils::warn({fields[1]});
    return {};
}

JSValue setFoveation(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto value = argument(args, 0);
    self.set("_foveation", value);
    if (!self.get("_glProjLayer").isNull())
        self.get("_glProjLayer").set("fixedFoveation", value);
    if (!self.get("_glBaseLayer").isNull() && !self.get("_glBaseLayer").get("fixedFoveation").isUndefined())
        self.get("_glBaseLayer").set("fixedFoveation", value);
    return {};
}

JSValue getReferenceSpace(const JSValue& self, const Args&, const Args&) {
    const auto custom = self.get("_customReferenceSpace");
    return custom.toBoolean() ? custom : self.get("_referenceSpace");
}

JSValue getEnvironmentBlendMode(const JSValue& self, const Args&, const Args&) {
    if (self.get("_session").isNull()) return {};
    return self.get("_session").get("environmentBlendMode");
}

JSValue getBaseLayer(const JSValue& self, const Args&, const Args&) {
    return self.get("_glProjLayer").isNull() ? self.get("_glBaseLayer") : self.get("_glProjLayer");
}

JSValue getBinding(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    if (self.get("_glBinding").isNull() && self.get("_supportsGlBinding").toBoolean()) {
        const auto constructor = nativeGlobalBinding("XRWebGLBinding");
        self.set("_glBinding", constructor.construct({self.get("_session"), self.get("_gl")}));
    }
    return self.get("_glBinding");
}

JSValue getWebGPUBinding(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    if (self.get("_webgpuBinding").isNull() && self.get("_supportsWebGPUBinding").toBoolean()) {
        const auto constructor = nativeGlobalObject().get("XRGPUBinding");
        self.set("_webgpuBinding", constructor.construct({self.get("_session"), self.get("_renderer").get("backend").get("device")}));
    }
    return self.get("_webgpuBinding");
}

JSValue foveateBoundTexture(const JSValue& self, const Args& args, const Args&) {
    auto target = argument(args, 0);
    if (target.isNull() || !target.get("isPostProcessingRenderTarget").strictEquals(true)) return {};
    if (!self.get("isPresenting").strictEquals(true) || self.get("_glProjLayer").isNull()) return {};
    const auto backend = self.get("_renderer").get("backend");
    if (backend.isUndefined() || !backend.get("isWebGLBackend").strictEquals(true)) return {};
    if (backend.get("state").isNull()) return {};
    const auto output = call(self.get("_renderer"), "getOutputRenderTarget");
    if (output.isNull() || !output.get("isXRRenderTarget").strictEquals(true)) return {};
    const auto binding = call(self, "getBinding");
    if (binding.isNull() || !binding.get("foveateBoundTexture").isCallable()) return {};

    call(self.get("_renderer").get("_textures"), "updateRenderTarget", {target});
    const auto getTexture = backend.get("get");
    const auto texture = getTexture.call(backend, {target.get("texture")});
    const auto gpuTexture = texture.get("textureGPU");
    const auto textureType = texture.get("glTextureType");
    if (gpuTexture.isUndefined() || textureType.isUndefined()) return {};
    if (target.get("_xrFoveationTextureGPU").strictEquals(gpuTexture)) return {};
    target.set("_xrFoveationTextureGPU", gpuTexture);

    call(backend.get("state"), "bindTexture", {textureType, gpuTexture});
    std::exception_ptr warningFailure;
    try {
        const auto foveate = binding.get("foveateBoundTexture");
        foveate.call(binding, {textureType, call(self, "getFoveation")});
    } catch (...) {
        try {
            const auto error = nativeExceptionValue(std::current_exception());
            const auto name = error.get("name").toString();
            const auto message = error.get("message").toString();
            ThreeUtils::warnOnce({"XRManager: Unable to foveate bound XR post-processing texture. " + name + ": " + message});
        } catch (...) {
            warningFailure = std::current_exception();
        }
    }
    call(backend.get("state"), "unbindTexture");
    if (warningFailure) std::rethrow_exception(warningFailure);
    return {};
}

JSValue disposeWebGPUSession(const JSValue& self, const Args&, const Args&) {
    const auto renderer = self.get("_renderer");
    const auto backend = renderer.get("backend");
    const auto target = self.get("_xrRenderTarget");
    if (target.isNull() || !backend.get("isWebGPUBackend").strictEquals(true)) return {};
    if (renderer.get("_renderContexts").toBoolean() && renderer.get("_renderContexts").get("dispose").toBoolean())
        call(renderer.get("_renderContexts"), "dispose");
    call(target, "dispose");
    auto textures = getJSIterator(target.get("textures"));
    while (const auto texture = stepJSIterator(textures)) {
        try {
            if (call(backend, "has", {*texture}).toBoolean()) call(backend, "destroyTexture", {*texture});
        } catch (...) {
            closeJSIterator(textures, std::current_exception());
        }
    }
    call(backend, "delete", {target});
    return {};
}

JSValue updateCamera(const JSValue& self, const Args&, const Args&) {
    if (self.get("_session").isNull()) return {};
    throw JSTypeError("XRManager: Updating an active XR camera requires a presentation host.");
}
} // namespace

JSValue nativeXRManagerConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "XRManager");
    const auto base = EventDispatcher::runtimeConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {holder}, "XRManager", 1);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    auto define = [&](const char* name, int length, JSValue::NativeFunction body, const Args& fields = {}) {
        JSPropertyDescriptor descriptor;
        descriptor.value = JSValue::function(body, fields, name, length);
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    define("getFoveation", 0, getField, {"_foveation"});
    define("setFoveation", 1, setFoveation);
    define("getFramebufferScaleFactor", 0, getField, {"_framebufferScaleFactor"});
    define("setFramebufferScaleFactor", 1, setField,
           {"_framebufferScaleFactor", "XRManager: Cannot change framebuffer scale while presenting."});
    define("getReferenceSpaceType", 0, getField, {"_referenceSpaceType"});
    define("setReferenceSpaceType", 1, setField,
           {"_referenceSpaceType", "XRManager: Cannot change reference space type while presenting."});
    define("getReferenceSpace", 0, getReferenceSpace);
    define("setReferenceSpace", 1, setField, {"_customReferenceSpace"});
    define("getCamera", 0, getField, {"_cameraXR"});
    define("getEnvironmentBlendMode", 0, getEnvironmentBlendMode);
    define("getBaseLayer", 0, getBaseLayer);
    define("getBinding", 0, getBinding);
    define("foveateBoundTexture", 1, foveateBoundTexture);
    define("getWebGPUBinding", 0, getWebGPUBinding);
    define("_disposeWebGPUSession", 0, disposeWebGPUSession);
    define("getFrame", 0, getField, {"_xrFrame"});
    define("useMultiview", 0, getField, {"_useMultiview"});
    define("getSession", 0, getField, {"_session"});
    define("updateCamera", 1, updateCamera);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
