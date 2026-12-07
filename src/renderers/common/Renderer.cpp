#include "renderers/common/Renderer.h"

#include "core/JSAnimationFrame.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "core/JSSet.h"
#include "core/JSWeakMap.h"
#include "core/JSWeakRef.h"
#include "core/NativeArray.h"
#include "core/RenderTarget.h"
#include "math/ColorManagement.h"
#include "math/Frustum.h"
#include "math/FrustumArray.h"
#include "math/Matrix4.h"
#include "math/Vector2.h"
#include "math/Vector4.h"
#include "materials/nodes/NodeMaterial.h"
#include "nodes/accessors/ReferenceNode.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/core/ContextNode.h"
#include "nodes/core/NodeFrame.h"
#include "nodes/core/NodeUtils.h"
#include "nodes/core/UniformGroupNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/display/RenderOutputNode.h"
#include "nodes/display/ScreenNode.h"
#include "renderers/common/Lighting.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "renderers/common/Animation.h"
#include "renderers/common/CanvasTarget.h"
#include "renderers/common/ClippingContext.h"
#include "renderers/common/DataMap.h"
#include "renderers/common/Info.h"
#include "renderers/common/RenderContexts.h"
#include "renderers/common/RenderObjects.h"
#include "renderers/common/InspectorBase.h"
#include "renderers/common/QuadMesh.h"
#include "renderers/common/RenderLists.h"
#include "renderers/common/RendererComputeProgram.h"
#include "renderers/common/nodes/NodeLibrary.h"
#include "renderers/common/XRManager.h"
#include "renderers/vulkan/VulkanCompute.h"
#include "renderers/vulkan/VulkanNodeRender.h"
#include "renderers/webgpu/nodes/WGSLNodeBuilder.h"
#include "scenes/Scene.h"
#include "constants.h"
#include "utils.h"
#ifdef THREECPP_HAS_NATIVE_TINT
#include "renderers/vulkan/VulkanWgslCompiler.h"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using Args = std::vector<JSValue>;

JSValue argument(const Args& args, std::size_t i, JSValue fallback = {}) {
    return i >= args.size() || args[i].isUndefined() ? fallback : args[i];
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

void updateShadowMapType(const JSValue& renderer) {
    auto config = renderer.get("shadowMap");
    if (config.get("type").strictEquals(PCFSoftShadowMap)) {
        ThreeUtils::warn({"WebGPURenderer: PCFSoftShadowMap has been removed. Using PCFShadowMap instead."});
        config.set("type", PCFShadowMap);
    }
}

JSValue shadowPassSide(const JSValue& material, const JSValue& type) {
    const auto shadowSide = material.get("shadowSide");
    if (!shadowSide.isNull()) return shadowSide;
    const auto side = material.get("side");
    if (type.strictEquals(VSMShadowMap)) return side;
    if (side.strictEquals(FrontSide)) return BackSide;
    if (side.strictEquals(BackSide)) return FrontSide;
    if (side.strictEquals(DoubleSide)) return DoubleSide;
    return {};
}

// The override keeps the last object's alpha settings. Only these seven fields are restored.
struct MaterialOverride {
    static constexpr const char* fields[]{"colorNode", "depthNode", "positionNode", "side",
                                          "displacementMap", "displacementScale", "displacementBias"};
    std::array<JSValue, std::size(fields)> saved;

    explicit MaterialOverride(const JSValue& target) {
        const bool nodeMaterial = target.get("isNodeMaterial").toBoolean();
        for (std::size_t i = 0; i < saved.size(); ++i)
            saved[i] = i < 3 && !nodeMaterial ? JSValue(nullptr) : target.get(fields[i]);
    }

    static void apply(JSValue target, const JSValue& source, const JSValue& renderer) {
        const auto position = source.get("positionNode");
        if (position.toBoolean() && position.get("isNode").toBoolean()) target.set("positionNode", position);
        for (const auto* field : {"alphaTest", "alphaMap", "displacementMap", "displacementScale", "displacementBias"})
            target.set(field, source.get(field));
        auto transparent = source.get("transparent");
        if (!transparent.toBoolean()) transparent = source.get("transmission").toNumber() > 0;
        for (const auto* field : {"transmissionNode", "backdropNode"}) {
            if (transparent.toBoolean()) break;
            const auto node = source.get(field);
            transparent = node.toBoolean() ? node.get("isNode") : node;
        }
        target.set("transparent", transparent);
        if (target.get("isShadowPassMaterial").toBoolean()) {
            const auto nodes = call(renderer, "_getShadowNodes", {source});
            target.set("side", shadowPassSide(source, renderer.get("shadowMap").get("type")));
            for (const auto* field : {"colorNode", "depthNode", "positionNode"}) {
                const auto value = nodes.get(field);
                if (!value.isNull()) target.set(field, value);
            }
        }
    }

    void restore(JSValue target) const {
        for (std::size_t i = 0; i < saved.size(); ++i) target.set(fields[i], saved[i]);
    }
};

JSValue getShadowNodes(const JSValue& renderer, const Args& args, const Args&) {
    const auto material = argument(args, 0);
    const auto version = material.get("version");
    const auto cache = renderer.get("_cacheShadowNodes");
    auto result = call(cache, "get", {material});
    if (!result.isUndefined() && result.get("version").strictEquals(version)) return result;

    const auto hasFlag = [&](const char* property, const char* flag = "isNode") {
        return material.get(property).toBoolean() && material.get(property).get(flag).toBoolean();
    };
    const bool hasMap = hasFlag("map", "isTexture");
    const bool hasColor = hasFlag("colorNode");
    const bool hasCast = hasFlag("castShadowNode");
    const bool hasMask = hasFlag("maskShadowNode") || hasFlag("maskNode");
    JSValue color = nullptr;
    if (hasMap || hasColor || hasCast || hasMask) {
        JSValue rgb, alpha;
        if (hasCast) {
            rgb = material.get("castShadowNode").get("rgb");
            alpha = material.get("castShadowNode").get("a");
            if (!renderer.get("shadowMap").get("transmitted").strictEquals(true))
                ThreeUtils::warnOnce({"Renderer: `shadowMap.transmitted` needs to be set to `true` when using `material.castShadowNode`."});
        } else {
            rgb = nativeTSLBaseBinding("vec3").call({}, {0});
            alpha = nativeTSLBaseBinding("float").call({}, {1});
        }
        if (hasMap) {
            const auto map = nativeReferenceNodeBinding("reference").call({}, {"map", "texture", material});
            alpha = call(alpha, "mul", {map.get("a")});
        }
        if (hasColor) alpha = call(alpha, "mul", {material.get("colorNode").get("a")});
        color = nativeTSLBaseBinding("vec4").call({}, {rgb, alpha});
        if (hasMask) {
            auto mask = material.get("maskShadowNode");
            if (!mask.toBoolean()) mask = material.get("maskNode");
            auto discardMasked = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                const auto inputColor = TSLFunctionRuntime::first(argument(args, 0));
                call(call(captures[0], "not"), "discard");
                return inputColor;
            }, {mask}, "", 1);
            color = nativeTSLBaseBinding("Fn").call({}, {discardMasked}).call({}, {color});
        }
    }
    const auto depth = hasFlag("depthNode") ? material.get("depthNode") : JSValue(nullptr);
    JSValue position = nullptr;
    if (hasFlag("castShadowPositionNode")) position = material.get("castShadowPositionNode");
    else if (hasFlag("positionNode")) position = material.get("positionNode");
    result = JSValue::object();
    result.set("version", version);
    result.set("colorNode", color);
    result.set("depthNode", depth);
    result.set("positionNode", position);
    call(cache, "set", {material, result});
    return result;
}

JSValue getNativeCanvasContext(const JSValue& canvas, const Args& args, const Args&) {
    if (!argument(args, 0).strictEquals("webgpu")) return nullptr;
    auto context = canvas.getInternalSlot("Vulkan.canvasContext");
    if (!context.isUndefined()) return context;
    context = JSValue::object();
    context.set("canvas", canvas);
    context.set("configure", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        const auto configuration = argument(args, 0);
        if (!VulkanRenderer::deviceHandles(configuration.get("device")).device)
            throw JSTypeError("A live Vulkan device is required to configure this canvas");
        auto context = receiver;
        context.setInternalSlot("Vulkan.canvasConfiguration", configuration);
        return {};
    }, {}, "configure", 1));
    auto element = canvas;
    element.setInternalSlot("Vulkan.canvasContext", context);
    return context;
}

JSValue webgpuCanvasContext(const JSValue& backend, const Args&, const Args&) {
    const auto canvas = call(backend.get("renderer"), "getCanvasTarget");
    auto data = call(backend, "get", {canvas});
    auto context = data.get("context");
    if (!context.isUndefined()) return context;

    const auto options = backend.get("parameters");
    if (canvas.get("isDefaultCanvasTarget").strictEquals(true) && !options.get("context").isUndefined())
        context = options.get("context");
    else
        context = call(canvas.get("domElement"), "getContext", {"webgpu"});
    if (canvas.get("domElement").has("setAttribute"))
        call(canvas.get("domElement"), "setAttribute", {"data-engine", std::string("three.js r") + REVISION + " webgpu"});
    auto config = JSValue::object();
    config.set("device", backend.get("device"));
    config.set("format", call(backend.get("utils"), "getPreferredCanvasFormat"));
    config.set("usage", 0x10 | 0x01); // GPUTextureUsage.RENDER_ATTACHMENT | COPY_SRC
    config.set("alphaMode", options.get("alpha").toBoolean() ? "premultiplied" : "opaque");
    auto toneMapping = JSValue::object();
    toneMapping.set("mode", options.get("outputType").strictEquals(HalfFloatType) ? "extended" : "standard");
    config.set("toneMapping", toneMapping);
    call(context, "configure", {config});
    data.set("context", context);
    return context;
}

JSValue registerXRTextures(const JSValue& backend, const Args& args, const Args&) {
    const auto target = argument(args, 0), color = argument(args, 1);
    auto data = backend.get("get").call(backend, {target.get("texture")});
    data.set("texture", color);
    data.set("format", color.get("format"));
    data.set("externalTexture", true);
    data.set("xrViewDescriptors", argument(args, 2, nullptr));
    data.set("initialized", true);
    return {};
}

JSValue destroyBackendTexture(const JSValue& backend, const Args& args, const Args&) {
    const auto texture = argument(args, 0), isDefault = argument(args, 1, false);
    const auto data = call(backend, "get", {texture});
    if (!data.get("texture").isUndefined() && isDefault.strictEquals(false) &&
        !texture.get("isExternalTexture").strictEquals(true) && !data.get("externalTexture").strictEquals(true))
        call(data.get("texture"), "destroy");
    if (!data.get("msaaTexture").isUndefined()) call(data.get("msaaTexture"), "destroy");
    if (!data.get("msaaTextures").isUndefined()) {
        auto attachments = getJSIterator(data.get("msaaTextures"));
        while (const auto attachment = stepJSIterator(attachments)) {
            try { call(*attachment, "destroy"); }
            catch (...) { closeJSIterator(attachments, std::current_exception()); }
        }
    }
    call(backend, "delete", {texture});
    return {};
}

void attachWebGPUBackend(JSValue backend, const VulkanRendererParameters& parameters) {
    backend.set("isWebGPUBackend", true);
    backend.set("renderer", nullptr);
    backend.set("device", nullptr);
    auto options = JSValue::object();
    options.set("alpha", parameters.alpha);
    options.set("requiredLimits", JSValue::object());
    backend.set("parameters", options);
    auto utils = JSValue::object();
    utils.set("backend", backend);
    utils.set("getPreferredCanvasFormat", JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        const auto type = self.get("backend").get("parameters").get("outputType");
        if (type.isUndefined()) return "rgba8unorm"; // Native offscreen framebuffer format.
        if (type.strictEquals(UnsignedByteType)) return "bgra8unorm";
        if (type.strictEquals(HalfFloatType)) return "rgba16float";
        throw std::runtime_error("THREE.WebGPUUtils: Unsupported output buffer type.");
    }, {}, "getPreferredCanvasFormat", 0));
    backend.set("utils", utils);
    JSPropertyDescriptor context;
    context.getter = JSValue::function(webgpuCanvasContext, {}, "get context", 0);
    context.configurable = true;
    backend.defineProperty("context", context);
    backend.set("getContext", JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        return self.get("context");
    }, {}, "getContext", 0));
    backend.set("updateSize", JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        self.get("delete").call(self, {call(self.get("renderer"), "getCanvasTarget")});
        return {};
    }, {}, "updateSize", 0));
    backend.set("setXRRenderTargetTextures", JSValue::function(registerXRTextures, {}, "setXRRenderTargetTextures", 2));
    backend.set("destroyTexture", JSValue::function(destroyBackendTexture, {}, "destroyTexture", 1));
}

void disposeFrameBufferTargets(const JSValue& renderer) {
    auto keys = getJSIterator(call(renderer.get("_frameBufferTargets"), "keys"));
    while (const auto target = stepJSIterator(keys)) {
        try {
            call(*target, "dispose");
        } catch (...) {
            closeJSIterator(keys, std::current_exception());
        }
    }
}

JSValue setXRLayerSize(const JSValue& renderer, const Args& args, const Args&) {
    const auto width = argument(args, 0), height = argument(args, 1);
    renderer.get("_canvasTarget").set("_width", width);
    renderer.get("_canvasTarget").set("_height", height);
    call(renderer, "setViewport", {0, 0, width, height});
    return {};
}

JSValue resetXRState(const JSValue& renderer, const Args&, const Args&) {
    call(renderer.get("backend"), "setXRTarget", {nullptr});
    call(renderer, "setOutputRenderTarget", {nullptr});
    call(renderer, "setRenderTarget", {nullptr});
    disposeFrameBufferTargets(renderer);
    return {};
}

JSValue frameBufferTarget(const JSValue& renderer, const Args&, const Args&) {
    if (renderer.get("needsFrameBufferTarget").strictEquals(false)) return nullptr;

    const auto size = call(renderer, "getDrawingBufferSize", {nativeVector2Constructor().construct()});
    const auto output = renderer.get("_outputRenderTarget");
    const auto destination = output.toBoolean() ? output : renderer.get("_canvasTarget");
    auto cache = JSMap(renderer.get("_frameBufferTargets"));
    auto buffer = cache.get(destination);
    if (buffer.isUndefined()) {
        auto options = JSValue::object();
        options.set("depthBuffer", renderer.get("depth"));
        options.set("stencilBuffer", renderer.get("stencil"));
        options.set("type", renderer.get("_outputBufferType"));
        options.set("format", RGBAFormat);
        options.set("colorSpace", nativeColorManagement().get("workingColorSpace"));
        options.set("generateMipmaps", false);
        options.set("minFilter", LinearFilter);
        options.set("magFilter", LinearFilter);
        options.set("samples", renderer.get("samples"));
        buffer = nativeRenderTargetConstructor().construct({size.get("width"), size.get("height"), options});
        buffer.set("isPostProcessingRenderTarget", true);

        auto holder = JSValue::object();
        const auto dispose = JSValue::function(+[](const JSValue& destination, const Args&, const Args& captures) -> JSValue {
            const auto& buffer = captures[0];
            call(destination, "removeEventListener", {"dispose", captures[3].get("listener")});
            call(buffer, "dispose");
            JSMap(captures[1]).remove(destination);
            auto quads = JSMap(captures[2]);
            const auto data = quads.get(buffer);
            if (!data.isUndefined()) {
                call(data.get("quad").get("material"), "dispose");
                quads.remove(buffer);
            }
            return {};
        }, {buffer, cache.object(), renderer.get("_quadCache"), holder});
        holder.set("listener", dispose);
        call(destination, "addEventListener", {"dispose", dispose});
        cache.set(destination, buffer);
    }

    const auto currentOutput = call(renderer, "getOutputRenderTarget");
    buffer.set("depthBuffer", renderer.get("depth"));
    buffer.set("stencilBuffer", renderer.get("stencil"));
    if (currentOutput.isNull()) {
        call(buffer, "setSize", {size.get("width"), size.get("height"), 1});
    } else {
        call(buffer, "setSize", {currentOutput.get("width"), currentOutput.get("height"), currentOutput.get("depth")});
    }
    const auto ratio = output.toBoolean() ? JSValue(1) : destination.get("_pixelRatio");
    for (const auto& [field, canvasField] : {std::pair{"viewport", "_viewport"}, std::pair{"scissor", "_scissor"}}) {
        auto rect = buffer.get(field);
        call(rect, "copy", {destination.get(output.toBoolean() ? field : canvasField)});
        call(rect, "multiplyScalar", {ratio});
    }
    buffer.set("scissorTest", destination.get(output.toBoolean() ? "scissorTest" : "_scissorTest"));
    for (const auto* field : {"multiview", "useArrayDepthTexture", "_autoAllocateDepthBuffer"})
        buffer.set(field, currentOutput.isNull() ? JSValue(false) : currentOutput.get(field));
    for (const auto* field : {"resolveDepthBuffer", "resolveStencilBuffer", "storeMultisampledColorBuffer",
                               "storeMultisampledDepthBuffer", "storeMultisampledStencilBuffer"})
        buffer.set(field, currentOutput.isNull() ? JSValue(true) : currentOutput.get(field));
    return buffer;
}

template <typename Function>
void forEach(const JSValue& array, Function&& function) {
    const auto count = array.get("length").toNumber();
    for (double i = 0; i < count; ++i) function(array.get(JSValue(i)));
}

JSValue updateCamera(const JSValue& renderer, const Args& args, const Args&) {
    auto camera = argument(args, 0);
    const auto useXRCamera = argument(args, 1);
    const auto xr = renderer.get("xr");
    if (!xr.isObject() || xr.get("isPresenting").strictEquals(false) || useXRCamera.strictEquals(false)) {
        const auto forSubCameras = [&](auto update) {
            if (!camera.get("isArrayCamera").toBoolean()) return;
            auto iterator = getJSIterator(camera.get("cameras"));
            while (auto subCamera = stepJSIterator(iterator)) {
                try { update(*subCamera); }
                catch (...) { closeJSIterator(iterator, std::current_exception()); }
            }
        };
        bool projectionMatrixNeedsUpdate = false;
        if (renderer.get("reversedDepthBuffer").strictEquals(true) && !camera.get("reversedDepth").strictEquals(true)) {
            camera.set("_reversedDepth", true);
            forSubCameras([](JSValue subCamera) { subCamera.set("_reversedDepth", true); });
            projectionMatrixNeedsUpdate = true;
        }
        const auto coordinates = renderer.get("coordinateSystem");
        if (!camera.get("coordinateSystem").strictEquals(coordinates)) {
            camera.set("coordinateSystem", coordinates);
            forSubCameras([&](JSValue subCamera) { subCamera.set("coordinateSystem", coordinates); });
            projectionMatrixNeedsUpdate = true;
        }
        if (projectionMatrixNeedsUpdate) {
            call(camera, "updateProjectionMatrix");
            forSubCameras([](const JSValue& subCamera) { call(subCamera, "updateProjectionMatrix"); });
        }
    }
    if (camera.get("parent").isNull() && camera.get("matrixWorldAutoUpdate").strictEquals(true))
        call(camera, "updateMatrixWorld");
    if (useXRCamera.strictEquals(true) && xr.isObject() && xr.get("enabled").strictEquals(true) &&
        xr.get("isPresenting").strictEquals(true)) {
        if (xr.get("cameraAutoUpdate").strictEquals(true)) call(xr, "updateCamera", {camera});
        return call(xr, "getCamera");
    }
    return camera;
}

void projectObject(const JSValue& renderer, const JSValue& object, const JSValue& camera, const JSValue& list,
                   const JSValue& frustum, const JSValue& projection, const JSValue& position, JSValue groupOrder,
                   JSValue clippingContext) {
    if (object.get("visible").strictEquals(false)) return;
    if (call(object.get("layers"), "test", {camera.get("layers")}).toBoolean()) {
        if (object.get("isGroup").toBoolean()) {
            groupOrder = object.get("renderOrder");
            if (object.get("isClippingGroup").toBoolean() && object.get("enabled").toBoolean())
                clippingContext = call(clippingContext, "getGroupContext", {object});
        } else if (object.get("isLOD").toBoolean()) {
            if (object.get("autoUpdate").strictEquals(true)) call(object, "update", {camera});
        } else if (object.get("isLight").toBoolean()) {
            call(list, "pushLight", {object});
        } else if (object.get("isMesh").toBoolean() &&
                   (!object.get("frustumCulled").toBoolean() || call(object, "intersectsFrustum", {frustum}).toBoolean())) {
            const auto geometry = object.get("geometry");
            const auto material = object.get("material");
            if (renderer.get("sortObjects").strictEquals(true)) {
                if (geometry.get("boundingSphere").isNull()) call(geometry, "computeBoundingSphere");
                call(position, "copy", {geometry.get("boundingSphere").get("center")});
                call(position, "applyMatrix4", {object.get("matrixWorld")});
                call(position, "applyMatrix4", {projection});
            }
            const auto push = [&](const JSValue& selected, const JSValue& group) {
                if (selected.isObject() && selected.get("visible").toBoolean())
                    call(list, "push", {object, geometry, selected, groupOrder, position.get("z"), group, clippingContext});
            };
            if (material.type() == JSValue::Type::Array)
                forEach(geometry.get("groups"), [&](const JSValue& group) { push(material.get(group.get("materialIndex")), group); });
            else push(material, nullptr);
        }
    }
    forEach(object.get("children"), [&](const JSValue& child) {
        projectObject(renderer, child, camera, list, frustum, projection, position, groupOrder, clippingContext);
    });
}

template <typename Function>
JSValue asyncResult(Function&& function) {
    try {
        return resolveNativePromise(function());
    } catch (...) {
        return rejectNativePromise(nativeExceptionValue(std::current_exception()));
    }
}

void increment(JSValue target, const char* name) {
    target.set(name, target.get(name).toNumber() + 1);
}

void trackReadbackMemory(const JSValue& info, const JSValue& target) {
    JSWeakMap memoryMap(info.get("memoryMap"));
    if (memoryMap.has(target)) return;

    call(info, "createReadbackBuffer", {target});

    auto holder = JSValue::object();
    const auto listener = JSValue::function(+[](const JSValue& target, const Args&, const Args& captures) -> JSValue {
        call(target, "removeEventListener", {"dispose", captures[1].get("listener")});
        const auto map = captures[0].get("memoryMap");
        if (map.strictEquals(captures[2]) && JSWeakMap(map).has(target))
            call(captures[0], "destroyReadbackBuffer", {target});
        return {};
    }, {info, holder, memoryMap.object()});
    holder.set("listener", listener);
    call(target, "addEventListener", {"dispose", listener});
}

std::size_t byteIndex(double value) {
    if (value < 0 || std::trunc(value) != value || !std::isfinite(value) ||
        value > 9007199254740991.0 || value >= static_cast<double>(std::numeric_limits<std::size_t>::max()))
        throw JSRangeError("Invalid compute readback byte range");
    return static_cast<std::size_t>(value);
}

std::uint32_t framebufferIndex(const JSValue& value) {
    const auto index = byteIndex(value.toNumber());
    if (index > UINT32_MAX) throw JSRangeError("Invalid render target face or mip level");
    return static_cast<std::uint32_t>(index);
}

std::uint32_t stencilClearValue(const JSValue& value) {
    const double number = value.toNumber();
    if (!std::isfinite(number)) return 0;
    constexpr double modulus = 4294967296.0;
    const auto truncated = std::fmod(std::trunc(number), modulus);
    return static_cast<std::uint32_t>(truncated < 0 ? truncated + modulus : truncated);
}

// JavaScript signed right shift converts the dimension to a 32-bit integer first.
int mipDimension(const JSValue& value, unsigned mip) {
    return static_cast<std::int32_t>(stencilClearValue(value)) >> (mip & 31);
}

void updateContextRectangles(JSValue context, const JSValue& canvas, const JSValue& target, unsigned mip) {
    const auto viewport = target.isNull() ? canvas.get("_viewport") : target.get("viewport");
    const auto scissor = target.isNull() ? canvas.get("_scissor") : target.get("scissor");
    const auto ratio = target.isNull() ? canvas.get("_pixelRatio") : JSValue(1);
    const auto update = [&](JSValue rect, const JSValue& source) {
        call(rect, "copy", {source});
        call(rect, "multiplyScalar", {ratio});
        call(rect, "floor");
        for (const auto* axis : {"width", "height"}) rect.set(axis, mipDimension(rect.get(axis), mip));
    };
    auto value = context.get("viewportValue");
    update(value, viewport);
    const auto minDepth = viewport.get("minDepth"), maxDepth = viewport.get("maxDepth");
    value.set("minDepth", minDepth.isUndefined() ? JSValue(0) : minDepth);
    value.set("maxDepth", maxDepth.isUndefined() ? JSValue(1) : maxDepth);
    update(context.get("scissorValue"), scissor);
}

void finishContextRectangles(JSValue context, const JSValue& canvas) {
    const auto width = context.get("width").toNumber(), height = context.get("height").toNumber();
    auto scissor = context.get("scissorValue");
    for (const auto* field : {"x", "y", "width", "height"})
        scissor.set(field, std::max(0., scissor.get(field).toNumber()));
    const auto clamp = [&](const char* axis, const char* size, double limit) {
        const auto offset = scissor.get(axis).toNumber();
        if (offset + scissor.get(size).toNumber() > limit) scissor.set(size, std::max(0., limit - offset));
    };
    clamp("x", "width", width);
    clamp("y", "height", height);
    const auto screen = nativeVector4Constructor().construct({0, 0, width, height});
    context.set("viewport", !call(context.get("viewportValue"), "equals", {screen}).toBoolean());
    context.set("scissor", canvas.get("_scissorTest").toBoolean() && !call(scissor, "equals", {screen}).toBoolean());
}

void setContextColor(JSValue context, const std::array<double, 4>& color) {
    auto value = context.get("clearColorValue");
    std::size_t index = 0;
    for (const auto* channel : {"r", "g", "b", "a"}) value.set(channel, color[index++]);
}
}

struct Renderer::State {
    using Token = std::weak_ptr<State>;
    static constexpr auto tokenType = "Renderer.State";
    VulkanRendererParameters parameters;
    VulkanRenderer* backend;
    // A backend supplied by reference may itself belong to another renderer.
    std::shared_ptr<VulkanRenderer> backendLease;
    std::function<void()> cleanupBackend;
    struct OwnedAnimation {
        JSValue manager;
        JSValue nativeContext;
    };
    std::vector<OwnedAnimation> ownedAnimations;
    Color initialClearColor{0, 0, 0};
    double initialClearAlpha;
    NodeFrame frame;
    JSWeakMap programs;
    JSWeakMap readbackTargets;
    JSWeakMap renderTargetData;
    std::vector<JSValue> nestedRenderLists;
    JSSet trackedRenderTargets;
    std::size_t renderDepth = 0;
    unsigned activeOperations = 0;
    struct Operation {
        State& state;
        VulkanRenderer::ResourceScope resources;
        explicit Operation(State& state) : state(state), resources(&state) { ++state.activeOperations; }
        ~Operation() { --state.activeOperations; }
    };
    JSValue fallbackScene;

    struct RenderTargetSelection {
        JSValue target, mrt;
        std::uint32_t face, mip;
    };

    JSValue getRenderTargetData(const JSValue& target) {
        auto data = renderTargetData.get(target);
        if (data.isUndefined()) {
            data = JSValue::object();
            renderTargetData.set(target, data);
        }
        return data;
    }

    // Attachment images have already been allocated for this target and mip.
    void updateContextAttachments(JSValue context, const JSValue& renderer, const JSValue& target, unsigned mip) {
        if (target.isNull()) {
            const auto size = call(renderer, "getDrawingBufferSize", {nativeVector2Constructor().construct()});
            context.set("textures", nullptr);
            context.set("depthTexture", nullptr);
            context.set("width", size.get("width"));
            context.set("height", size.get("height"));
            context.set("depth", renderer.get("depth"));
            context.set("stencil", renderer.get("stencil"));
            return;
        }
        const auto textures = target.get("textures");
        const auto texture = textures.length() ? textures.get(JSValue(0)) : target.get("depthTexture");
        const auto size = VulkanNodeRender::getTextureSize(texture);
        context.set("width", size.width);
        context.set("height", size.height);
        context.set("textures", textures);
        context.set("depthTexture", VulkanNodeRender::getTargetDepthTexture(*backend, target, mip));
        context.set("renderTarget", target);
        context.set("depth", target.get("depthBuffer"));
        context.set("stencil", target.get("stencilBuffer"));
    }

    // XR registers a borrowed color image on this backend's texture record. Look
    // it up for each pass: both the image and its eye views may change each frame.
    JSValue externalColor(const JSValue& renderer, const JSValue& target) const {
        if (!target.isObject()) return {};
        const auto textures = target.get("textures");
        if (!textures.isObject() || !textures.length()) return {};
        const auto backendObject = renderer.get("backend");
        if (!backendObject.get("isWebGPUBackend").strictEquals(true)) return {};
        const auto records = backendObject.get("data");
        if (!records.isObject()) return {};
        const auto data = JSWeakMap(records).get(textures.get("0"));
        return data.isObject() && data.get("externalTexture").strictEquals(true) ? data : JSValue{};
    }

    void bindTarget(const JSValue& renderer, const RenderTargetSelection& selection, bool copyingScreenDepth = false,
                    const JSValue& eyeView = {}) {
        const auto& target = selection.target;
        const bool reversedDepth = renderer.get("reversedDepthBuffer").strictEquals(true);
        const auto external = externalColor(renderer, target);
        VulkanNodeRender::setRenderTarget(*backend, target, selection.face, selection.mip, reversedDepth,
                                         external.isUndefined() ? JSValue{} : external.get("texture"), eyeView,
                                         external.isUndefined() ? JSValue{} : external.get("xrViewDescriptors"));
        if (!target.isObject()) {
            const auto canvas = renderer.get("_canvasTarget");
            const double ratio = canvas.get("_pixelRatio").toNumber();
            const auto rectangle = [&](const char* field) {
                const auto rect = canvas.get(field);
                return Vector4(std::floor(rect.get("x").toNumber() * ratio), std::floor(rect.get("y").toNumber() * ratio),
                    std::floor(rect.get("z").toNumber() * ratio), std::floor(rect.get("w").toNumber() * ratio));
            };
            backend->setViewport(rectangle("_viewport"));
            backend->setScissor(rectangle("_scissor"));
            backend->setScissorTest(canvas.get("_scissorTest").toBoolean());
            if (renderer.get("depth").strictEquals(true) || renderer.get("stencil").strictEquals(true))
                VulkanNodeRender::updateScreenDepth(*backend, renderer.get("stencil").strictEquals(true),
                    reversedDepth, framebufferIndex(renderer.get("currentSamples")), copyingScreenDepth);
            return;
        }

        trackRenderTarget(renderer, target);
    }

    void trackRenderTarget(const JSValue& renderer, const JSValue& target) {
        auto data = getRenderTargetData(target);
        if (data.get("onDispose").isCallable()) return;
        const auto ref = createNativeWeakRef(target);
        const auto map = std::make_shared<JSWeakValue>(renderTargetData.object());
        const auto listener = JSValue::function(+[](const JSValue& target, const Args&, const Args& captures) -> JSValue {
            call(target, "removeEventListener", {"dispose", captures[0].get("onDispose")});
            const auto map = std::static_pointer_cast<JSWeakValue>(captures[1].hostPayload("Renderer.RenderTargetData"));
            if (const auto value = map->lock()) JSWeakMap(*value).remove(target);
            JSSet(captures[3]).remove(captures[4]);
            auto memory = captures[2];
            memory.set("renderTargets", memory.get("renderTargets").toNumber() - 1);
            return {};
        }, {data, JSValue::hostObject(map, map.get(), "Renderer.RenderTargetData"), renderer.get("info").get("memory"),
            trackedRenderTargets.object(), ref});
        call(target, "addEventListener", {"dispose", listener});
        data.set("onDispose", listener);
        trackedRenderTargets.add(ref);
        increment(renderer.get("info").get("memory"), "renderTargets");
    }

    void initRenderTarget(const JSValue& renderer, const JSValue& target) {
        if (!backend || renderer.get("_initialized").strictEquals(false))
            throw std::logic_error("THREE.Renderer: .initRenderTarget() called before the backend is initialized. Use \"await renderer.init();\" before using this method.");
        const auto external = externalColor(renderer, target);
        VulkanNodeRender::initRenderTarget(*backend, target, renderer.get("reversedDepthBuffer").strictEquals(true),
                                           external.isUndefined() ? JSValue{} : external.get("texture"),
                                           external.isUndefined() ? JSValue{} : external.get("xrViewDescriptors"));
        trackRenderTarget(renderer, target);
        const auto context = call(renderer.get("_renderContexts"), "get", {target});
        updateContextAttachments(context, renderer, target, 0);
        call(renderer.get("backend"), "initRenderTarget", {context});
    }

    using OutputLayout = std::vector<std::pair<std::string, std::string>>;

    struct GraphicsProgram {
        struct Shaders {
            std::vector<std::uint32_t> vertex, fragment;
        };

        struct BindingState {
            bool initialized = false;
        };

        WGSLGraphicsProgram nodes;
        std::shared_ptr<const Shaders> shaders;
        std::shared_ptr<BindingState> bindings;
        OutputLayout outputs;
        static constexpr auto tag = "Renderer.GraphicsProgram";

        static std::vector<JSNativeOwnerNode> ownership(const JSValue& self) {
            const auto compiled = std::static_pointer_cast<GraphicsProgram>(self.hostPayload(tag));
            const auto& program = compiled->nodes;
            JSNativeOwnerNode owner{compiled, {&program.updateNodes, &program.updateBeforeNodes, &program.updateAfterNodes}, {}};
            for (const auto& input : program.attributes) owner.roots.push_back(&input.node);
            for (const auto& binding : program.storageBindings) owner.roots.push_back(&binding.node);
            for (const auto& binding : program.uniformBindings)
                for (const auto& field : binding.fields) owner.roots.push_back(&field.node);
            for (const auto& binding : program.textureBindings) owner.roots.push_back(&binding.node);
            return {std::move(owner)};
        }
    };

#ifdef THREECPP_HAS_NATIVE_TINT
    static std::optional<OutputLayout> graphicsOutputLayout(const JSValue& renderer) {
        const auto target = call(renderer, "getRenderTarget");
        if (target.isNull()) return OutputLayout{};
        if (!target.isObject()) return std::nullopt;
        const auto textures = target.get("textures");
        if (textures.type() != JSValue::Type::Array) return std::nullopt;

        // MRTNode chooses WGSL output locations by attachment name. The context key only uses formats.
        OutputLayout outputs;
        outputs.reserve(textures.length());
        const auto textureType = nativeNodeUtilsBinding("getTextureType");
        for (std::uint32_t i = 0; i < textures.length(); ++i) {
            const auto texture = textures.get(JSValue(i));
            if (!texture.isObject()) return std::nullopt;
            const auto name = texture.get("name");
            if (name.type() != JSValue::Type::String) return std::nullopt;
            const auto type = textureType.call({}, {texture});
            if (type.type() != JSValue::Type::String) return std::nullopt;
            outputs.emplace_back(name.string(), type.string());
        }
        return outputs;
    }

    static bool matchesVertexAttributes(const WGSLGraphicsProgram& program, const JSValue& geometry) {
        return std::all_of(program.attributes.begin(), program.attributes.end(), [&](const auto& input) {
            // The geometry key records attribute size and normalization, but does not cover array types.
            return !input.inferredType.empty() &&
                input.inferredType == WGSLVertexAttribute::inferType(input.resolve(geometry));
        });
    }

    static std::shared_ptr<GraphicsProgram> graphicsProgramFor(const JSValue& renderObject, const JSValue& object,
        const JSValue& renderer, const JSValue& scene, const JSValue& camera, const JSValue& lights,
        const JSValue& material, const JSValue& clippingContext) {
        // Array camera accessors currently allocate or replace shared matrix arrays during build.
        // Overrides temporarily borrow node properties from the source material for each draw.
        const auto outputs = renderObject.isObject() && !camera.get("isArrayCamera").toBoolean() &&
            !material.strictEquals(scene.get("overrideMaterial")) ? graphicsOutputLayout(renderer) : std::nullopt;
        const bool cacheable = outputs.has_value();
        JSValue data, holder;
        std::shared_ptr<GraphicsProgram> previous;
        const auto geometryKey = cacheable ? call(renderObject, "getGeometryCacheKey") : JSValue{};
        if (cacheable) {
            data = call(renderer.get("_nodes"), "get", {renderObject});
            holder = data.getInternalSlot(GraphicsProgram::tag);
            if (holder.isObject() && holder.get("camera").strictEquals(camera) &&
                holder.get("scene").strictEquals(scene) && holder.get("geometryKey").strictEquals(geometryKey) &&
                holder.get("side").strictEquals(material.get("side")) &&
                holder.get("fragmentNode").strictEquals(material.get("fragmentNode")) &&
                holder.get("vertexNode").strictEquals(material.get("vertexNode"))) {
                const auto cached = std::static_pointer_cast<GraphicsProgram>(holder.hostPayload(GraphicsProgram::tag));
                if (cached->outputs == *outputs && matchesVertexAttributes(cached->nodes, object.get("geometry"))) {
                    if (cached->nodes.textureBindings.empty()) return cached;
                    // Texture properties can change the generated shader and binding layout independently of the material.
                    previous = cached;
                }
            }
        }
        auto compiled = std::make_shared<GraphicsProgram>();
        auto& nodes = compiled->nodes;
        nodes = buildWGSLGraphicsProgram(object, renderer, scene, camera, lights, material, clippingContext);
        if (previous && previous->nodes.vertexSource == nodes.vertexSource &&
                        previous->nodes.fragmentSource == nodes.fragmentSource) {
            compiled->shaders = previous->shaders;
            compiled->bindings = previous->bindings;
        } else {
            auto vertex = VulkanWgslCompiler::compile(nodes.vertexSource, "main", "TSL vertex");
            if (!vertex.compiled) throw std::runtime_error(vertex.diagnostics);
            auto fragment = VulkanWgslCompiler::compile(nodes.fragmentSource, "main", "TSL fragment");
            if (!fragment.compiled) throw std::runtime_error(fragment.diagnostics);
            compiled->shaders = std::make_shared<GraphicsProgram::Shaders>(GraphicsProgram::Shaders{
                std::move(vertex.spirv), std::move(fragment.spirv)});
        }
        if (cacheable && outputs == graphicsOutputLayout(renderer) && matchesVertexAttributes(nodes, object.get("geometry"))) {
            if (!compiled->bindings && !nodes.textureBindings.empty() && !nodes.uniformBindings.empty())
                compiled->bindings = std::make_shared<GraphicsProgram::BindingState>();
            compiled->outputs = *outputs;
            holder = JSValue::hostObject(compiled, compiled.get(), GraphicsProgram::tag);
            static const auto hooks = [] {
                auto methods = std::make_shared<JSHostObjectHooks>();
                methods->nativeOwnership = GraphicsProgram::ownership;
                return methods;
            }();
            holder.setHostHooks(hooks);
            holder.set("camera", camera);
            holder.set("scene", scene);
            holder.set("geometryKey", geometryKey);
            holder.set("side", material.get("side"));
            holder.set("fragmentNode", material.get("fragmentNode"));
            holder.set("vertexNode", material.get("vertexNode"));
            data.setInternalSlot(GraphicsProgram::tag, holder);
        }
        return compiled;
    }
#endif

    // A draw can be submitted immediately or kept alive until its array layer is rendered.
    struct PreparedDraw {
        VulkanNodeRender::Draw command;
        std::shared_ptr<const GraphicsProgram> program;
        std::vector<VulkanNodeRender::Attribute> attributes;
        std::vector<std::vector<std::byte>> uniformData;
        std::vector<VulkanNodeRender::UniformBinding> uniforms;
        std::vector<VulkanNodeRender::StorageBinding> storage;
        std::vector<std::pair<std::size_t, std::size_t>> cameraIndexes;
        std::vector<VulkanNodeRender::TextureBinding> textures;
        std::vector<JSValue> attachmentBlendModes;
        bool initializeBindings = false;

        void readUniforms() {
            uniformData.reserve(program->nodes.uniformBindings.size());
            for (const auto& uniform : program->nodes.uniformBindings) uniformData.push_back(uniform.bytes());
        }

        std::span<const VulkanNodeRender::UniformBinding> uniformViews(std::uint32_t cameraIndex) {
            for (const auto& [uniform, offset] : cameraIndexes)
                std::memcpy(uniformData[uniform].data() + offset, &cameraIndex, sizeof(cameraIndex));
            for (std::size_t i = 0; i < uniforms.size(); ++i) uniforms[i].bytes = uniformData[i];
            return uniforms;
        }

        void submit(VulkanRenderer& backend, VulkanNodeRender::PassState& pass, const JSValue& renderer,
                    std::uint32_t cameraIndex = 0) {
            if (initializeBindings) {
                command.readInitialUniforms = [this, cameraIndex] {
                    readUniforms();
                    program->bindings->initialized = true;
                    initializeBindings = false;
                    return uniformViews(cameraIndex);
                };
            } else {
                command.readInitialUniforms = {};
                command.uniforms = uniformViews(cameraIndex);
            }
            command.vertex = program->shaders->vertex;
            command.fragment = program->shaders->fragment;
            command.attributes = attributes;
            command.storage = storage;
            command.textures = textures;
            command.attachmentBlendModes = attachmentBlendModes;
            VulkanNodeRender::draw(backend, command, pass, renderer);
        }
    };

    struct LayeredDraws {
        struct CopyStage {
            std::size_t drawCount;
            VulkanNodeRender::FramebufferCopy copy;
        };
        explicit LayeredDraws(std::uint32_t count) : layers(count) {}
        std::vector<std::vector<std::size_t>> layers;
        std::vector<PreparedDraw> draws;
        std::vector<CopyStage> copies;
    };

    struct ViewState {
        double pixelRatio = 1;
        double minDepth = 0;
        double maxDepth = 1;
        std::optional<VulkanNodeRender::Viewport> viewport;
        Vector4 scissor;
        std::optional<LayeredDraws> layered;
    };

    struct ActivePass {
        const RenderTargetSelection& target;
        ViewState& views;
        VulkanNodeRender::PassState& commands;
        bool drawing = false;
    };
    ActivePass* currentPass = nullptr;

    const Color& getClearColor() const { return backend ? backend->getClearColor() : initialClearColor; }
    double getClearAlpha() const { return backend ? backend->getClearAlpha() : initialClearAlpha; }

    void setClearColor(const Color& color, double alpha) {
        if (backend) {
            backend->setClearColor(color, alpha);
        } else {
            initialClearColor.copy(color);
            initialClearAlpha = alpha;
        }
    }

    std::array<double, 4> clearColorValue(const JSValue& renderer) const {
        const auto& color = getClearColor();
        const auto alpha = getClearAlpha();
        const auto scale = renderer.get("alpha").strictEquals(true) ? alpha : 1;
        return {color.r * scale, color.g * scale, color.b * scale, alpha};
    }

    void clear(const JSValue& renderer, const Args& args) {
        Operation scope(*this);
        if (!backend || !renderer.get("_initialized").strictEquals(true))
            throw std::logic_error("THREE.Renderer: .clear() called before the backend is initialized. Use \"await renderer.init();\" before using this method.");
        const auto explicitTarget = renderer.get("_renderTarget");
        const auto clearTarget = explicitTarget.toBoolean() ? explicitTarget : call(renderer, "_getFrameBufferTarget");
        const RenderTargetSelection selected{clearTarget, nullptr,
            framebufferIndex(call(renderer, "getActiveCubeFace")), framebufferIndex(call(renderer, "getActiveMipmapLevel"))};
        const bool offscreen = selected.target.isObject();
        // The manual clear obtains attachment metadata from mip zero.
        if (offscreen && selected.mip) bindTarget(renderer, {selected.target, nullptr, 0, 0});
        else bindTarget(renderer, selected);
        auto context = offscreen ? call(renderer.get("_renderContexts"), "get", {selected.target, nullptr, -1}) : JSValue{};
        if (offscreen) {
            updateContextAttachments(context, renderer, selected.target, 0);
            if (selected.mip) bindTarget(renderer, selected);
        }
        const auto clearColor = clearColorValue(renderer);
        const auto clearDepth = call(renderer, "getClearDepth");
        const auto clearStencil = call(renderer, "getClearStencil");
        if (offscreen) {
            setContextColor(context, clearColor);
            context.set("clearDepthValue", clearDepth);
            context.set("clearStencilValue", clearStencil);
            context.set("activeCubeFace", selected.face);
            context.set("activeMipmapLevel", selected.mip);
        }
        if (offscreen && selected.target.get("depthBuffer").strictEquals(true))
            getRenderTargetData(selected.target).set("depthInitialized", true);
        VulkanNodeRender::clear(*backend, selected.target, argument(args, 0, true).toBoolean(),
            argument(args, 1, true).toBoolean() && (offscreen || renderer.get("depth").toBoolean()),
            argument(args, 2, true).toBoolean() && (offscreen || renderer.get("stencil").toBoolean()),
            clearColor, clearDepth.toNumber(), stencilClearValue(clearStencil));
        if (offscreen && renderer.get("_renderTarget").isNull()) renderOutput(renderer, clearTarget);
    }

    void copyFramebufferToTexture(const JSValue& renderer, const JSValue& texture, const JSValue& rectangle) {
        const auto area2 = rectangle.isObject() && rectangle.get("isVector2").toBoolean();
        const auto area4 = !area2 && rectangle.isObject() && rectangle.get("isVector4").toBoolean();
        const auto whole = rectangle.isNull() || rectangle.isUndefined();
        if (!whole && !area2 && !area4) {
            ThreeUtils::error({"Renderer.copyFramebufferToTexture: Invalid rectangle."});
            return;
        }
        if (!backend || !renderer.get("_initialized").strictEquals(true))
            throw std::logic_error("Renderer has not been initialized");
        const auto image = texture.get("image");
        const auto dimension = [&](double value) {
            return framebufferIndex(whole ? value : std::floor(value));
        };
        const std::array area{whole ? 0u : dimension(rectangle.get("x").toNumber()),
            whole ? 0u : dimension(rectangle.get("y").toNumber()),
            dimension(area4 ? rectangle.get("z").toNumber() : image.get("width").toNumber()),
            dimension(area4 ? rectangle.get("w").toNumber() : image.get("height").toNumber())};
        const auto context = renderer.get("_currentRenderContext");
        const bool depth = texture.get("isDepthTexture").toBoolean();
        JSValue target, attachment;
        if (context.isObject()) {
            // A scene callback can still see the attachments from the last render
            // that used this context, before the incoming target is installed.
            target = context.get("renderTarget");
            if (target.isObject())
                attachment = depth ? context.get("depthTexture") : context.get("textures").get(JSValue(0));
        } else {
            const auto selected = renderer.get("_renderTarget");
            target = selected.toBoolean() ? selected : call(renderer, "_getFrameBufferTarget");
            if (target.isObject()) {
                bindTarget(renderer, {target, nullptr, 0, 0});
                attachment = depth ? VulkanNodeRender::getTargetDepthTexture(*backend, target, 0)
                                   : target.get("textures").get(JSValue(0));
            }
        }
        if (!target.isObject()) bindTarget(renderer, {nullptr, nullptr, 0, 0}, depth);
        const auto current = currentPass;
        const auto samples = renderer.get("currentSamples").toNumber() >= 4 ? 4u : 1u;
        auto copy = VulkanNodeRender::prepareFramebufferCopy(*backend, texture, target, attachment, renderer, area, samples);
        const auto contextDepth = context.isObject() ? context.get("depthTexture") : JSValue{};
        if (current && current->drawing && current->views.layered && contextDepth.isObject() &&
            contextDepth.get("isArrayTexture").strictEquals(true)) {
            auto& layered = *current->views.layered;
            layered.copies.push_back({layered.draws.size(), std::move(copy)});
        } else {
            auto* pass = current && current->drawing && current->target.target.strictEquals(target)
                ? &current->commands : nullptr;
            const bool resolve = !depth && target.isObject() && pass && current->target.face == 0 &&
                current->target.mip == 0 && target.get("samples").toNumber() > 1;
            if (target.isObject() && (resolve || (pass && pass->pendingClear))) bindTarget(renderer, current->target);
            VulkanNodeRender::copyFramebufferToTexture(*backend, copy, 0, resolve, pass);
        }
        call(renderer.get("inspector"), "copyFramebufferToTexture", {texture});
    }

    State(VulkanRendererParameters parameters, VulkanRenderer* backend)
        : parameters(parameters), backend(backend), backendLease(backend ? backend->weak_from_this().lock() : nullptr),
          initialClearAlpha(parameters.alpha ? 0 : 1) {
        if (backend) cleanupBackend = backend->makeRendererResourceCleanup(this);
    }

    ~State() {
        for (const auto& animation : ownedAnimations) {
            closeRendererAnimationRequests(animation.manager);
            if (!animation.nativeContext.isUndefined())
                closeNativeAnimationFrameContext(animation.nativeContext);
        }
        if (cleanupBackend) cleanupBackend();
    }

    static std::shared_ptr<State> lock(const JSValue& token) {
        const auto weak = std::static_pointer_cast<Token>(token.hostPayload(tokenType));
        const auto state = weak ? weak->lock() : nullptr;
        if (!state) throw std::logic_error("Renderer has been destroyed");
        return state;
    }

    void initManagers(JSValue renderer, JSValue nodes, const JSValue& token) {
        const auto map = nativeDataMapConstructor();
        const auto resetMap = map.get("prototype").get("dispose");
        nodes.set("getCustomProgramCacheKey", JSValue::function(+[](const JSValue& self, const Args& args,
                                                                      const Args&) -> JSValue {
            const auto material = argument(args, 0);
            const auto scene = argument(args, 1);
            if (!material.isObject()) return "";

            const auto custom = material.get("customProgramCacheKey");
            if (!custom.isCallable()) return "";
            if (scene.isObject() && material.strictEquals(scene.get("overrideMaterial"))) {
                return custom.call(material);
            }

            const auto dataMapGet = self.get("get");
            auto data = dataMapGet.call(self, {material});
            const auto version = material.get("version");
            if (!data.hasOwn("cacheKeyVersion") || !data.get("cacheKeyVersion").strictEquals(version)) {
                data.set("cacheKeyVersion", version);
                data.set("cacheKey", custom.call(material));
            }
            return data.get("cacheKey");
        }, {}, "getCustomProgramCacheKey", 2));
        nodes.set("getCacheKey", JSValue::function(+[](const JSValue& self, const Args& args,
                                                         const Args& captures) -> JSValue {
            const auto scene = argument(args, 0);
            const auto lightsNode = argument(args, 1);
            const auto renderer = captures[0];
            auto values = JSValue::array();

            auto output = renderer.get("_outputRenderTarget");
            values.set(values.length(), output.isObject() && output.get("multiview").toBoolean() ? 1 : 0);

            const auto lighting = renderer.get("lighting");
            const bool lightingEnabled = lighting.isObject() && lighting.get("enabled").toBoolean();
            values.set(values.length(), lightingEnabled ? 1 : 0);
            if (lightingEnabled) {
                if (lightsNode.isObject() && lightsNode.get("getCacheKey").isCallable())
                    values.set(values.length(), lightsNode.get("getCacheKey").call(lightsNode, {true}));
                else
                    values.set(values.length(), 0);

                const auto shadowMap = renderer.get("shadowMap");
                if (shadowMap.isObject()) {
                    values.set(values.length(), shadowMap.get("enabled").toBoolean() ? 1 : 0);
                    values.set(values.length(), shadowMap.get("type"));
                } else {
                    // WebGPU's NodeManager treats an absent shadow manager as the
                    // disabled/default state. Keep the key stable for renderers
                    // that have not initialized shadows yet.
                    values.set(values.length(), 0);
                    values.set(values.length(), 0);
                }

                const auto environment = scene.isObject() ? scene.get("environmentNode") : JSValue{};
                if (environment.isObject() && environment.get("getCacheKey").isCallable())
                    values.set(values.length(), environment.get("getCacheKey").call(environment));
            }

            const auto fog = scene.isObject() ? scene.get("fogNode") : JSValue{};
            if (fog.isObject() && fog.get("getCacheKey").isCallable())
                values.set(values.length(), fog.get("getCacheKey").call(fog));

            const auto key = nativeNodeUtilsBinding("hashArray").call({}, {values});
            (void)self;
            return key;
        }, {renderer}, "getCacheKey", 2));
        nodes.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
            c[1].call(self);
            auto state = lock(c[0]);
            state->programs = JSWeakMap();
            state->frame = NodeFrame();
            auto nodes = self;
            nodes.set("nodeFrame", state->frame.object());
            return {};
        }, {token, resetMap}, "dispose", 0));
        renderer.set("_nodes", nodes);

        auto animation = nativeAnimationConstructor().construct({renderer, nodes, renderer.get("info")});
        trackRendererAnimationRequests(animation);
        auto& owned = ownedAnimations.emplace_back(OwnedAnimation{animation, {}});
        if (animation.get("_context").isNull()) {
            owned.nativeContext = createNativeAnimationFrameContext();
            call(animation, "setContext", {owned.nativeContext});
        }
        renderer.set("_animation", animation);
        // The Vulkan submission path owns the native allocations for these managers.
        for (const char* field : {"_geometries", "_attributes", "_pipelines", "_bindings"})
            renderer.set(field, map.construct());
        const auto noOp = JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; });
        renderer.get("_geometries").set("deleteVertexState", noOp);
        renderer.get("_geometries").set("deleteNodeAttributes", noOp);
        renderer.get("_bindings").set("deleteForRender", noOp);
        renderer.set("_objects", nativeRenderObjectsConstructor().construct({renderer, nodes, renderer.get("_geometries"),
            renderer.get("_pipelines"), renderer.get("_bindings"), renderer.get("info")}));

        auto lists = nativeRenderListsConstructor().construct();
        lists.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
            c[1].call(self);
            auto state = lock(c[0]);
            for (const auto& nested : state->nestedRenderLists) call(nested, "dispose");
            state->nestedRenderLists.clear();
            return {};
        }, {token, lists.get("dispose")}, "dispose", 0));
        renderer.set("_renderLists", lists);

        auto textures = map.construct();
        textures.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
            const auto state = lock(c[0]);
            auto refs = getJSIterator(state->trackedRenderTargets.object());
            while (const auto ref = stepJSIterator(refs)) {
                const auto target = JSWeakRef(*ref).deref();
                if (target.isUndefined()) continue;
                const auto data = state->renderTargetData.get(target);
                if (!data.isUndefined() && data.get("onDispose").isCallable())
                    data.get("onDispose").call(target);
            }
            state->trackedRenderTargets.clear();
            state->renderTargetData = JSWeakMap();
            c[1].call(self);
            return {};
        }, {token, resetMap}, "dispose", 0));
        renderer.set("_textures", textures);
    }

    static JSValue dispose(const JSValue& renderer) {
        const auto capability = createNativePromiseCapability();
        const auto finish = JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
            try {
                call(c[0], "setRenderTarget", {nullptr});
                c[1].call({});
            } catch (...) {
                c[2].call({}, {nativeExceptionValue(std::current_exception())});
            }
            return {};
        }, {renderer, capability.resolve, capability.reject});
        const auto release = JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
            const auto& renderer = c[0];
            try {
                if (renderer.get("_initialized").strictEquals(true)) {
                    for (const char* manager : {"_inspector", "_animation", "_objects", "_geometries", "_attributes",
                        "_pipelines", "_nodes", "_bindings", "_renderLists", "_renderContexts"})
                        call(renderer.get(manager), "dispose");
                    disposeFrameBufferTargets(renderer);
                    call(renderer.get("_textures"), "dispose");
                    call(renderer.get("info"), "dispose");
                    awaitNativePromise(call(renderer.get("backend"), "dispose"), c[1], c[2]);
                } else {
                    c[1].call({});
                }
            } catch (...) {
                c[2].call({}, {nativeExceptionValue(std::current_exception())});
            }
            return {};
        }, {renderer, finish, capability.reject});
        try {
            if (!renderer.get("_initPromise").isNull())
                awaitNativePromise(call(renderer, "init"), release, capability.reject);
            else
                release.call({});
        } catch (...) {
            capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return capability.promise;
    }

    static JSValue init(const JSValue& renderer, const JSValue& token) {
        auto state = lock(token);
        const auto existing = renderer.get("_initPromise");
        if (!existing.isNull()) return existing;
        const auto capability = createNativePromiseCapability();
        auto receiver = renderer;
        receiver.set("_initPromise", capability.promise);
        queueMicrotask(JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto renderer = captures[0];
            try {
                const auto state = lock(captures[1]);
                if (!state->backend) {
                    state->backendLease = std::make_shared<VulkanRenderer>(state->parameters);
                    state->backend = state->backendLease.get();
                    state->cleanupBackend = state->backend->makeRendererResourceCleanup(state.get());
                    state->setClearColor(state->initialClearColor, state->initialClearAlpha);
                }
                auto backendObject = renderer.get("backend");
                backendObject.set("renderer", renderer);
                backendObject.set("device", state->backend->getDeviceObject());
                if (backendObject.get("updateSize").isCallable()) call(backendObject, "updateSize");
                auto nodes = nativeDataMapConstructor().construct();
                nodes.set("nodeFrame", state->frame.object());
                const auto layer = call(nativeUniformFactory().call({}, {0, "int"}), "setGroup", {nativeRenderGroup()});
                nodes.set("setOutputLayerIndex", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                    auto layer = c[0];
                    layer.set("value", argument(args, 0));
                    return {};
                }, {layer}, "setOutputLayerIndex", 1));
                nodes.set("getOutputCacheKey", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
                    const auto& r = c[0];
                    return r.get("toneMapping").toString() + "," + r.get("currentColorSpace").toString() + "," +
                           r.get("xr").get("isPresenting").toString();
                }, {renderer}, "getOutputCacheKey", 0));
                nodes.set("getOutputNode", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                    const auto texture = argument(args, 0);
                    auto sample = nativeTextureNodeBinding("texture").call({}, {texture, nativeScreenNodeBinding("screenUV")});
                    if (texture.get("isArrayTexture").toBoolean()) sample = call(sample, "depth", {c[1]});
                    return nativeRenderOutputNodeBinding("renderOutput").call({}, {sample, c[0].get("toneMapping"), c[0].get("currentColorSpace")});
                }, {renderer, layer}, "getOutputNode", 1));
                state->initManagers(renderer, nodes, captures[1]);
                renderer.set("_renderContexts", nativeRenderContextsConstructor().construct({renderer}));
                call(renderer.get("_animation"), "start");
                renderer.set("_initialized", true);
            } catch (...) {
                captures[3].call({}, {nativeExceptionValue(std::current_exception())});
                return {};
            }
            captures[2].call({}, {renderer});
            return {};
        }, {renderer, token, capability.resolve, capability.reject}));
        return capability.promise;
    }

    static JSValue setAnimationLoop(const JSValue& renderer, const JSValue& callback) {
        const auto result = createNativePromiseCapability();
        try {
            const auto install = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                try {
                    call(captures[0].get("_animation"), "setAnimationLoop", {captures[1]});
                    captures[2].call({});
                } catch (...) {
                    captures[3].call({}, {nativeExceptionValue(std::current_exception())});
                }
                return {};
            }, {renderer, callback, result.resolve, result.reject});
            if (renderer.get("_initialized").strictEquals(false))
                awaitNativePromise(call(renderer, "init"), install, result.reject);
            else
                install.call({});
        } catch (...) {
            result.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return result.promise;
    }

    static JSValue computeAsync(const JSValue& renderer, const JSValue& nodes, const JSValue& size) {
        if (renderer.get("_initialized").strictEquals(true)) {
            return asyncResult([&] {
                renderer.get("compute").call(renderer, {nodes, size});
                return JSValue{};
            });
        }
        const auto capability = createNativePromiseCapability();
        try {
            auto begin = JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
                try {
                    c[0].get("compute").call(c[0], {c[1], c[2]});
                    c[3].call({});
                } catch (...) {
                    c[4].call({}, {nativeExceptionValue(std::current_exception())});
                }
                return {};
            }, {renderer, nodes, size, capability.resolve, capability.reject});
            awaitNativePromise(renderer.get("init").call(renderer), begin, capability.reject);
        } catch (...) {
            capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return capability.promise;
    }

    static JSValue clearAsync(const JSValue& renderer, const Args& args) {
        const auto capability = createNativePromiseCapability();
        try {
            auto clear = JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
                try {
                    call(c[0], "clear", {c[1], c[2], c[3]});
                    c[4].call({});
                } catch (...) {
                    c[5].call({}, {nativeExceptionValue(std::current_exception())});
                }
                return {};
            }, {renderer, argument(args, 0, true), argument(args, 1, true), argument(args, 2, true),
                capability.resolve, capability.reject});
            awaitNativePromise(call(renderer, "init"), clear, capability.reject);
        } catch (...) {
            capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return capability.promise;
    }

    void setFrame(const JSValue& renderer, const JSValue& computeNode = nullptr) {
        frame.renderer = renderer;
        frame.scene = nullptr;
        frame.objectReference = nullptr;
        frame.camera = nullptr;
        frame.material = nullptr;
        frame.compute = computeNode;
    }

    void renderObject(JSValue renderer, const Args& args) {
        if (!currentPass || !currentPass->drawing)
            throw std::logic_error("Renderer.renderObject() requires an active render pass");
        const auto object = argument(args, 0), scene = argument(args, 1), camera = argument(args, 2);
        const auto geometry = argument(args, 3), group = argument(args, 5);
        auto material = argument(args, 4);
        const auto previousSource = renderer.get("_currentSourceMaterial");
        Args callback{renderer, scene, camera, geometry, material, group};
        call(object, "onBeforeRender", callback);
        std::optional<MaterialOverride> override;
        const auto draw = [&] {
            drawObject(renderer, scene, camera, object, material, group, argument(args, 6), argument(args, 7, nullptr),
                       argument(args, 8, nullptr),
                       currentPass->target, currentPass->commands, currentPass->views);
        };
        const auto restore = [&] {
            if (override) override->restore(scene.get("overrideMaterial"));
            renderer.set("_currentSourceMaterial", previousSource);
        };
        try {
            if (material.get("allowOverride").strictEquals(true) && !scene.get("overrideMaterial").isNull()) {
                renderer.set("_currentSourceMaterial", material);
                const auto target = scene.get("overrideMaterial");
                override.emplace(target);
                MaterialOverride::apply(target, material, renderer);
                material = target;
            }
            if (material.get("transparent").strictEquals(true) && material.get("side").strictEquals(DoubleSide) &&
                material.get("forceSinglePass").strictEquals(false)) {
                material.set("side", BackSide);
                try {
                    draw();
                    material.set("side", FrontSide);
                    draw();
                } catch (...) {
                    material.set("side", DoubleSide);
                    throw;
                }
                material.set("side", DoubleSide);
            } else {
                draw();
            }
        } catch (...) {
            restore();
            throw;
        }
        restore();
        callback[4] = material;
        call(object, "onAfterRender", callback);
    }

    void drawObject(const JSValue& renderer, const JSValue& scene, const JSValue& camera, const JSValue& object,
                    const JSValue& material, const JSValue& group, const JSValue& lights,
                    const JSValue& clippingContext, const JSValue& passId, const RenderTargetSelection& target,
                    VulkanNodeRender::PassState& pass, ViewState& views) {
#ifdef THREECPP_HAS_NATIVE_TINT
        const auto renderObjects = renderer.get("_objects");
        JSValue renderObject;
        if (renderObjects.isObject() && renderObjects.get("get").isCallable()) {
            renderObject = call(renderObjects, "get", {object, material, scene, camera, lights,
                renderer.get("_currentRenderContext"), clippingContext, passId});
            renderObject.set("drawRange", object.get("geometry").get("drawRange"));
            renderObject.set("group", group);
        }
        const auto drawObjectValue = renderObject.isObject() ? renderObject.get("object") : object;
        const auto drawMaterial = renderObject.isObject() ? renderObject.get("material") : material;
        const auto geometry = renderObject.isObject() ? renderObject.get("geometry") : object.get("geometry");
        const auto range = geometry.get("drawRange");
        const auto index = geometry.get("index");
        const auto position = geometry.get("attributes").get("position");
        const auto count = (index.isNull() ? position : index).get("count").toNumber();
        double start = range.get("start").toNumber();
        double end = start + range.get("count").toNumber();
        if (!group.isNull()) {
            const double groupStart = group.get("start").toNumber();
            start = std::max(start, groupStart);
            end = std::min(end, groupStart + group.get("count").toNumber());
        }
        start = std::max(0.0, start);
        end = std::min(end, count);

        if (end >= start) {
            PreparedDraw draw;
            draw.program = graphicsProgramFor(renderObject, drawObjectValue, renderer, scene, camera, lights,
                                              drawMaterial, clippingContext);
            const auto& program = draw.program->nodes;

            const auto update = [&](const JSValue& nodes, void (NodeFrame::*method)(JSValue)) {
                forEach(nodes, [&](const JSValue& node) {
                    frame.renderer = renderer;
                    frame.scene = scene;
                    frame.camera = camera;
                    frame.objectReference = drawObjectValue;
                    frame.material = drawMaterial;
                    frame.compute = nullptr;
                    if (method == &NodeFrame::updateNode && node.get("isArrayBufferNode").strictEquals(true) &&
                        node.get("name").strictEquals("cameraPositions")) {
                        // Building another program in this render allocates a fresh camera position array.
                        call(node, "update", {frame.object()});
                    } else {
                        (frame.*method)(node);
                    }
                });
            };
            update(program.updateBeforeNodes, &NodeFrame::updateBeforeNode);
            update(program.updateNodes, &NodeFrame::updateNode);

            for (const auto& binding : program.storageBindings)
                draw.storage.push_back({binding.group, binding.binding, binding.node.get("value")});
            for (const auto& attribute : program.attributes)
                draw.attributes.push_back({attribute.location, attribute.name, attribute.resolve(geometry)});
            const bool arrayCamera = camera.get("isArrayCamera").toBoolean();
            // Layered draws keep the uniforms recorded for each object until the layers are drawn.
            draw.initializeBindings = !views.layered && draw.program->bindings && !draw.program->bindings->initialized;
            if (!draw.initializeBindings) draw.readUniforms();
            draw.uniforms.reserve(program.uniformBindings.size());
            for (const auto& uniform : program.uniformBindings) {
                if (arrayCamera) {
                    for (const auto& field : uniform.fields) {
                        if (field.cameraIndex) draw.cameraIndexes.emplace_back(draw.uniforms.size(), field.offset);
                    }
                }
                draw.uniforms.push_back({uniform.group, uniform.binding, {}});
            }
            draw.textures.reserve(program.textureBindings.size() * 2);
            for (const auto& binding : program.textureBindings) {
                const auto texture = binding.node.get("value");
                draw.textures.push_back({binding.group, binding.imageBinding, texture, binding.mipLevel});
                if (binding.samplerBinding)
                    draw.textures.push_back({binding.group, *binding.samplerBinding, texture, 0, binding.comparisonSampler});
            }

            if (target.target.isObject() && target.mrt.isObject()) {
                forEach(target.target.get("textures"), [&](const JSValue& texture) {
                    const auto blendMode = call(target.mrt, "getBlendMode", {texture.get("name")});
                    if (blendMode.get("blending").strictEquals(MaterialBlending))
                        draw.attachmentBlendModes.emplace_back();
                    else
                        draw.attachmentBlendModes.push_back(blendMode);
                });
            }

            auto& command = draw.command;
            command.scissor = views.scissor;
            command.geometry = geometry;
            command.material = drawMaterial;
            if (views.layered) {
                // Submission happens after both sides have been recorded and the material has been restored.
                command.material = JSValue::object(drawMaterial);
                command.material.set("side", drawMaterial.get("side"));
            }
            command.start = static_cast<std::uint32_t>(byteIndex(start));
            command.count = static_cast<std::uint32_t>(byteIndex(end - start));
            command.frontFaceCW = call(drawObjectValue.get("matrixWorld"), "determinant").toNumber() < 0;
            const auto countDraw = [&] {
                call(renderer.get("info"), "update", {drawObjectValue, command.count, 1});
            };
            const auto submit = [&](std::uint32_t cameraIndex) {
                command.viewport = views.viewport;
                bindTarget(renderer, target);
                draw.submit(*backend, pass, renderer, cameraIndex);
                countDraw();
            };
            const auto cameras = arrayCamera ? camera.get("cameras") : JSValue{};
            if (views.layered) {
                auto& layers = views.layered->layers;
                auto& draws = views.layered->draws;
                const auto objectLayers = drawObjectValue.get("layers");
                if (cameras.length() != layers.size())
                    throw std::logic_error("Cannot change the number of array cameras while recording a layered render");
                bool visible = false;
                for (std::uint32_t i = 0; i < cameras.length(); ++i) {
                    if (!call(objectLayers, "test", {cameras.get(JSValue(i)).get("layers")}).toBoolean()) continue;
                    layers[i].push_back(draws.size());
                    visible = true;
                    countDraw();
                }
                if (visible) draws.push_back(std::move(draw));
            } else if (arrayCamera && cameras.length() > 0) {
                const auto layers = object.get("layers");
                for (std::uint32_t i = 0; i < cameras.length(); ++i) {
                    const auto subCamera = cameras.get(JSValue(i));
                    if (!call(layers, "test", {subCamera.get("layers")}).toBoolean()) continue;
                    const auto viewport = subCamera.get("viewport");
                    if (viewport.toBoolean()) {
                        const auto scale = [&](const char* component) {
                            return std::floor(viewport.get(component).toNumber() * views.pixelRatio);
                        };
                        views.viewport = VulkanNodeRender::Viewport{{scale("x"), scale("y"),
                            scale("width"), scale("height")}, views.minDepth, views.maxDepth};
                    }
                    submit(i);
                }
            } else {
                submit(0);
            }
            update(program.updateAfterNodes, &NodeFrame::updateAfterNode);
        }
#else
        (void)renderer;
        (void)scene;
        (void)camera;
        (void)object;
        (void)material;
        (void)group;
        (void)clippingContext;
        (void)lights;
        (void)target;
        (void)pass;
        (void)views;
        throw std::logic_error("TSL drawing requires the native Tint compiler");
#endif
    }

    void renderOutput(JSValue renderer, const JSValue& target) {
        const auto nodes = renderer.get("_nodes");
        const auto key = call(nodes, "getOutputCacheKey");
        auto quads = JSMap(renderer.get("_quadCache"));
        auto data = quads.get(target);
        if (data.isUndefined()) {
            auto material = nativeNodeMaterialConstructor().construct();
            auto quad = nativeQuadMeshConstructor().construct({material});
            quad.set("name", "Output Color Transform");
            material.set("name", "outputColorTransform");
            material.set("fragmentNode", call(nodes, "getOutputNode", {target.get("texture")}));
            data = JSValue::object();
            data.set("quad", quad);
            data.set("cacheKey", key);
            quads.set(target, data);
        } else if (!data.get("cacheKey").strictEquals(key)) {
            auto material = data.get("quad").get("material");
            material.set("fragmentNode", call(nodes, "getOutputNode", {target.get("texture")}));
            material.set("needsUpdate", true);
            data.set("cacheKey", key);
        }

        auto xr = renderer.get("xr");
        const auto previousClear = renderer.get("autoClear"), previousXR = xr.get("enabled");
        renderer.set("autoClear", false);
        xr.set("enabled", false);
        const auto quad = data.get("quad"), texture = target.get("texture");
        const auto face = renderer.get("_activeCubeFace");
        const bool array = texture.get("isArrayTexture").strictEquals(true) && texture.get("image").get("depth").toNumber() > 1;
        const auto restore = [&] {
            if (array) {
                call(nodes, "setOutputLayerIndex", {0});
                renderer.set("_activeCubeFace", face);
            }
            renderer.set("autoClear", previousClear);
            xr.set("enabled", previousXR);
        };
        try {
            if (array) {
                const auto layers = texture.get("image").get("depth").toNumber();
                for (unsigned layer = 0; layer < layers; ++layer) {
                    call(nodes, "setOutputLayerIndex", {layer});
                    renderer.set("_activeCubeFace", layer);
                    call(renderer, "_renderScene", {quad, quad.get("camera"), false});
                }
            } else {
                call(renderer, "_renderScene", {quad, quad.get("camera"), false});
            }
        } catch (...) {
            restore();
            throw;
        }
        restore();
    }

    JSValue render(JSValue renderer, const JSValue& scene, JSValue camera, bool useFrameBufferTarget = true) {
        if (renderer.get("_isDeviceLost").strictEquals(true)) return {};
        updateShadowMapType(renderer);
        if (!backend) throw std::logic_error("Renderer has no active backend");
        const auto buffer = useFrameBufferTarget ? call(renderer, "_getFrameBufferTarget") : JSValue(nullptr);
        const auto lighting = renderer.get("lighting");
        call(lighting, "beginRender", {scene});
        struct Restore {
            State& state;
            ActivePass* pass;
            JSValue renderId, renderer, material, camera, object, scene, compute;
            JSValue receiver, previousContext, previousRenderObjectFunction;
            JSValue lighting, renderScene;
            bool active = true;
            void finish() {
                if (!active) return;
                active = false;
                state.currentPass = pass;
                receiver.set("_currentRenderContext", previousContext);
                receiver.set("_currentRenderObjectFunction", previousRenderObjectFunction);
                state.frame.renderId = renderId;
                state.frame.renderer = renderer;
                state.frame.material = material;
                state.frame.camera = camera;
                state.frame.objectReference = object;
                state.frame.scene = scene;
                state.frame.compute = compute;
                struct RestoreDepth {
                    State& state;
                    JSValue receiver;
                    ~RestoreDepth() {
                        --state.renderDepth;
                        receiver.set("_callDepth", static_cast<double>(state.renderDepth) - 1);
                    }
                } depth{state, receiver};
                call(lighting, "finishRender", {renderScene});
            }
            ~Restore() { if (active) { try { finish(); } catch (...) {} } }
        } restore{*this, currentPass, frame.renderId, frame.renderer, frame.material, frame.camera, frame.objectReference,
                  frame.scene, frame.compute, renderer, renderer.get("_currentRenderContext"), renderer.get("_currentRenderObjectFunction"),
                  lighting, scene};
        const auto depth = renderDepth++;
        renderer.set("_callDepth", depth);
        const auto explicitTarget = renderer.get("_renderTarget");
        const auto outputTarget = explicitTarget.toBoolean() ? explicitTarget : renderer.get("_outputRenderTarget");
        const RenderTargetSelection target{buffer.isNull() ? outputTarget : buffer, call(renderer, "getMRT"),
            framebufferIndex(renderer.get("_activeCubeFace")), framebufferIndex(renderer.get("_activeMipmapLevel"))};
        const auto xr = renderer.get("xr");
        const bool useXRCamera = xr.isObject() && xr.get("isPresenting").strictEquals(true) &&
            renderer.get("isOutputTarget").toBoolean();
        struct TargetGuard {
            JSValue renderer, previous, face, mip;
            bool changed;
            ~TargetGuard() {
                if (!changed) return;
                renderer.set("_renderTarget", previous);
                renderer.set("_activeCubeFace", face);
                renderer.set("_activeMipmapLevel", mip);
            }
        } targetGuard{renderer, explicitTarget, renderer.get("_activeCubeFace"), renderer.get("_activeMipmapLevel"), !buffer.isNull()};
        if (!buffer.isNull()) call(renderer, "setRenderTarget", {buffer});
        if (target.target.isObject() && target.target.get("depthBuffer").strictEquals(true)) {
            auto data = getRenderTargetData(target.target);
            if (!data.get("depthInitialized").strictEquals(true)) {
                const auto autoClear = renderer.get("autoClear");
                if (autoClear.strictEquals(false) ||
                    (autoClear.strictEquals(true) && renderer.get("autoClearDepth").strictEquals(false)))
                    call(renderer, "clearDepth");
                data.set("depthInitialized", true);
            }
        }
        auto managedContext = call(renderer.get("_renderContexts"), "get", {target.target, target.mrt, depth});
        renderer.set("_currentRenderContext", managedContext);
        const auto customRender = renderer.get("_renderObjectFunction");
        renderer.set("_currentRenderObjectFunction", customRender.toBoolean() ? customRender : renderer.get("renderObject"));
        if (depth > nestedRenderLists.size()) nestedRenderLists.push_back(nativeRenderListsConstructor().construct());
        const auto lists = depth == 0 ? renderer.get("_renderLists") : nestedRenderLists[depth - 1];
        auto info = renderer.get("info");
        const auto stats = info.get("render");
        increment(info, "calls");
        increment(stats, "calls");
        increment(stats, "frameCalls");
        frame.renderId = info.get("calls");

        const auto timestamp = "r:" + stats.get("frameCalls").toString() + ":f" + info.get("frame").toString();
        const auto inspector = renderer.get("inspector");
        ViewState views;
        VulkanNodeRender::PassState pass;
        ActivePass context{target, views, pass};
        currentPass = &context;
        call(inspector, "beginRender", {timestamp, scene, camera, target.target});
        if (scene.get("matrixWorldAutoUpdate").strictEquals(true)) call(scene, "updateMatrixWorld");
        camera = call(renderer, "_updateCamera", {camera, useXRCamera});
        const bool arrayCamera = camera.get("isArrayCamera").toBoolean();
        if (arrayCamera && camera.get("isMultiViewCamera").strictEquals(true))
            throw std::logic_error("Vulkan ArrayCamera drawing does not yet support hardware multiview");
        if (arrayCamera && (!target.target.isObject() || target.target.get("isPostProcessingRenderTarget").strictEquals(true)))
            views.pixelRatio = call(renderer, "getPixelRatio").toNumber();
        if (fallbackScene.isUndefined()) fallbackScene = nativeSceneConstructor().construct();
        const auto sceneRef = scene.get("isScene").strictEquals(true) ? scene : fallbackScene;
        const auto canvas = renderer.get("_canvasTarget");
        updateContextRectangles(managedContext, canvas, target.target, target.mip);
        if (!managedContext.get("clippingContext").toBoolean())
            managedContext.set("clippingContext", nativeClippingContextConstructor().construct());
        call(managedContext.get("clippingContext"), "updateGlobal", {sceneRef, camera});
        call(sceneRef, "onBeforeRender", {renderer, scene, camera, target.target});
        const auto projection = nativeMatrix4Constructor().construct();
        call(projection, "multiplyMatrices", {camera.get("projectionMatrix"), camera.get("matrixWorldInverse")});
        const auto frustum = arrayCamera ? nativeFrustumArrayConstructor().construct() : nativeFrustumConstructor().construct();
        if (arrayCamera) call(frustum, "setFromArrayCamera", {camera});
        else call(frustum, "setFromProjectionMatrix", {projection, camera.get("coordinateSystem"), camera.get("reversedDepth")});
        call(lists, "update", {JSValue(frame.frameId)});
        const auto list = call(lists, "get", {scene, camera, renderer.get("lighting")});
        call(list, "begin");
        projectObject(renderer, scene, camera, list, frustum, projection, nativeVector4Constructor().construct(), 0,
                      managedContext.get("clippingContext"));
        call(list, "finish");
        if (renderer.get("sortObjects").strictEquals(true))
            call(list, "sort", {renderer.get("_opaqueSort"), renderer.get("_transparentSort")});

        const auto background = sceneRef.get("background");
        const bool backgroundColor = background.isObject() && background.get("isColor").strictEquals(true);
        managedContext.set("fullscreenPass", scene.get("isQuadMesh").strictEquals(true));
        bindTarget(renderer, target);
        updateContextAttachments(managedContext, renderer, target.target, target.mip);
        for (const auto* key : {"width", "height"})
            managedContext.set(key, mipDimension(managedContext.get(key), target.mip));
        managedContext.set("activeCubeFace", target.face);
        managedContext.set("activeMipmapLevel", target.mip);
        managedContext.set("occlusionQueryCount", list.get("occlusionQueryCount"));
        finishContextRectangles(managedContext, canvas);
        const auto vp = managedContext.get("viewportValue");
        views.minDepth = vp.get("minDepth").toNumber();
        views.maxDepth = vp.get("maxDepth").toNumber();
        const auto fullWidth = managedContext.get("width").toNumber();
        const auto fullHeight = managedContext.get("height").toNumber();
        if (managedContext.get("viewport").toBoolean()) {
            views.viewport = VulkanNodeRender::Viewport{
                {vp.get("x").toNumber(), vp.get("y").toNumber(), vp.get("width").toNumber(), vp.get("height").toNumber()},
                views.minDepth, views.maxDepth};
        } else {
            views.viewport = VulkanNodeRender::Viewport{{0, 0, fullWidth, fullHeight}};
        }
        const auto sc = managedContext.get("scissorValue");
        if (managedContext.get("scissor").toBoolean())
            views.scissor.set(sc.get("x").toNumber(), sc.get("y").toNumber(), sc.get("width").toNumber(), sc.get("height").toNumber());
        else
            views.scissor.set(0, 0, fullWidth, fullHeight);
        const bool autoClear = renderer.get("autoClear").strictEquals(true) || backgroundColor;
        auto clearColor = clearColorValue(renderer);
        if (backgroundColor) {
            clearColor = {background.get("r").toNumber(), background.get("g").toNumber(),
                          background.get("b").toNumber(), 1};
        }
        if (autoClear) {
            setContextColor(managedContext, clearColor);
            managedContext.set("depthClearValue", call(renderer, "getClearDepth"));
            managedContext.set("stencilClearValue", call(renderer, "getClearStencil"));
        } else {
            const auto color = managedContext.get("clearColorValue");
            clearColor = {color.get("r").toNumber(), color.get("g").toNumber(),
                          color.get("b").toNumber(), color.get("a").toNumber()};
        }
        managedContext.set("clearColor", autoClear && renderer.get("autoClearColor").strictEquals(true));
        managedContext.set("clearDepth", autoClear && renderer.get("autoClearDepth").strictEquals(true));
        managedContext.set("clearStencil", autoClear && renderer.get("autoClearStencil").strictEquals(true));
        managedContext.set("camera", camera);
        const auto external = externalColor(renderer, target.target);
        // The WebGPU output pass clears the external image before drawing the
        // fullscreen quad, even when the application has turned autoClear off.
        const bool clearColorBuffer = managedContext.get("clearColor").toBoolean() ||
            (managedContext.get("fullscreenPass").strictEquals(true) && external.isObject());
        const bool clearDepthBuffer = managedContext.get("clearDepth").toBoolean() &&
            (target.target.isObject() || renderer.get("depth").toBoolean());
        const bool clearStencilBuffer = managedContext.get("clearStencil").toBoolean() &&
            (target.target.isObject() || renderer.get("stencil").toBoolean());
        const auto clearDepth = managedContext.get("clearDepthValue").toNumber();
        const auto clearStencil = stencilClearValue(managedContext.get("clearStencilValue"));
        const auto runPass = [&](VulkanNodeRender::PassState& commands, const auto& draw, bool generateMipmaps = true) {
            try {
                VulkanNodeRender::begin(*backend, commands, clearColorBuffer, clearDepthBuffer, clearStencilBuffer,
                                        target.mrt, clearColor, clearDepth, clearStencil);
                draw();
                VulkanNodeRender::finish(*backend, target.target, commands, generateMipmaps);
            } catch (...) {
                VulkanNodeRender::cancel(*backend, commands);
                throw;
            }
        };
        const auto lights = list.get("lightsNode");
        const auto drawItems = [&](const JSValue& items, const JSValue& passId = nullptr) {
            forEach(items, [&](const JSValue& item) {
                call(renderer, "_currentRenderObjectFunction", {item.get("object"), sceneRef, camera,
                    item.get("geometry"), item.get("material"), item.get("group"), lights, item.get("clippingContext"), passId});
            });
        };
        const auto drawList = [&] {
            context.drawing = true;
            if (renderer.get("opaque").strictEquals(true)) drawItems(list.get("opaque"));
            if (renderer.get("transparent").strictEquals(true)) {
                const auto doublePass = list.get("transparentDoublePass");
                const auto setSide = [&](int side) {
                    forEach(doublePass, [&](const JSValue& item) { item.get("material").set("side", side); });
                };
                if (doublePass.length()) {
                    try {
                        setSide(BackSide);
                        drawItems(doublePass, "backSide");
                        setSide(FrontSide);
                        drawItems(list.get("transparent"));
                    } catch (...) {
                        setSide(DoubleSide);
                        throw;
                    }
                    setSide(DoubleSide);
                } else {
                    drawItems(list.get("transparent"));
                }
            }
            context.drawing = false;
        };
        const auto depthTexture = managedContext.get("depthTexture");
        if (arrayCamera && depthTexture.isObject() && depthTexture.get("isArrayTexture").strictEquals(true)) {
            const auto colorLayerCount = target.target.get("texture").get("image").get("depth").toNumber();
            const auto layerCount = camera.get("cameras").length();
            if (layerCount > colorLayerCount)
                throw std::invalid_argument("ArrayCamera has more views than the render target has layers");
            // Each upstream layer descriptor binds one color view from attachment zero.
            if (target.target.get("textures").length() != 1)
                throw std::invalid_argument("ArrayCamera layered rendering requires one color attachment");
            views.layered.emplace(layerCount);
            // The layered path records each object once, then runs one pass per view.
            auto& [layers, draws, copies] = *views.layered;
            const auto descriptors = external.isObject() ? external.get("xrViewDescriptors") : JSValue{};
            try {
                drawList();
                for (std::uint32_t layer = 0; layer < layerCount; ++layer) {
                    const RenderTargetSelection selection{target.target, target.mrt, layer, target.mip};
                    // Layered scene passes use the provider's view. A fullscreen
                    // output pass uses activeCubeFace instead (see renderOutput).
                    const auto view = descriptors.toBoolean() ? descriptors.get(JSValue(layer)) : JSValue{};
                    bindTarget(renderer, selection, false, view);
                    VulkanNodeRender::PassState layerPass;
                    runPass(layerPass, [&] {
                        auto next = layers[layer].begin();
                        const auto drawUpTo = [&](std::size_t drawCount) {
                            while (next != layers[layer].end() && *next < drawCount) {
                                auto& draw = draws[*next++];
                                draw.command.viewport = views.viewport;
                                draw.submit(*backend, layerPass, renderer, layer);
                            }
                        };
                        for (const auto& stage : copies) {
                            drawUpTo(stage.drawCount);
                            VulkanNodeRender::copyFramebufferToTexture(*backend, stage.copy, layer, target.mip == 0,
                                                                      &layerPass);
                        }
                        drawUpTo(draws.size());
                    }, layer + 1 == layerCount);
                }
            } catch (...) {
                try { bindTarget(renderer, target); } catch (...) {}
                throw;
            }
            bindTarget(renderer, target);
        } else {
            runPass(pass, [&] {
                drawList();
                bindTarget(renderer, target);
            });
        }
        restore.finish();
        if (!buffer.isNull()) {
            call(renderer, "setRenderTarget", {outputTarget, targetGuard.face, targetGuard.mip});
            targetGuard.changed = false;
            renderOutput(renderer, buffer);
        }
        call(sceneRef, "onAfterRender", {renderer, scene, camera, target.target});
        call(inspector, "finishRender", {timestamp});
        return managedContext;
    }

    JSValue programFor(const JSValue& node, const JSValue& renderer) {
        auto program = programs.get(node);
        if (!program.isUndefined()) {
            if (program.get("version").strictEquals(node.get("version"))) return program;
            program = buildRendererComputeProgram(node, renderer);
            program.set("version", node.get("version"));
            programs.set(node, program);
            return program;
        }
        // The listener is kept by the node. Capturing the map weakly avoids
        // retaining renderer state from a node which outlives the renderer.
        const auto map = std::make_shared<JSWeakValue>(programs.object());
        auto self = JSValue::object();
        const auto listener = JSValue::function(+[](const JSValue& node, const Args&, const Args& c) -> JSValue {
            node.get("removeEventListener").call(node, {"dispose", c[1].get("listener")});
            const auto map = std::static_pointer_cast<JSWeakValue>(c[0].hostPayload("Renderer.ComputePrograms"));
            if (const auto value = map->lock()) JSWeakMap(*value).remove(node);
            return {};
        }, {JSValue::hostObject(map, map.get(), "Renderer.ComputePrograms"), self});
        self.set("listener", listener);
        node.get("addEventListener").call(node, {"dispose", listener});
        try {
            if (const auto onInit = node.get("onInitFunction"); !onInit.isNull()) {
                auto event = JSValue::object();
                event.set("renderer", renderer);
                onInit.call(node, {event});
            }
            program = buildRendererComputeProgram(node, renderer);
            program.set("version", node.get("version"));
            programs.set(node, program);
            return program;
        } catch (...) {
            node.get("removeEventListener").call(node, {"dispose", listener});
            throw;
        }
    }

    void updateNodes(const JSValue& renderer, const JSValue& computeNode, const JSValue& list,
                     void (NodeFrame::*update)(JSValue)) {
        const auto count = list.get("length").toNumber();
        for (double i = 0; i < count; ++i) {
            setFrame(renderer, computeNode);
            (frame.*update)(list.get(JSValue(i)));
        }
    }

    JSValue compute(const JSValue& renderer, const JSValue& nodes, const JSValue& overrideSize) {
        if (renderer.get("_isDeviceLost").strictEquals(true)) return {};
        if (renderer.get("_initialized").strictEquals(false)) {
            ThreeUtils::warn({"Renderer: \".compute()\" called before the backend is initialized. Try using \".computeAsync()\" instead."});
            return renderer.get("computeAsync").call(renderer, {nodes, overrideSize});
        }

        const auto info = renderer.get("info");
        const auto computeInfo = info.get("compute");
        if (!backend) throw std::logic_error("Renderer has no active backend");
        increment(info, "calls");
        increment(computeInfo, "calls");
        increment(computeInfo, "frameCalls");
        struct RestoreRenderId {
            NodeFrame& frame;
            JSValue previous;
            ~RestoreRenderId() { frame.renderId = previous; }
        } restore{frame, JSValue(frame.renderId)};
        frame.renderId = info.get("calls");

        const bool array = nodes.type() == JSValue::Type::Array;
        const auto count = array ? nodes.get("length").toNumber() : 1;
        const auto getNode = [&](double i) { return array ? nodes.get(JSValue(i)) : nodes; };
        std::string ids;
        for (double i = 0; i < count; ++i) {
            if (i) ids += ',';
            const auto node = getNode(i);
            if (node.isObject()) ids += node.get("id").toString();
        }
        const auto timestamp = "c:" + computeInfo.get("frameCalls").toString() + ':' + ids + ":f" +
                               info.get("frame").toString();
        const auto inspector = renderer.get("inspector");
        inspector.get("beginCompute").call(inspector, {timestamp, nodes});
        if (count == 0 || !getNode(0).isObject() || !getNode(0).get("isComputeNode").strictEquals(true))
            throw std::invalid_argument("THREE.Renderer: .compute() expects a ComputeNode.");

        for (double i = 0; i < count; ++i) {
            const auto node = getNode(i);
            const auto program = programFor(node, renderer);
            updateNodes(renderer, node, program.get("updateBeforeNodes"), &NodeFrame::updateBeforeNode);
            setFrame(renderer);
            const auto updates = program.get("updateNodes");
            const auto updateCount = updates.get("length").toNumber();
            for (double j = 0; j < updateCount; ++j) frame.updateNode(updates.get(JSValue(j)));
            auto dispatchSize = overrideSize;
            if (dispatchSize.isNull()) {
                dispatchSize = node.get("dispatchSize");
                if (!dispatchSize.toBoolean()) dispatchSize = node.get("count");
            }
            dispatchRendererComputeProgram(*backend, program, dispatchSize);
            updateNodes(renderer, node, program.get("updateAfterNodes"), &NodeFrame::updateAfterNode);
        }
        frame.renderId = restore.previous;
        inspector.get("finishCompute").call(inspector, {timestamp});
        return {};
    }

    struct ReadbackOperation {
        Token state;
        std::optional<std::uint64_t> id;
    };
    static constexpr auto readbackType = "Renderer.Readback";

    JSValue prepareReadbackTarget(JSValue target, const JSValue& token) {
        if (target.get("_mapped").strictEquals(true))
            throw std::runtime_error("THREE.WebGPUAttributeUtils: ReadbackBuffer must be released before being used again.");

        target.set("_mapped", true);
        auto entry = readbackTargets.get(target);
        if (!entry.isUndefined()) return entry;

        entry = JSValue::object();
        for (const auto* event : {"release", "dispose"}) {
            const auto listener = JSValue::function(+[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
                auto target = receiver;
                auto entry = captures[0];
                const auto buffer = entry.get("buffer");
                const auto operation = entry.get("operation");
                entry.set("buffer", {});
                entry.set("operation", {});
                target.set("buffer", nullptr);
                target.set("_mapped", false);
                if (!buffer.isUndefined()) arrayBuffer(buffer).detach();

                const auto weak = std::static_pointer_cast<Token>(captures[1].hostPayload(tokenType));
                const auto state = weak->lock();
                if (captures[2].strictEquals("dispose")) {
                    call(target, "removeEventListener", {"release", entry.get("release")});
                    call(target, "removeEventListener", {"dispose", entry.get("dispose")});
                    if (state) {
                        state->readbackTargets.remove(target);
                        if (state->backend) VulkanCompute::disposeReadback(*state->backend, target);
                    }
                } else if (state && state->backend && !operation.isUndefined()) {
                    const auto read = std::static_pointer_cast<ReadbackOperation>(operation.hostPayload(readbackType));
                    if (read->id) VulkanCompute::cancelReadStorage(*state->backend, *read->id);
                }
                return {};
            }, {entry, token, event});
            entry.set(event, listener);
            call(target, "addEventListener", {event, listener});
        }
        readbackTargets.set(target, entry);
        return entry;
    }

    static JSValue finishReadback(const JSValue&, const Args&, const Args& captures) {
        const auto readback = std::static_pointer_cast<ReadbackOperation>(captures[0].hostPayload(readbackType));
        const auto state = readback->state.lock();
        auto target = captures[1];
        auto entry = captures[2];
        JSValue result;
        try {
            if (!entry.isUndefined() && !entry.get("operation").strictEquals(captures[0]))
                throw std::runtime_error("ReadbackBuffer was released or disposed before the readback completed.");
            if (!state || !state->backend) throw std::logic_error("Renderer has been destroyed");
            const auto bytes = VulkanCompute::pollReadStorage(*state->backend, *readback->id);
            if (!bytes) {
                queueHostTask(JSValue::function(finishReadback, captures), 1);
                return {};
            }
            auto buffer = target.isNull() || !entry.isUndefined() ? ArrayBuffer(bytes->size()) : arrayBuffer(target);
            if (buffer.isDetached()) throw JSTypeError("Readback target is detached");
            if (bytes->size() > std::size_t(buffer.byteLength)) throw JSRangeError("Readback target is too small");
            Uint8Array values(buffer, 0, double(bytes->size()));
            for (std::size_t i = 0; i < bytes->size(); ++i) values[i] = std::to_integer<std::uint8_t>((*bytes)[i]);
            if (target.isNull()) {
                result = nativeArrayBuffer(buffer);
            } else {
                if (!entry.isUndefined()) {
                    const auto mapped = nativeArrayBuffer(buffer);
                    entry.set("buffer", mapped);
                    entry.set("operation", {});
                    target.set("buffer", mapped);
                }
                result = target;
            }
        } catch (...) {
            const auto error = nativeExceptionValue(std::current_exception());
            if (state && state->backend) VulkanCompute::cancelReadStorage(*state->backend, *readback->id);
            captures[4].call({}, {error});
            return {};
        }
        captures[3].call({}, {result});
        return {};
    }

    JSValue readback(const JSValue& renderer, const JSValue& token, const Args& args) {
        const auto capability = createNativePromiseCapability();
        try {
            const auto attribute = argument(args, 0);
            const auto target = argument(args, 1, nullptr);
            const bool mapped = !target.isNull() && target.get("isReadbackBuffer").toBoolean();
            if (mapped) trackReadbackMemory(renderer.get("info"), target);
            const double offset = argument(args, 2, 0).toNumber();
            const double count = argument(args, 3, -1).toNumber();
            if (std::fmod(offset, 4) != 0 || (count > 0 && std::fmod(count, 4) != 0))
                throw std::invalid_argument("THREE.Renderer: \"getArrayBufferAsync()\" offset and count must be a multiple of 4.");
            if (!backend) throw std::logic_error("Renderer has not been initialized");
            const auto firstByte = byteIndex(offset);
            const auto byteCount = count == -1 ? std::dynamic_extent : byteIndex(count);
            if (mapped && !VulkanCompute::hasStorage(*backend, attribute))
                throw std::invalid_argument("Compute storage attribute has not been uploaded");
            auto entry = mapped ? prepareReadbackTarget(target, token) : JSValue{};
            auto read = std::make_shared<ReadbackOperation>();
            read->state = *std::static_pointer_cast<Token>(token.hostPayload(tokenType));
            const auto operation = JSValue::hostObject(read, read.get(), readbackType);
            std::size_t capacity = 0;
            if (mapped) {
                entry.set("operation", operation);
                auto length = entry.get("capacity");
                if (length.isUndefined()) {
                    length = std::trunc(target.get("maxByteLength").toNumber());
                    // Reading the property may run a getter that releases this mapping.
                    if (!entry.get("operation").strictEquals(operation))
                        throw std::runtime_error("ReadbackBuffer was released or disposed before the readback completed.");
                    capacity = byteIndex(length.toNumber());
                    entry.set("capacity", length);
                } else {
                    capacity = byteIndex(length.toNumber());
                }
            }
            read->id = VulkanCompute::beginReadStorage(*backend, attribute, firstByte, byteCount,
                                                       mapped ? target : JSValue{}, capacity);
            queueHostTask(JSValue::function(finishReadback, {operation, target, entry, capability.resolve, capability.reject}));
        } catch (...) {
            capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return capability.promise;
    }
};

Renderer::Renderer(const VulkanRendererParameters& parameters, bool webgpu)
    : Renderer(parameters, nullptr, webgpu) {}

Renderer::Renderer(VulkanRenderer& backend, bool webgpu) : Renderer({}, &backend, webgpu) {}

Renderer::Renderer(VulkanRendererParameters parameters, VulkanRenderer* backend, bool webgpu)
    : info(nativeInfoConstructor().construct()), state_(std::make_shared<State>(parameters, backend)), object_(JSValue::object()) {
    object_.set("info", info);
    object_.set("_initialized", false);
    object_.set("_isDeviceLost", false);
    object_.set("_initPromise", nullptr);
    for (const char* name : {"_animation", "_objects", "_geometries", "_attributes", "_pipelines",
                             "_nodes", "_bindings", "_renderLists", "_textures"})
        object_.set(name, nullptr);
    object_.set("_samples", 0);
    object_.set("_renderTarget", nullptr);
    object_.set("_outputRenderTarget", nullptr);
    object_.set("_outputBufferType", HalfFloatType);
    object_.set("_currentRenderContext", nullptr);
    object_.set("_currentSourceMaterial", nullptr);
    auto shadowConfig = JSValue::object();
    shadowConfig.set("enabled", false);
    shadowConfig.set("transmitted", false);
    shadowConfig.set("type", PCFShadowMap);
    object_.set("shadowMap", shadowConfig);
    object_.set("_renderContexts", nullptr);
    object_.set("_callDepth", -1);
    object_.set("_frameBufferTargets", createNativeMap());
    object_.set("_cacheShadowNodes", createNativeWeakMap());
    object_.set("_getShadowNodes", JSValue::function(getShadowNodes, {}, "_getShadowNodes", 1));
    object_.set("_quadCache", createNativeMap());
    object_.set("_getFrameBufferTarget", JSValue::function(frameBufferTarget, {}, "_getFrameBufferTarget", 0));
    object_.set("_setXRLayerSize", JSValue::function(setXRLayerSize, {}, "_setXRLayerSize", 2));
    object_.set("_resetXRState", JSValue::function(resetXRState, {}, "_resetXRState", 0));
    auto element = JSValue::object();
    element.set("width", backend ? backend->getWidth() : parameters.width);
    element.set("height", backend ? backend->getHeight() : parameters.height);
    element.set("style", JSValue::object());
    element.set("getContext", JSValue::function(getNativeCanvasContext, {}, "getContext", 1));
    auto canvas = nativeCanvasTargetConstructor().construct({element});
    canvas.set("isDefaultCanvasTarget", true);
    object_.set("_canvasTarget", canvas);
    object_.set("_mrt", nullptr);
    object_.set("_activeCubeFace", 0);
    object_.set("_activeMipmapLevel", 0);
    object_.set("alpha", parameters.alpha);
    object_.set("stencil", backend ? VulkanNodeRender::defaultStencil(*backend) : parameters.stencil);
    object_.set("reversedDepthBuffer", backend ? VulkanNodeRender::defaultReversedDepth(*backend) : parameters.reversedDepthBuffer);
    object_.set("_updateCamera", JSValue::function(updateCamera, {}, "_updateCamera", 2));
    object_.set("_opaqueSort", nullptr);
    object_.set("_transparentSort", nullptr);
    object_.set("_renderObjectFunction", nullptr);
    object_.set("_currentRenderObjectFunction", nullptr);
    for (const auto& [method, field] : {std::pair{"setOpaqueSort", "_opaqueSort"},
                                       std::pair{"setTransparentSort", "_transparentSort"},
                                       std::pair{"setRenderObjectFunction", "_renderObjectFunction"}}) {
        object_.set(method, JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            auto target = receiver;
            target.set(captures[0], argument(args, 0));
            return {};
        }, {field}, method, 1));
    }
    object_.set("_clearDepth", 1);
    object_.set("_clearStencil", 0);
    object_.set("coordinateSystem", WebGPUCoordinateSystem);
    for (const auto* name : {"depth", "autoClear", "autoClearColor", "autoClearDepth", "autoClearStencil",
                             "sortObjects", "opaque", "transparent"})
        object_.set(name, true);
    object_.set("outputColorSpace", SRGBColorSpace);
    object_.set("toneMapping", NoToneMapping);
    object_.set("toneMappingExposure", 1);
    xr = nativeXRManagerConstructor().construct({object_, parameters.multiview});
    object_.set("xr", xr);
    object_.set("library", nativeNodeLibraryConstructor().construct());
    object_.set("lighting", nativeLightingConstructor().construct());
    if (webgpu) object_.set("isWebGPURenderer", true);
    object_.set("contextNode", nativeContextNodeBinding("context").call());
    auto debug = JSValue::object();
    auto diagnostics = JSValue::object();
    diagnostics.set("keywords", false);
    debug.set("checkShaderErrors", true);
    debug.set("diagnostics", diagnostics);
    debug.set("onNodeBuilderCreated", nullptr);
    debug.set("onShaderError", nullptr);
    object_.set("debug", debug);
    const auto weak = std::make_shared<State::Token>(state_);
    const auto token = JSValue::hostObject(weak, weak.get(), State::tokenType);
    auto resize = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        const auto& renderer = captures[0];
        const auto state = State::lock(captures[1]);
        State::Operation scope(*state);
        const auto size = call(renderer, "getDrawingBufferSize", {nativeVector2Constructor().construct()});
        state->parameters.width = framebufferIndex(size.get("width"));
        state->parameters.height = framebufferIndex(size.get("height"));
        if (state->backend && renderer.get("_initialized").toBoolean()) {
            VulkanNodeRender::setRenderTarget(*state->backend, nullptr, 0, 0, renderer.get("reversedDepthBuffer").strictEquals(true));
            state->backend->setSize(state->parameters.width, state->parameters.height);
            if (renderer.get("backend").get("updateSize").isCallable())
                call(renderer.get("backend"), "updateSize");
        }
        return {};
    }, {object_, token}, "_onCanvasTargetResize", 0);
    object_.set("_onCanvasTargetResize", resize);
    call(canvas, "addEventListener", {"resize", resize});
    for (const auto& [name, arity] : {std::pair{"getPixelRatio", 0}, {"setPixelRatio", 0}, {"getDrawingBufferSize", 1},
        {"setDrawingBufferSize", 3}, {"getSize", 1}, {"setSize", 2}, {"getViewport", 1}, {"setViewport", 4},
        {"getScissor", 1}, {"setScissor", 4}, {"getScissorTest", 0}, {"setScissorTest", 1}}) {
        object_.set(name, JSValue::function(+[](const JSValue& renderer, const Args& args, const Args& captures) -> JSValue {
            const auto method = captures[0].toString();
            const auto xr = renderer.get("xr");
            if ((method == "setSize" || method == "setDrawingBufferSize") && xr.toBoolean() && xr.get("isPresenting").toBoolean())
                return {};
            return call(renderer.get("_canvasTarget"), method.c_str(), args);
        }, {name}, name, arity));
    }
    auto backendObject = JSValue::object();
    backendObject.set("data", createNativeWeakMap());
    backendObject.set("get", nativeDataMapConstructor().get("prototype").get("get"));
    backendObject.set("has", nativeDataMapConstructor().get("prototype").get("has"));
    for (const auto* method : {"set", "delete"}) {
        backendObject.set(method, JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
            const auto data = self.get("data");
            const auto key = argument(args, 0);
            if (c[0].strictEquals("set")) call(data, "set", {key, argument(args, 1)});
            else call(data, "delete", {key});
            return {};
        }, {method}, method, std::string_view(method) == "set" ? 2 : 1));
    }
    backendObject.set("isVulkanBackend", true);
    if (webgpu) attachWebGPUBackend(backendObject, parameters);
    // The common Backend hook is empty unless a host binds an external XR framebuffer.
    backendObject.set("setXRTarget", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        return {};
    }, {}, "setXRTarget", 0));
    backendObject.set("dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        const auto state = State::lock(c[0]);
        if (state->backend) {
            if (state->activeOperations != 0)
                throw std::logic_error("Cannot dispose the Vulkan backend during a renderer operation");
            state->backend->releaseRendererResources(state.get());
            state->backend = nullptr;
            state->cleanupBackend = {};
            state->backendLease.reset();
        }
        return {};
    }, {token}, "dispose", 0));
    // As in WebGPUBackend, allocating the textures is sufficient for initialization.
    backendObject.set("initRenderTarget", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        return {};
    }, {}, "initRenderTarget", 0));
    backendObject.setInternalSlot("VulkanBackend.textureSampleCount", JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            const auto state = State::lock(captures[0]);
            if (state->backend) {
                const auto samples = VulkanNodeRender::textureSampleCount(*state->backend, argument(args, 0));
                if (samples) return *samples;
            }
            return {};
        }, {token}));
    object_.set("backend", backendObject);
    const auto inspector = nativeInspectorBaseConstructor().construct();
    inspector.get("setRenderer").call(inspector, {object_});
    object_.set("_inspector", inspector);
    JSPropertyDescriptor inspectorProperty;
    inspectorProperty.configurable = true;
    inspectorProperty.getter = JSValue::function(+[](const JSValue& renderer, const Args&, const Args&) -> JSValue {
        return renderer.get("_inspector");
    });
    inspectorProperty.setter = JSValue::function(+[](const JSValue& renderer, const Args& args, const Args&) -> JSValue {
        auto receiver = renderer;
        const auto previous = receiver.get("_inspector");
        if (!previous.isNull()) call(previous, "setRenderer", {nullptr});
        auto inspector = argument(args, 0);
        receiver.set("_inspector", inspector);
        call(inspector, "setRenderer", {receiver});
        return {};
    });
    object_.defineProperty("inspector", inspectorProperty);
    for (const auto* name : {"getClearColor", "getClearAlpha", "getClearDepth", "getClearStencil",
                             "setClearColor", "setClearAlpha", "setClearDepth", "setClearStencil",
                             "clear", "clearColor", "clearDepth", "clearStencil",
                             "clearAsync", "clearColorAsync", "clearDepthAsync", "clearStencilAsync"}) {
        const std::string_view methodName(name);
        const auto arity = methodName == "getClearColor" || methodName.starts_with("set") ? 1u : 0u;
        object_.set(name, JSValue::function(+[](const JSValue& renderer, const Args& args, const Args& c) -> JSValue {
            const auto method = c[1].toString();
            if (method == "getClearDepth") {
                const auto depth = renderer.get("_clearDepth");
                return renderer.get("reversedDepthBuffer").strictEquals(true) ? JSValue(1 - depth.toNumber()) : depth;
            }
            if (method == "getClearStencil") return renderer.get("_clearStencil");
            if (method == "setClearDepth" || method == "setClearStencil") {
                auto receiver = renderer;
                receiver.set(method == "setClearDepth" ? "_clearDepth" : "_clearStencil", argument(args, 0));
                return {};
            }
            if (method.ends_with("Async")) {
                const auto sync = method.substr(0, method.size() - 5);
                ThreeUtils::warnOnce({"Renderer: \"" + method + "()\" has been deprecated. Use \"" + sync +
                    "()\" and \"await renderer.init();\" when creating the renderer."});
                if (method == "clearAsync") return State::clearAsync(renderer, args);
                return asyncResult([&] {
                    call(renderer, "clear", {sync == "clearColor", sync == "clearDepth", sync == "clearStencil"});
                    return JSValue{};
                });
            }
            if (method == "clearColor" || method == "clearDepth" || method == "clearStencil") {
                call(renderer, "clear", {method == "clearColor", method == "clearDepth", method == "clearStencil"});
                return {};
            }
            const auto state = State::lock(c[0]);
            if (method == "clear") {
                state->clear(renderer, args);
                return {};
            }
            if (method == "getClearAlpha") return state->getClearAlpha();
            if (method == "setClearAlpha") {
                state->setClearColor(state->getClearColor(), argument(args, 0).toNumber());
                return {};
            }
            const auto& color = state->getClearColor();
            if (method == "getClearColor") {
                auto source = JSValue::object();
                source.set("r", color.r);
                source.set("g", color.g);
                source.set("b", color.b);
                source.set("a", state->getClearAlpha());
                return call(argument(args, 0), "copy", {source});
            }
            const auto value = nativeColorConstructor().construct({color.r, color.g, color.b});
            call(value, "set", {argument(args, 0)});
            state->setClearColor(Color(value.get("r").toNumber(), value.get("g").toNumber(), value.get("b").toNumber()),
                argument(args, 1, 1).toNumber());
            return {};
        }, {token, name}, name, arity));
    }
    for (const auto* name : {"init", "dispose", "setAnimationLoop", "getAnimationLoop", "render", "_renderScene", "renderObject", "getRenderObjectFunction", "compute", "computeAsync", "getArrayBufferAsync",
                             "setRenderTarget", "getRenderTarget", "getActiveCubeFace", "getActiveMipmapLevel", "hasCompatibility",
                             "setMRT", "getMRT", "getContext", "getCanvasTarget", "setCanvasTarget",
                             "setOutputRenderTarget", "getOutputRenderTarget", "getOutputBufferType",
                             "initRenderTarget", "copyFramebufferToTexture", "readRenderTargetPixelsAsync"}) {
        object_.set(name, JSValue::function(+[](const JSValue& renderer, const Args& args, const Args& c) -> JSValue {
            const auto method = c[1];
            if (method.strictEquals("init")) return State::init(renderer, c[0]);
            if (method.strictEquals("dispose")) return State::dispose(renderer);
            if (method.strictEquals("setAnimationLoop")) return State::setAnimationLoop(renderer, argument(args, 0));
            if (method.strictEquals("getAnimationLoop")) return call(renderer.get("_animation"), "getAnimationLoop");
            if (method.strictEquals("getRenderObjectFunction")) return renderer.get("_renderObjectFunction");
            if (method.strictEquals("getContext")) return call(renderer.get("backend"), "getContext");
            if (method.strictEquals("computeAsync"))
                return State::computeAsync(renderer, argument(args, 0), argument(args, 1, nullptr));
            const auto state = State::lock(c[0]);
            if (method.strictEquals("renderObject")) {
                state->renderObject(renderer, args);
                return {};
            }
            State::Operation scope(*state);
            if (method.strictEquals("compute"))
                return state->compute(renderer, argument(args, 0), argument(args, 1, nullptr));
            if (method.strictEquals("render")) {
                if (renderer.get("_initialized").strictEquals(false))
                    throw std::logic_error("THREE.Renderer: .render() called before the backend is initialized. Use \"await renderer.init();\" before rendering.");
                call(renderer, "_renderScene", {argument(args, 0), argument(args, 1)});
                return {};
            }
            if (method.strictEquals("_renderScene"))
                return state->render(renderer, argument(args, 0), argument(args, 1), argument(args, 2, true).toBoolean());
            if (method.strictEquals("getRenderTarget")) return renderer.get("_renderTarget");
            if (method.strictEquals("initRenderTarget")) {
                state->initRenderTarget(renderer, argument(args, 0));
                return {};
            }
            if (method.strictEquals("getCanvasTarget")) return renderer.get("_canvasTarget");
            if (method.strictEquals("setCanvasTarget")) {
                const auto listener = renderer.get("_onCanvasTargetResize");
                call(renderer.get("_canvasTarget"), "removeEventListener", {"resize", listener});
                auto receiver = renderer;
                const auto canvas = argument(args, 0);
                receiver.set("_canvasTarget", canvas);
                call(canvas, "addEventListener", {"resize", listener});
                return {};
            }
            if (method.strictEquals("getOutputBufferType")) return renderer.get("_outputBufferType");
            if (method.strictEquals("getOutputRenderTarget")) return renderer.get("_outputRenderTarget");
            if (method.strictEquals("setOutputRenderTarget")) {
                auto receiver = renderer;
                receiver.set("_outputRenderTarget", argument(args, 0));
                return {};
            }
            if (method.strictEquals("getActiveCubeFace")) return renderer.get("_activeCubeFace");
            if (method.strictEquals("getActiveMipmapLevel")) return renderer.get("_activeMipmapLevel");
            if (method.strictEquals("hasCompatibility")) {
                if (!renderer.get("_initialized").strictEquals(true))
                    throw JSTypeError("Call await renderer.init() before hasCompatibility()");
                return argument(args, 0).strictEquals(Compatibility::TEXTURE_COMPARE);
            }
            if (method.strictEquals("setRenderTarget")) {
                auto receiver = renderer;
                receiver.set("_renderTarget", argument(args, 0));
                receiver.set("_activeCubeFace", argument(args, 1, JSValue(0)));
                receiver.set("_activeMipmapLevel", argument(args, 2, JSValue(0)));
                return {};
            }
            if (method.strictEquals("getMRT")) return renderer.get("_mrt");
            if (method.strictEquals("setMRT")) {
                auto receiver = renderer;
                receiver.set("_mrt", argument(args, 0));
                return renderer;
            }
            if (method.strictEquals("copyFramebufferToTexture")) {
                state->copyFramebufferToTexture(renderer, argument(args, 0), argument(args, 1, nullptr));
                return {};
            }
            if (method.strictEquals("readRenderTargetPixelsAsync")) {
                try {
                    if (!state->backend || !renderer.get("_initialized").strictEquals(true))
                        throw std::logic_error("Renderer has not been initialized");
                    return VulkanNodeRender::readRenderTargetPixelsAsync(*state->backend, argument(args, 0),
                        framebufferIndex(argument(args, 1)), framebufferIndex(argument(args, 2)),
                        framebufferIndex(argument(args, 3)), framebufferIndex(argument(args, 4)),
                        framebufferIndex(argument(args, 5, JSValue(0))), framebufferIndex(argument(args, 6, JSValue(0))));
                } catch (...) {
                    return rejectNativePromise(nativeExceptionValue(std::current_exception()));
                }
            }
            return state->readback(renderer, c[0], args);
        }, {token, name}, name, std::string_view(name) == "renderObject" ? 7 : std::string_view(name) == "readRenderTargetPixelsAsync" ? 5 :
            std::string_view(name) == "render" || std::string_view(name) == "_renderScene" ? 2 : name[0] == 'c' ||
            std::string_view(name) == "initRenderTarget" || std::string_view(name) == "getArrayBufferAsync" ||
            std::string_view(name) == "getDrawingBufferSize" ||
            std::string_view(name).starts_with("set") ? 1 : 0));
    }
    for (const auto* name : {"currentColorSpace", "currentToneMapping", "currentSamples", "samples", "isOutputTarget",
                             "needsFrameBufferTarget", "domElement"}) {
        JSPropertyDescriptor descriptor;
        descriptor.getter = JSValue::function(+[](const JSValue& renderer, const Args&, const Args& c) -> JSValue {
            const auto target = renderer.get("_renderTarget");
            if (c[0].strictEquals("domElement")) return renderer.get("_canvasTarget").get("domElement");
            if (c[0].strictEquals("samples")) return renderer.get("_samples");
            if (c[0].strictEquals("isOutputTarget")) return target.strictEquals(renderer.get("_outputRenderTarget")) || target.isNull();
            if (c[0].strictEquals("needsFrameBufferTarget")) {
                const bool toneMapping = !renderer.get("currentToneMapping").strictEquals(NoToneMapping);
                const bool colorSpace = !renderer.get("currentColorSpace").strictEquals(nativeColorManagement().get("workingColorSpace"));
                return toneMapping || colorSpace;
            }
            if (c[0].strictEquals("currentSamples")) {
                if (!target.isNull()) return target.get("samples");
                const auto context = renderer.get("_currentRenderContext");
                if (renderer.get("needsFrameBufferTarget").toBoolean() ||
                    (context.isObject() && context.get("fullscreenPass").strictEquals(true))) return 0;
                return renderer.get("_samples");
            }
            const bool output = renderer.get("isOutputTarget").toBoolean();
            if (c[0].strictEquals("currentToneMapping"))
                return output ? renderer.get("toneMapping") : JSValue(NoToneMapping);
            return output ? renderer.get("outputColorSpace") : nativeColorManagement().get("workingColorSpace");
        }, {name});
        descriptor.configurable = true;
        object_.defineProperty(name, descriptor);
    }
}

Renderer::~Renderer() = default;

JSValue Renderer::init() { return object_.get("init").call(object_); }
JSValue Renderer::dispose() { return call(object_, "dispose"); }
JSValue Renderer::setAnimationLoop(JSValue callback) { return call(object_, "setAnimationLoop", {callback}); }
JSValue Renderer::getAnimationLoop() const { return call(object_, "getAnimationLoop"); }

void Renderer::setOpaqueSort(JSValue method) { call(object_, "setOpaqueSort", {method}); }
void Renderer::setTransparentSort(JSValue method) { call(object_, "setTransparentSort", {method}); }
void Renderer::setRenderObjectFunction(JSValue method) { call(object_, "setRenderObjectFunction", {method}); }
JSValue Renderer::getRenderObjectFunction() const { return call(object_, "getRenderObjectFunction"); }
void Renderer::renderObject(JSValue object, JSValue scene, JSValue camera, JSValue geometry, JSValue material,
                            JSValue group, JSValue lights, JSValue clippingContext, JSValue passId) {
    call(object_, "renderObject", {object, scene, camera, geometry, material, group, lights, clippingContext, passId});
}

JSValue Renderer::render(JSValue scene, JSValue camera) { return call(object_, "render", {scene, camera}); }

JSValue Renderer::compute(JSValue nodes, JSValue size) {
    return object_.get("compute").call(object_, {nodes, size});
}

JSValue Renderer::computeAsync(JSValue nodes, JSValue size) {
    return object_.get("computeAsync").call(object_, {nodes, size});
}

JSValue Renderer::getArrayBufferAsync(JSValue attribute, JSValue target, JSValue offset, JSValue count) {
    return object_.get("getArrayBufferAsync").call(object_, {attribute, target, offset, count});
}

Color& Renderer::getClearColor(Color& target) const { return target.copy(state_->getClearColor()); }

void Renderer::setClearColor(JSValue color, double alpha) { call(object_, "setClearColor", {color, alpha}); }
void Renderer::setClearColor(const Color& color, double alpha) { state_->setClearColor(color, alpha); }
double Renderer::getClearAlpha() const { return call(object_, "getClearAlpha").toNumber(); }
void Renderer::setClearAlpha(double alpha) { call(object_, "setClearAlpha", {alpha}); }
double Renderer::getClearDepth() const { return call(object_, "getClearDepth").toNumber(); }
void Renderer::setClearDepth(double depth) { call(object_, "setClearDepth", {depth}); }
std::uint32_t Renderer::getClearStencil() const { return stencilClearValue(call(object_, "getClearStencil")); }
void Renderer::setClearStencil(std::uint32_t stencil) { call(object_, "setClearStencil", {stencil}); }
void Renderer::clear(bool color, bool depth, bool stencil) { call(object_, "clear", {color, depth, stencil}); }
void Renderer::clearColor() { call(object_, "clearColor"); }
void Renderer::clearDepth() { call(object_, "clearDepth"); }
void Renderer::clearStencil() { call(object_, "clearStencil"); }
JSValue Renderer::clearAsync(bool color, bool depth, bool stencil) {
    return call(object_, "clearAsync", {color, depth, stencil});
}
JSValue Renderer::clearColorAsync() { return call(object_, "clearColorAsync"); }
JSValue Renderer::clearDepthAsync() { return call(object_, "clearDepthAsync"); }
JSValue Renderer::clearStencilAsync() { return call(object_, "clearStencilAsync"); }

void Renderer::setRenderTarget(JSValue target, std::uint32_t activeCubeFace, std::uint32_t activeMipmapLevel) {
    call(object_, "setRenderTarget", {target, double(activeCubeFace), double(activeMipmapLevel)});
}

JSValue Renderer::getRenderTarget() const { return call(object_, "getRenderTarget"); }
void Renderer::setOutputRenderTarget(JSValue target) { call(object_, "setOutputRenderTarget", {target}); }
JSValue Renderer::getOutputRenderTarget() const { return call(object_, "getOutputRenderTarget"); }
bool Renderer::isOutputTarget() const { return object_.get("isOutputTarget").toBoolean(); }
bool Renderer::needsFrameBufferTarget() const { return object_.get("needsFrameBufferTarget").toBoolean(); }
JSValue Renderer::getCanvasTarget() const { return call(object_, "getCanvasTarget"); }
JSValue Renderer::getContext() const { return call(object_, "getContext"); }
void Renderer::setCanvasTarget(JSValue target) { call(object_, "setCanvasTarget", {target}); }
void Renderer::setSize(double width, double height, bool updateStyle) { call(object_, "setSize", {width, height, updateStyle}); }
void Renderer::setPixelRatio(double value) { call(object_, "setPixelRatio", {value}); }
double Renderer::getPixelRatio() const { return call(object_, "getPixelRatio").toNumber(); }

std::uint32_t Renderer::getActiveCubeFace() const { return framebufferIndex(call(object_, "getActiveCubeFace")); }
std::uint32_t Renderer::getActiveMipmapLevel() const { return framebufferIndex(call(object_, "getActiveMipmapLevel")); }

Renderer& Renderer::setMRT(JSValue mrt) {
    call(object_, "setMRT", {mrt});
    return *this;
}

JSValue Renderer::getMRT() const { return call(object_, "getMRT"); }

void Renderer::initRenderTarget(JSValue target) { call(object_, "initRenderTarget", {target}); }

void Renderer::copyFramebufferToTexture(JSValue texture, JSValue rectangle) {
    call(object_, "copyFramebufferToTexture", {texture, rectangle});
}

JSValue Renderer::readRenderTargetPixelsAsync(JSValue target, std::uint32_t x, std::uint32_t y,
                                              std::uint32_t width, std::uint32_t height,
                                              std::uint32_t textureIndex, std::uint32_t faceIndex) {
    return call(object_, "readRenderTargetPixelsAsync", {target, double(x), double(y), double(width), double(height),
                double(textureIndex), double(faceIndex)});
}

VulkanRenderer& Renderer::vulkanBackend() {
    if (!state_->backend) throw std::logic_error("Renderer has not been initialized");
    return *state_->backend;
}
