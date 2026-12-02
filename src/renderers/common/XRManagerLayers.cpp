// Session end and native composition layers from three.js XRManager.
#include "renderers/common/XRManagerLayers.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "geometries/CylinderGeometry.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "math/Quaternion.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "nodes/core/ContextNode.h"
#include "nodes/display/RenderOutputNode.h"
#include "objects/Mesh.h"
#include "renderers/common/XRRenderTarget.h"
#include "textures/DepthTexture.h"
#include <numbers>

namespace {
using Args = std::vector<JSValue>;

void own(JSValue& object, const char* name, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(name, descriptor);
}

struct Method {
    JSValue receiver, function;
    Method(const JSValue& object, const char* name) : receiver(object), function(object.get(name)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

JSValue arg(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

JSValue compositionTarget(const JSValue& width, const JSValue& height, const JSValue& attributes,
                          const JSValue& manager) {
    auto options = JSValue::object();
    own(options, "format", RGBAFormat);
    own(options, "type", UnsignedByteType);
    own(options, "depthTexture", nativeDepthTextureConstructor().construct({
        width, height, attributes.get("stencil").toBoolean() ? UnsignedInt248Type : UnsignedIntType,
        {}, {}, {}, {}, {}, {}, attributes.get("stencil").toBoolean() ? DepthStencilFormat : DepthFormat
    }));
    own(options, "stencilBuffer", attributes.get("stencil"));
    const auto samples = attributes.get("samples");
    own(options, "samples", samples.isUndefined() || samples.isNull() ? manager.get("_renderer").get("samples") : samples);
    for (const auto* field : {"resolveDepthBuffer", "resolveStencilBuffer", "storeMultisampledColorBuffer",
                              "storeMultisampledDepthBuffer", "storeMultisampledStencilBuffer"})
        own(options, field, false);
    return nativeXRRenderTargetConstructor().construct({width, height, options});
}

JSValue compositionMaterial(bool cylinder) {
    auto parameters = JSValue::object();
    own(parameters, "color", 0xffffff);
    own(parameters, "side", cylinder ? BackSide : FrontSide);
    return nativeMeshBasicMaterialConstructor().construct({parameters});
}

JSValue createComposition(const JSValue& self, const Args& args, bool cylinder) {
    const std::size_t transformIndex = cylinder ? 3 : 2;
    const auto position = arg(args, transformIndex), rotation = arg(args, transformIndex+1);
    const auto width = arg(args, transformIndex+2), height = arg(args, transformIndex+3);
    auto attributes = arg(args, transformIndex+5);
    if (attributes.isUndefined()) attributes = JSValue::object();
    JSValue geometry;
    if (cylinder) {
        const auto radius = arg(args, 0), angle = arg(args, 1), aspect = arg(args, 2);
        const double radiusValue = radius.toNumber();
        const double arc = radiusValue * angle.toNumber();
        geometry = nativeCylinderGeometryConstructor().construct({
            radius, radius, arc / aspect.toNumber(), 64, 64, true, std::numbers::pi - angle.toNumber() / 2, angle
        });
    } else {
        geometry = nativePlaneGeometryConstructor().construct({arg(args, 0), arg(args, 1)});
    }
    auto target = compositionTarget(width, height, attributes, self);
    auto material = compositionMaterial(cylinder);
    material.set("map", target.get("texture"));
    material.get("map").get("offset").set("y", 1);
    material.get("map").get("repeat").set("y", -1);
    auto plane = nativeMeshConstructor().construct({geometry, material});
    Method(plane.get("position"), "copy")({position});
    Method(plane.get("quaternion"), "copy")({rotation});
    auto layer = JSValue::object();
    own(layer, "type", cylinder ? "cylinder" : "quad");
    if (cylinder) {
        own(layer, "radius", arg(args, 0));
        own(layer, "centralAngle", arg(args, 1));
        own(layer, "aspectratio", arg(args, 2));
    } else {
        own(layer, "width", arg(args, 0));
        own(layer, "height", arg(args, 1));
    }
    own(layer, "translation", position);
    own(layer, "quaternion", rotation);
    own(layer, "pixelwidth", width);
    own(layer, "pixelheight", height);
    own(layer, "samples", target.get("samples"));
    own(layer, "plane", plane);
    own(layer, "material", material);
    own(layer, "rendercall", arg(args, transformIndex+4));
    own(layer, "renderTarget", target);
    Method(self.get("_layers"), "push")({layer});
    if (self.get("_session").isNull()) {
        target.set("isXRRenderTarget", false);
    } else {
        layer.get("plane").set("material", compositionMaterial(cylinder));
        layer.get("plane").get("material").set("blending", CustomBlending);
        layer.get("plane").get("material").set("blendEquation", AddEquation);
        layer.get("plane").get("material").set("blendSrc", ZeroFactor);
        layer.get("plane").get("material").set("blendDst", ZeroFactor);
        layer.set("xrlayer", Method(self, "_createXRLayer")({layer}));
        const auto layers = self.get("_session").get("renderState").get("layers");
        Method(layers, "unshift")({layer.get("xrlayer")});
        auto update = JSValue::object();
        own(update, "layers", layers);
        Method(self.get("_session"), "updateRenderState")({update});
    }
    return plane;
}

JSValue contextCache() {
    static thread_local JSWeakValue weak;
    if (auto value = weak.lock(); value && value->isObject()) return *value;
    auto cache = nativeGlobalBinding("WeakMap").construct();
    cache.retainForHeapLifetime();
    weak = JSWeakValue(cache);
    return cache;
}

JSValue layerOutput(const JSValue&, const Args& args, const Args& captures) {
    const auto renderer = captures[0];
    auto node = nativeRenderOutputNodeBinding("renderOutput").call({}, {
        arg(args, 0), renderer.get("toneMapping"), renderer.get("outputColorSpace")
    });
    node.set("premultipliedAlpha", arg(args, 1).get("material").get("premultipliedAlpha"));
    return node;
}

JSValue layerContext(const JSValue& current, const JSValue& renderer) {
    const auto cache = contextCache();
    auto context = Method(cache, "get")({current});
    if (!context.isUndefined()) return context;
    auto options = JSValue::object();
    own(options, "getOutput", JSValue::function(layerOutput, {renderer}, "getOutput", 2));
    const auto flow = Method(current, "getFlowContextData")();
    if (!flow.isNull() && !flow.isUndefined()) {
        const auto object = JSValue::intrinsicObjectConstructor().call({}, {flow});
        for (const auto& key : object.ownPropertyKeys()) {
            const auto descriptor = object.getOwnPropertyDescriptor(key);
            if (!descriptor || !descriptor->enumerable.value_or(false)) continue;
            JSPropertyDescriptor property;
            property.writable = property.configurable = property.enumerable = true;
            property.value = object.get(key);
            options.defineProperty(key, property);
        }
    }
    context = nativeContextNodeBinding("context").call({}, {options});
    Method(cache, "set")({current, context});
    return context;
}

void restoreEmulatedLayer(JSValue layer) {
    const auto width = layer.get("pixelwidth");
    const auto height = layer.get("pixelheight");
    auto options = JSValue::object();
    own(options, "format", RGBAFormat);
    own(options, "type", UnsignedByteType);
    own(options, "depthTexture", nativeDepthTextureConstructor().construct({
        layer.get("pixelwidth"), layer.get("pixelheight"),
        layer.get("stencilBuffer").toBoolean() ? UnsignedInt248Type : UnsignedIntType,
        {}, {}, {}, {}, {}, {}, layer.get("stencilBuffer").toBoolean() ? DepthStencilFormat : DepthFormat
    }));
    own(options, "stencilBuffer", layer.get("stencilBuffer"));
    own(options, "samples", layer.get("samples"));
    for (const auto* field : {"resolveDepthBuffer", "resolveStencilBuffer", "storeMultisampledColorBuffer",
                              "storeMultisampledDepthBuffer", "storeMultisampledStencilBuffer"})
        own(options, field, false);
    layer.set("renderTarget", nativeXRRenderTargetConstructor().construct({width, height, options}));
    layer.get("renderTarget").set("isXRRenderTarget", false);
    layer.get("plane").set("material", layer.get("material"));
    layer.get("material").set("map", layer.get("renderTarget").get("texture"));
    layer.get("material").get("map").get("offset").set("y", 1);
    layer.get("material").get("map").get("repeat").set("y", -1);
    if (!layer.erase("xrlayer")) throw JSTypeError("Cannot delete property 'xrlayer' of #<Object>");
}
}

JSValue xrCreateQuadLayer(const JSValue& self, const Args& args, const Args&) {
    return createComposition(self, args, false);
}

JSValue xrCreateCylinderLayer(const JSValue& self, const Args& args, const Args&) {
    return createComposition(self, args, true);
}

JSValue xrRenderLayers(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    const auto translation = nativeVector3Constructor().construct();
    const auto quaternion = nativeQuaternionConstructor().construct();
    auto renderer = self.get("_renderer");
    const auto presenting = self.get("isPresenting");
    self.set("isPresenting", false);
    const auto size = nativeVector2Constructor().construct();
    Method(renderer, "getSize")({size});
    const auto oldTarget = Method(renderer, "getRenderTarget")();
    auto iterator = getJSIterator(self.get("_layers"));
    while (const auto layer = stepJSIterator(iterator)) {
        try {
            layer->get("renderTarget").set("isXRRenderTarget", !self.get("_session").isNull());
            layer->get("renderTarget").set("_hasExternalTextures", layer->get("renderTarget").get("isXRRenderTarget"));
            const auto current = renderer.get("contextNode");
            auto context = current;
            if (layer->get("renderTarget").get("isXRRenderTarget").toBoolean() && self.get("_sessionUsesLayers").toBoolean()) {
                layer->get("xrlayer").set("transform", nativeGlobalBinding("XRRigidTransform").construct({
                    Method(layer->get("plane"), "getWorldPosition")({translation}),
                    Method(layer->get("plane"), "getWorldQuaternion")({quaternion})
                }));
                const auto subImage = Method(self.get("_glBinding"), "getSubImage")({layer->get("xrlayer"), self.get("_xrFrame")});
                Method(renderer.get("backend"), "setXRRenderTargetTextures")({layer->get("renderTarget"), subImage.get("colorTexture"), {}});
                Method(renderer, "_setXRLayerSize")({layer->get("renderTarget").get("width"), layer->get("renderTarget").get("height")});
                context = layerContext(current, renderer);
            }
            renderer.set("contextNode", context);
            Method(renderer, "setRenderTarget")({layer->get("renderTarget")});
            Method(*layer, "rendercall")();
            renderer.set("contextNode", current);
        } catch (...) {
            closeJSIterator(iterator, std::current_exception());
        }
    }
    Method(renderer, "setRenderTarget")({oldTarget});
    Method(renderer, "_setXRLayerSize")({size.get("x"), size.get("y")});
    self.set("isPresenting", presenting);
    return {};
}

JSValue xrCreateLayer(const JSValue& self, const Args& args, const Args&) {
    const auto layer = args.empty() ? JSValue{} : args[0];
    const bool quad = layer.get("type").strictEquals("quad");
    const auto binding = self.get("_glBinding");
    const auto create = binding.get(quad ? "createQuadLayer" : "createCylinderLayer");
    auto options = JSValue::object();
    own(options, "transform", nativeGlobalBinding("XRRigidTransform").construct({
        layer.get("translation"), layer.get("quaternion")
    }));
    if (quad) {
        own(options, "width", layer.get("width").toNumber() / 2);
        own(options, "height", layer.get("height").toNumber() / 2);
    } else {
        for (const auto* field : {"radius", "centralAngle", "aspectRatio"}) own(options, field, layer.get(field));
    }
    own(options, "space", self.get("_referenceSpace"));
    own(options, "viewPixelWidth", layer.get("pixelwidth"));
    own(options, "viewPixelHeight", layer.get("pixelheight"));
    own(options, "clearOnAccess", false);
    return create.call(binding, {options});
}

JSValue xrOnSessionEnd(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    const auto session = self.get("_session");
    const auto renderer = self.get("_renderer");
    for (const auto* event : {"select", "selectstart", "selectend", "squeeze", "squeezestart", "squeezeend"})
        session.get("removeEventListener").call(session, {event, self.get("_onSessionEvent")});
    session.get("removeEventListener").call(session, {"end", self.get("_onSessionEnd")});
    session.get("removeEventListener").call(session, {"inputsourceschange", self.get("_onInputSourcesChange")});

    for (double i = 0; i < self.get("_controllers").get("length").toNumber(); ++i) {
        const auto source = self.get("_controllerInputSources").get(JSValue(i));
        if (source.isNull()) continue;
        self.get("_controllerInputSources").set(JSValue(i), nullptr);
        const auto controller = self.get("_controllers").get(JSValue(i));
        controller.get("disconnect").call(controller, {source});
    }
    self.set("_currentDepthNear", nullptr);
    self.set("_currentDepthFar", nullptr);
    renderer.get("_resetXRState").call(renderer);
    self.get("_disposeWebGPUSession").call(self);
    for (const auto* field : {"_session", "_xrRenderTarget", "_glBinding", "_webgpuBinding", "_glBaseLayer", "_glProjLayer"})
        self.set(field, nullptr);

    if (self.get("_sessionUsesLayers").strictEquals(true)) {
        auto layers = getJSIterator(self.get("_layers"));
        while (const auto layer = stepJSIterator(layers)) {
            try {
                restoreEmulatedLayer(*layer);
            } catch (...) {
                closeJSIterator(layers, std::current_exception());
            }
        }
    }

    self.set("isPresenting", false);
    self.set("_useMultiview", false);
    auto animation = renderer.get("_animation");
    animation.get("stop").call(animation);
    animation = renderer.get("_animation");
    animation.get("setAnimationLoop").call(animation, {self.get("_currentAnimationLoop")});
    animation = renderer.get("_animation");
    animation.get("setContext").call(animation, {self.get("_currentAnimationContext")});
    animation = renderer.get("_animation");
    animation.get("start").call(animation);
    renderer.get("setPixelRatio").call(renderer, {self.get("_currentPixelRatio")});
    renderer.get("setSize").call(renderer, {self.get("_currentSize").get("width"), self.get("_currentSize").get("height"), false});

    if (!self.get("_currentCameraSettings").isNull()) {
        auto camera = self.get("_currentCameraSettings").get("camera");
        camera.set("fov", self.get("_currentCameraSettings").get("fov"));
        camera.set("zoom", self.get("_currentCameraSettings").get("zoom"));
        camera.get("updateProjectionMatrix").call(camera);
        self.set("_currentCameraSettings", nullptr);
    }
    auto event = JSValue::object();
    own(event, "type", "sessionend");
    self.get("dispatchEvent").call(self, {event});
    return {};
}
