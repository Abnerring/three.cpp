// Port of the XRManager from three.js 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/XRManager.h"
#include "renderers/common/XRManagerSession.h"
#include "renderers/common/XRManagerLayers.h"

#include "cameras/ArrayCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "core/EventDispatcher.h"
#include "core/RenderTarget.h"
#include "constants.h"
#include "renderers/webxr/WebXRController.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "core/JSModuleObject.h"
#include "core/JSOperators.h"
#include "core/JSPromise.h"
#include "math/MathUtils.h"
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

void ownField(JSValue& object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.enumerable = descriptor.configurable = descriptor.writable = true;
    object.defineProperty(key, descriptor);
}

JSValue controllerAt(const JSValue& self, const Args& args, const Args&) {
    const auto index = argument(args, 0);
    auto controller = self.get("_controllers").get(index);
    if (controller.isUndefined()) {
        controller = nativeWebXRControllerConstructor().construct();
        self.get("_controllers").set(index, controller);
    }
    return controller;
}

JSValue controllerSpace(const JSValue& self, const Args& args, const Args& fields) {
    const auto controller = call(self, "_getController", {argument(args, 0)});
    return call(controller, fields[0].string().c_str());
}

JSValue onSessionEvent(const JSValue& self, const Args& args, const Args&) {
    const auto event = argument(args, 0);
    const auto sources = self.get("_controllerInputSources");
    const auto index = sources.get("indexOf").call(sources, {event.get("inputSource")});
    if (index.strictEquals(-1)) return {};
    const auto controller = self.get("_controllers").get(index);
    if (controller.isUndefined()) return {};

    const auto space = call(self, "getReferenceSpace");
    controller.get("update").call(controller, {event.get("inputSource"), event.get("frame"), space});
    const auto dispatch = controller.get("dispatchEvent");
    auto forwarded = JSValue::object();
    forwarded.set("type", event.get("type"));
    forwarded.set("data", event.get("inputSource"));
    dispatch.call(controller, {forwarded});
    return {};
}

JSValue onInputSourcesChange(const JSValue& self, const Args& args, const Args&) {
    const auto event = argument(args, 0);
    const auto controllers = self.get("_controllers");
    auto sources = self.get("_controllerInputSources");

    for (double i = 0; i < event.get("removed").get("length").toNumber(); ++i) {
        const auto source = event.get("removed").get(JSValue(i));
        const auto index = call(sources, "indexOf", {source});
        if (index.toNumber() >= 0) {
            sources.set(index, nullptr);
            call(controllers.get(index), "disconnect", {source});
        }
    }

    for (double i = 0; i < event.get("added").get("length").toNumber(); ++i) {
        const auto source = event.get("added").get(JSValue(i));
        auto index = call(sources, "indexOf", {source});
        if (index.strictEquals(-1)) {
            for (double slot = 0; slot < controllers.get("length").toNumber(); ++slot) {
                if (slot >= sources.get("length").toNumber()) {
                    call(sources, "push", {source});
                } else if (sources.get(JSValue(slot)).isNull()) {
                    sources.set(JSValue(slot), source);
                } else {
                    continue;
                }
                index = slot;
                break;
            }
            if (index.strictEquals(-1)) break;
        }
        const auto controller = controllers.get(index);
        if (controller.toBoolean()) call(controller, "connect", {source});
    }
    return {};
}

JSValue eyeCamera() {
    auto camera = nativePerspectiveCameraConstructor().construct();
    camera.set("viewport", nativeVector4Constructor().construct());
    camera.set("matrixWorldAutoUpdate", false);
    return camera;
}

JSValue isWebGPUSession(const JSValue& self, const Args&, const Args&) {
    if (!self.get("_renderer").get("backend").get("isWebGPUBackend").strictEquals(true) ||
        self.get("_session").isNull()) return false;
    return call(self.get("_session").get("enabledFeatures"), "includes", {"webgpu"});
}

JSValue validateWebGPUSession(const JSValue& self, const Args&, const Args&) {
    if (!self.get("_renderer").get("backend").get("isWebGPUBackend").strictEquals(true)) return {};
    if (call(self.get("_session").get("enabledFeatures"), "includes", {"webgpu"}).strictEquals(false)) {
        throw JSThrownValue(nativeGlobalBinding("Error").construct({
            "THREE.XRManager: WebGPU XR sessions require the \"webgpu\" session feature. Use VRButtonGPU/XRButton with \"webgpu\" enabled or use a WebGL backend."}));
    }
    return {};
}

JSValue initWebGPUSession(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto result = createNativePromiseCapability();
    try {
        const auto session = argument(args, 0);
        const auto binding = call(self, "getWebGPUBinding");
        const auto createLayer = binding.get("createProjectionLayer");
        auto layerOptions = JSValue::object();
        ownField(layerOptions, "colorFormat", call(binding, "getPreferredColorFormat"));
        const auto layer = createLayer.call(binding, {layerOptions});
        self.set("_glProjLayer", layer);
        auto renderState = JSValue::object(), layers = JSValue::array(1);
        ownField(layers, "0", layer);
        ownField(renderState, "layers", layers);
        call(session, "updateRenderState", {renderState});
        const auto space = session.get("requestReferenceSpace").call(session, {call(self, "getReferenceSpaceType")});
        const auto configureTarget = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto manager = captures[0];
            try {
                manager.set("_referenceSpace", argument(args, 0));
                const auto width = captures[1].get("textureWidth"), height = captures[1].get("textureHeight");
                auto options = JSValue::object();
                ownField(options, "depth", 2);
                ownField(options, "minFilter", LinearFilter);
                ownField(options, "magFilter", LinearFilter);
                ownField(options, "depthBuffer", true);
                ownField(options, "multiview", false);
                ownField(options, "useArrayDepthTexture", true);
                for (const auto* field : {"storeMultisampledColorBuffer", "storeMultisampledDepthBuffer", "storeMultisampledStencilBuffer"})
                    ownField(options, field, false);
                ownField(options, "samples", manager.get("_renderer").get("samples"));
                manager.set("_xrRenderTarget", nativeRenderTargetConstructor().construct({width, height, options}));
                manager.get("_xrRenderTarget").get("texture").set("isArrayTexture", true);
                if (manager.get("_useMultiviewIfPossible").strictEquals(true))
                    ThreeUtils::warnOnce({"THREE.XRManager: WebGPU XR does not support multiview yet. Disabling multiview for this XR session."});
                manager.set("_useMultiview", false);
                captures[2].call({}, {JSValue{}});
            } catch (...) {
                captures[3].call({}, {nativeExceptionValue(std::current_exception())});
            }
            return {};
        }, {self, layer, result.resolve, result.reject});
        awaitNativePromise(space, configureTarget, result.reject);
    } catch (...) {
        result.reject.call({}, {nativeExceptionValue(std::current_exception())});
    }
    return result.promise;
}

JSValue webGPUViewData(const JSValue& self, const Args& args, const Args&) {
    const auto views = argument(args, 0);
    const auto binding = call(self, "getWebGPUBinding");
    auto data = JSValue::object();
    data.set("colorTexture", nullptr);
    data.set("viewDescriptors", JSValue::array());
    data.set("viewports", JSValue::array());
    for (double i = 0; i < views.get("length").toNumber(); ++i) {
        const auto image = binding.get("getViewSubImage").call(binding, {self.get("_glProjLayer"), views.get(JSValue(i))});
        if (data.get("colorTexture").isNull()) data.set("colorTexture", image.get("colorTexture"));
        const auto ports = data.get("viewports");
        ports.get("push").call(ports, {image.get("viewport")});
        if (image.get("getViewDescriptor").toBoolean()) {
            const auto descriptors = data.get("viewDescriptors");
            descriptors.get("push").call(descriptors, {call(image, "getViewDescriptor")});
        }
    }
    return data;
}

void updateView(const JSValue& self, const JSValue& cameraXR, const JSValue& view,
                const JSValue& viewport, double i, bool rebuild) {
    auto camera = self.get("_cameras").get(JSValue(i));
    if (camera.isUndefined()) {
        camera = nativePerspectiveCameraConstructor().construct();
        call(camera.get("layers"), "enable", {i});
        camera.set("viewport", nativeVector4Constructor().construct());
        camera.set("matrixWorldAutoUpdate", false);
        self.get("_cameras").set(JSValue(i), camera);
    }
    const auto matrix = camera.get("matrix");
    matrix.get("fromArray").call(matrix, {view.get("transform").get("matrix")});
    const auto pose = camera.get("matrix");
    pose.get("decompose").call(pose, {camera.get("position"), camera.get("quaternion"), camera.get("scale")});
    const auto projection = camera.get("projectionMatrix");
    projection.get("fromArray").call(projection, {view.get("projectionMatrix")});
    const auto inverse = camera.get("projectionMatrixInverse");
    call(inverse.get("copy").call(inverse, {camera.get("projectionMatrix")}), "invert");
    const auto rectangle = camera.get("viewport");
    rectangle.get("set").call(rectangle, {viewport.get("x"), viewport.get("y"), viewport.get("width"), viewport.get("height")});

    if (i == 0) {
        const auto firstEye = cameraXR.get("matrix");
        firstEye.get("copy").call(firstEye, {camera.get("matrix")});
        const auto poseXR = cameraXR.get("matrix");
        poseXR.get("decompose").call(poseXR, {cameraXR.get("position"), cameraXR.get("quaternion"), cameraXR.get("scale")});
    }
    if (rebuild) call(cameraXR.get("cameras"), "push", {camera});
}

void updateViews(const JSValue& self, const JSValue& cameraXR, const JSValue& renderer,
                 const JSValue& backend, const JSValue& baseLayer, const JSValue& views) {
    const auto data = call(self, "_isWebGPUSession").toBoolean() ? call(self, "_getWebGPUViewData", {views}) : JSValue(nullptr);
    if (!self.get("_glBaseLayer").isNull() && data.isNull())
        backend.get("setXRTarget").call(backend, {baseLayer.get("framebuffer")});

    const auto count = views.get("length");
    const bool rebuild = !count.strictEquals(cameraXR.get("cameras").get("length"));
    if (rebuild) cameraXR.get("cameras").set("length", 0);
    for (double i = 0; i < views.get("length").toNumber(); ++i) {
        const auto view = views.get(JSValue(i));
        JSValue viewport;
        if (!data.isNull()) {
            viewport = data.get("viewports").get(JSValue(i));
        } else if (self.get("_supportsLayers").strictEquals(true)) {
            const auto binding = self.get("_glBinding");
            const auto image = binding.get("getViewSubImage").call(binding, {self.get("_glProjLayer"), view});
            viewport = image.get("viewport");
            if (i == 0) {
                const auto setTextures = backend.get("setXRRenderTargetTextures");
                const auto target = self.get("_xrRenderTarget");
                const auto color = image.get("colorTexture");
                const bool ignoreDepth = self.get("_glProjLayer").get("ignoreDepthValues").toBoolean() && !self.get("_useMultiview").toBoolean();
                setTextures.call(backend, {target, color, ignoreDepth ? JSValue{} : image.get("depthStencilTexture")});
            }
        } else {
            viewport = call(baseLayer, "getViewport", {view});
        }
        updateView(self, cameraXR, view, viewport, i, rebuild);
    }
    if (!data.isNull() && !data.get("colorTexture").isNull())
        backend.get("setXRRenderTargetTextures").call(backend, {self.get("_xrRenderTarget"), data.get("colorTexture"), data.get("viewDescriptors")});
    renderer.get("setOutputRenderTarget").call(renderer, {self.get("_xrRenderTarget")});
    const auto frameBufferTarget = call(renderer, "_getFrameBufferTarget");
    if (!data.isNull()) {
        self.get("_xrRenderTarget").set("samples", frameBufferTarget.isNull() ? renderer.get("samples") : JSValue(0));
        self.get("_xrRenderTarget").set("depthBuffer", frameBufferTarget.isNull());
    }
    call(renderer.get("xr"), "foveateBoundTexture", {frameBufferTarget});
}

JSValue onAnimationFrame(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto frame = argument(args, 1);
    if (frame.isUndefined()) return {};
    const auto cameraXR = self.get("_cameraXR"), renderer = self.get("_renderer");
    const auto backend = renderer.get("backend"), layer = self.get("_glBaseLayer");
    const auto space = call(self, "getReferenceSpace");
    const auto pose = call(frame, "getViewerPose", {space});
    self.set("_xrFrame", frame);
    if (!pose.isNull()) updateViews(self, cameraXR, renderer, backend, layer, pose.get("views"));

    for (double i = 0; i < self.get("_controllers").get("length").toNumber(); ++i) {
        const auto source = self.get("_controllerInputSources").get(JSValue(i));
        const auto controller = self.get("_controllers").get(JSValue(i));
        if (!source.isNull() && !controller.isUndefined()) call(controller, "update", {source, frame, space});
    }
    if (self.get("_currentAnimationLoop").toBoolean()) call(self, "_currentAnimationLoop", {argument(args, 0), frame});
    if (frame.get("detectedPlanes").toBoolean()) {
        const auto dispatch = self.get("dispatchEvent");
        auto event = JSValue::object();
        event.set("type", "planesdetected");
        event.set("data", frame);
        dispatch.call(self, {event});
    }
    self.set("_xrFrame", nullptr);
    return {};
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
    const auto createLayer = JSValue::function(xrCreateLayer, {}, "createXRLayer", 1);
    self.set("_createXRLayer", call(createLayer, "bind", {self}));
    self.set("_gl", nullptr);
    self.set("_currentAnimationContext", nullptr);
    self.set("_currentAnimationLoop", nullptr);
    self.set("_currentPixelRatio", nullptr);
    self.set("_currentSize", nativeVector2Constructor().construct());
    self.set("_currentCameraSettings", nullptr);
    const auto sessionEvent = JSValue::function(onSessionEvent, {}, "onSessionEvent", 1);
    self.set("_onSessionEvent", call(sessionEvent, "bind", {self}));
    const auto sessionEnd = JSValue::function(xrOnSessionEnd, {}, "onSessionEnd", 0);
    self.set("_onSessionEnd", call(sessionEnd, "bind", {self}));
    const auto inputChange = JSValue::function(onInputSourcesChange, {}, "onInputSourcesChange", 1);
    self.set("_onInputSourcesChange", call(inputChange, "bind", {self}));
    const auto animationFrame = JSValue::function(onAnimationFrame, {}, "onAnimationFrame", 2);
    self.set("_onAnimationFrame", call(animationFrame, "bind", {self}));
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
    if (self.get("_webgpuBinding").isNull()) {
        const auto field = self.isProxy() ? std::nullopt : self.getOwnPropertyDescriptor("_session");
        const auto session = field && field->value ? *field->value : JSValue{};
        const auto factory = session.isObject() ? session.getInternalSlot(xrSessionWebGPUBindingSlot) : JSValue{};
        if (factory.isCallable()) {
            self.set("_webgpuBinding", factory.call(session, {self.get("_renderer").get("backend").get("device")}));
        } else if (self.get("_supportsWebGPUBinding").toBoolean()) {
            const auto constructor = nativeGlobalObject().get("XRGPUBinding");
            self.set("_webgpuBinding", constructor.construct({self.get("_session"), self.get("_renderer").get("backend").get("device")}));
        }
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

// Look up the destination method before reading the source matrix. Providers
// can instrument or replace camera matrices and their methods.
JSValue copyCameraMatrix(const JSValue& camera, const char* dest, const JSValue& source, const char* field) {
    const auto matrix = camera.get(dest);
    return matrix.get("copy").call(matrix, {source.get(field)});
}

void updateXRWorldMatrices(const JSValue& camera, const JSValue& parent) {
    if (parent.isNull()) {
        copyCameraMatrix(camera, "matrixWorld", camera, "matrix");
    } else {
        const auto world = camera.get("matrixWorld");
        world.get("multiplyMatrices").call(world, {parent.get("matrixWorld"), camera.get("matrix")});
    }
    call(copyCameraMatrix(camera, "matrixWorldInverse", camera, "matrixWorld"), "invert");
}

void updateUserCamera(JSValue camera, const JSValue& cameraXR, const JSValue& parent) {
    if (parent.isNull()) {
        copyCameraMatrix(camera, "matrix", cameraXR, "matrixWorld");
    } else {
        copyCameraMatrix(camera, "matrix", parent, "matrixWorld");
        call(camera.get("matrix"), "invert");
        const auto matrix = camera.get("matrix");
        matrix.get("multiply").call(matrix, {cameraXR.get("matrixWorld")});
    }
    const auto matrix = camera.get("matrix");
    matrix.get("decompose").call(matrix, {camera.get("position"), camera.get("quaternion"), camera.get("scale")});
    call(camera, "updateMatrixWorld", {true});
    copyCameraMatrix(camera, "projectionMatrix", cameraXR, "projectionMatrix");
    copyCameraMatrix(camera, "projectionMatrixInverse", cameraXR, "projectionMatrixInverse");
    if (camera.get("isPerspectiveCamera").toBoolean()) {
        const auto factor = nativeMathUtilsBinding("RAD2DEG").toNumber() * 2;
        const auto math = nativeGlobalBinding("Math");
        const auto atan = math.get("atan");
        const double slope = 1.0 / camera.get("projectionMatrix").get("elements").get("5").toNumber();
        camera.set("fov", factor * atan.call(math, {slope}).toNumber());
        camera.set("zoom", 1);
    }
}

JSValue updateCamera(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto session = self.get("_session");
    if (session.isNull()) return {};

    auto camera = argument(args, 0);
    const auto near = camera.get("near");
    const auto far = camera.get("far");
    auto cameraXR = self.get("_cameraXR");
    auto left = self.get("_cameraL");
    auto right = self.get("_cameraR");
    left.set("near", near);
    right.set("near", near);
    cameraXR.set("near", near);
    left.set("far", far);
    right.set("far", far);
    cameraXR.set("far", far);
    cameraXR.set("isMultiViewCamera", self.get("_useMultiview"));

    if (!self.get("_currentDepthNear").strictEquals(cameraXR.get("near")) ||
        !self.get("_currentDepthFar").strictEquals(cameraXR.get("far"))) {
        const auto updateState = session.get("updateRenderState");
        auto depth = JSValue::object();
        ownField(depth, "depthNear", cameraXR.get("near"));
        ownField(depth, "depthFar", cameraXR.get("far"));
        updateState.call(session, {depth});
        self.set("_currentDepthNear", cameraXR.get("near"));
        self.set("_currentDepthFar", cameraXR.get("far"));
    }

    cameraXR.get("layers").set("mask", JSOperators::int32(camera.get("layers").get("mask")) | 0b110);
    left.get("layers").set("mask", JSOperators::int32(cameraXR.get("layers").get("mask")) & ~0b100);
    right.get("layers").set("mask", JSOperators::int32(cameraXR.get("layers").get("mask")) & ~0b010);
    const auto parent = camera.get("parent");
    const auto cameras = cameraXR.get("cameras");
    updateXRWorldMatrices(cameraXR, parent);
    for (double i = 0; i < cameras.get("length").toNumber(); ++i)
        updateXRWorldMatrices(cameras.get(JSValue(i)), parent);

    copyCameraMatrix(cameraXR, "projectionMatrix", left, "projectionMatrix");
    copyCameraMatrix(cameraXR, "projectionMatrixInverse", left, "projectionMatrixInverse");
    if (self.get("_currentCameraSettings").isNull() && camera.get("isPerspectiveCamera").toBoolean()) {
        auto settings = JSValue::object();
        ownField(settings, "camera", camera);
        ownField(settings, "fov", camera.get("fov"));
        ownField(settings, "zoom", camera.get("zoom"));
        self.set("_currentCameraSettings", settings);
    }
    updateUserCamera(camera, cameraXR, parent);
    return {};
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
    define("getController", 1, controllerSpace, {"getTargetRaySpace"});
    define("getControllerGrip", 1, controllerSpace, {"getGripSpace"});
    define("getHand", 1, controllerSpace, {"getHandSpace"});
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
    define("_isWebGPUSession", 0, isWebGPUSession);
    define("_validateWebGPUSession", 0, validateWebGPUSession);
    define("_initWebGPUSession", 1, initWebGPUSession);
    define("_disposeWebGPUSession", 0, disposeWebGPUSession);
    define("_getWebGPUViewData", 1, webGPUViewData);
    define("getFrame", 0, getField, {"_xrFrame"});
    define("useMultiview", 0, getField, {"_useMultiview"});
    define("createQuadLayer", 7, xrCreateQuadLayer);
    define("createCylinderLayer", 8, xrCreateCylinderLayer);
    define("renderLayers", 0, xrRenderLayers);
    define("getSession", 0, getField, {"_session"});
    define("setSession", 1, xrSetSession);
    define("updateCamera", 1, updateCamera);
    define("_getController", 1, controllerAt);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
