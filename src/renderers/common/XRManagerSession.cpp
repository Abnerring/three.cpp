// XRManager.setSession from three.js 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/XRManagerSession.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "core/JSOperators.h"
#include "core/JSPromise.h"
#include "materials/MeshBasicMaterial.h"
#include "renderers/common/XRRenderTarget.h"
#include "textures/DepthTexture.h"

namespace {
using Args = std::vector<JSValue>;

// Resolve a provider's method before evaluating its arguments.
struct Method {
    JSValue receiver, function;
    Method(JSValue object, const char* name) : receiver(object), function(object.get(name)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

void own(JSValue object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.configurable = descriptor.enumerable = descriptor.writable = true;
    object.defineProperty(key, descriptor);
}

JSValue object(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto result = JSValue::object();
    for (const auto& [key, value] : fields) own(result, key, value);
    return result;
}

// Each JS await keeps its own original session, renderer and local variables,
// including when a second setSession call runs while the first is suspended.
struct SessionStart {
    JSValue self, renderer, session, resolve, reject;
    JSValue gl, attributes, layers;

    template<void (SessionStart::*resume)(const JSValue&)>
    void wait(const JSValue& result) {
        const auto continuation = JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            SessionStart start{c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]};
            try {
                (start.*resume)(args.empty() ? JSValue{} : args[0]);
            } catch (...) {
                start.reject.call({}, {nativeExceptionValue(std::current_exception())});
            }
            return {};
        }, {self, renderer, session, resolve, reject, gl, attributes, layers});
        awaitNativePromise(result, continuation, reject);
    }

    void begin(const JSValue&) {
        self.set("_gl", Method(renderer, "getContext")());
        gl = self.get("_gl");
        self.set("_session", session);
        if (session.isNull()) {
            resolve.call({});
            return;
        }

        for (const char* event : {"select", "selectstart", "selectend", "squeeze", "squeezestart", "squeezeend"})
            Method(session, "addEventListener")({event, self.get("_onSessionEvent")});
        Method(session, "addEventListener")({"end", self.get("_onSessionEnd")});
        Method(session, "addEventListener")({"inputsourceschange", self.get("_onInputSourcesChange")});
        Method(self, "_validateWebGPUSession")();

        self.set("_currentPixelRatio", Method(renderer, "getPixelRatio")());
        Method(renderer, "getSize")({self.get("_currentSize")});
        self.set("_currentAnimationContext", Method(renderer.get("_animation"), "getContext")());
        self.set("_currentAnimationLoop", Method(renderer.get("_animation"), "getAnimationLoop")());
        Method(renderer.get("_animation"), "stop")();

        if (Method(self, "_isWebGPUSession")().toBoolean()) {
            wait<&SessionStart::startAnimation>(Method(self, "_initWebGPUSession")({session}));
        } else if (self.get("_supportsLayers").strictEquals(true)) {
            attributes = Method(gl, "getContextAttributes")();
            wait<&SessionStart::projectionLayer>(Method(renderer.get("backend"), "makeXRCompatible")());
        } else {
            wait<&SessionStart::baseLayer>(Method(renderer.get("backend"), "makeXRCompatible")());
        }
    }

    void projectionLayer(const JSValue&) {
        Method(self, "setFoveation")({Method(self, "getFoveation")()});
        JSValue glDepthFormat = nullptr, depthFormat = nullptr, depthType = nullptr;
        if (renderer.get("depth").toBoolean()) {
            glDepthFormat = renderer.get("stencil").toBoolean() ? gl.get("DEPTH24_STENCIL8") : gl.get("DEPTH_COMPONENT24");
            depthFormat = renderer.get("stencil").toBoolean() ? DepthStencilFormat : DepthFormat;
            depthType = renderer.get("stencil").toBoolean() ? UnsignedInt248Type : UnsignedIntType;
        }
        auto init = object({
            {"colorFormat", gl.get("RGBA8")}, {"depthFormat", glDepthFormat},
            {"scaleFactor", self.get("_framebufferScaleFactor")}, {"clearOnAccess", false}
        });
        if (self.get("_useMultiviewIfPossible").toBoolean() && Method(renderer, "hasFeature")({"OVR_multiview2"}).toBoolean()) {
            init.set("textureType", "texture-array");
            self.set("_useMultiview", true);
        }

        self.set("_glBinding", Method(self, "getBinding")());
        const auto layer = Method(self.get("_glBinding"), "createProjectionLayer")({init});
        layers = JSValue::array(1);
        own(layers, "0", layer);
        self.set("_glProjLayer", layer);
        Method(renderer, "setPixelRatio")({1});
        Method(renderer, "_setXRLayerSize")({layer.get("textureWidth"), layer.get("textureHeight")});

        const auto depth = self.get("_useMultiview").toBoolean() ? 2 : 1;
        const auto depthTexture = nativeDepthTextureConstructor().construct({layer.get("textureWidth"), layer.get("textureHeight"),
            depthType, {}, {}, {}, {}, {}, {}, depthFormat, depth});
        self.set("_xrRenderTarget", nativeXRRenderTargetConstructor().construct({
            layer.get("textureWidth"), layer.get("textureHeight"), object({
                {"format", RGBAFormat}, {"type", UnsignedByteType}, {"colorSpace", renderer.get("outputColorSpace")},
                {"depthTexture", depthTexture}, {"stencilBuffer", renderer.get("stencil")},
                {"samples", attributes.get("antialias").toBoolean() ? 4 : 0},
                {"resolveDepthBuffer", layer.get("ignoreDepthValues").strictEquals(false)},
                {"resolveStencilBuffer", layer.get("ignoreDepthValues").strictEquals(false)},
                {"storeMultisampledColorBuffer", false},
                {"storeMultisampledDepthBuffer", layer.get("ignoreDepthValues").strictEquals(false)},
                {"storeMultisampledStencilBuffer", layer.get("ignoreDepthValues").strictEquals(false)},
                {"depth", self.get("_useMultiview").toBoolean() ? 2 : 1}, {"multiview", self.get("_useMultiview")}
            })
        }));
        self.get("_xrRenderTarget").set("_hasExternalTextures", true);
        self.get("_xrRenderTarget").set("depth", self.get("_useMultiview").toBoolean() ? 2 : 1);
        self.set("_sessionUsesLayers", Method(session.get("enabledFeatures"), "includes")({"layers"}));
        wait<&SessionStart::projectionSpace>(Method(session, "requestReferenceSpace")({Method(self, "getReferenceSpaceType")()}));
    }

    void projectionSpace(const JSValue& space) {
        self.set("_referenceSpace", space);
        if (self.get("_sessionUsesLayers").toBoolean()) {
            auto iterator = getJSIterator(self.get("_layers"));
            while (auto layer = stepJSIterator(iterator)) {
                try {
                    layer->get("plane").set("material", nativeMeshBasicMaterialConstructor().construct({object({
                        {"color", 0xffffff}, {"side", layer->get("type").strictEquals("cylinder") ? BackSide : FrontSide}
                    })}));
                    layer->get("plane").get("material").set("blending", CustomBlending);
                    layer->get("plane").get("material").set("blendEquation", AddEquation);
                    layer->get("plane").get("material").set("blendSrc", ZeroFactor);
                    layer->get("plane").get("material").set("blendDst", ZeroFactor);
                    layer->set("xrlayer", Method(self, "_createXRLayer")({*layer}));
                    Method(layers, "unshift")({layer->get("xrlayer")});
                } catch (...) {
                    closeJSIterator(iterator, std::current_exception());
                }
            }
        }
        Method(session, "updateRenderState")({object({{"layers", layers}})});
        startAnimation({});
    }

    void baseLayer(const JSValue&) {
        Method(self, "setFoveation")({Method(self, "getFoveation")()});
        const auto init = object({
            {"antialias", JSOperators::greater(renderer.get("currentSamples"), 0)}, {"alpha", true},
            {"depth", renderer.get("depth")}, {"stencil", renderer.get("stencil")},
            {"framebufferScaleFactor", Method(self, "getFramebufferScaleFactor")()}
        });
        const auto layer = nativeGlobalBinding("XRWebGLLayer").construct({session, gl, init});
        self.set("_glBaseLayer", layer);
        Method(session, "updateRenderState")({object({{"baseLayer", layer}})});
        Method(renderer, "setPixelRatio")({1});
        Method(renderer, "_setXRLayerSize")({layer.get("framebufferWidth"), layer.get("framebufferHeight")});
        self.set("_xrRenderTarget", nativeXRRenderTargetConstructor().construct({
            layer.get("framebufferWidth"), layer.get("framebufferHeight"), object({
                {"format", RGBAFormat}, {"type", UnsignedByteType},
                {"colorSpace", renderer.get("outputColorSpace")}, {"stencilBuffer", renderer.get("stencil")}
            })
        }));
        self.get("_xrRenderTarget").set("_isOpaqueFramebuffer", true);
        wait<&SessionStart::baseSpace>(Method(session, "requestReferenceSpace")({Method(self, "getReferenceSpaceType")()}));
    }

    void baseSpace(const JSValue& space) {
        self.set("_referenceSpace", space);
        startAnimation({});
    }

    void startAnimation(const JSValue&) {
        Method(renderer.get("_animation"), "setAnimationLoop")({self.get("_onAnimationFrame")});
        Method(renderer.get("_animation"), "setContext")({session});
        Method(renderer.get("_animation"), "start")();
        self.set("isPresenting", true);
        Method(self, "dispatchEvent")({object({{"type", "sessionstart"}})});
        resolve.call({});
    }
};
}

JSValue xrSetSession(const JSValue& receiver, const Args& args, const Args&) {
    const auto result = createNativePromiseCapability();
    try {
        SessionStart start{receiver, receiver.get("_renderer"), args.empty() ? JSValue{} : args[0], result.resolve, result.reject};
        if (start.renderer.get("initialized").strictEquals(false))
            start.wait<&SessionStart::begin>(Method(start.renderer, "init")());
        else
            start.begin({});
    } catch (...) {
        result.reject.call({}, {nativeExceptionValue(std::current_exception())});
    }
    return result.promise;
}
