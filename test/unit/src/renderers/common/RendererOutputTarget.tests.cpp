#include <constants.h>
#include "cameras/ArrayCamera.h"
#include "cameras/OrthographicCamera.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "core/RenderTarget.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "math/Color.h"
#include "math/ColorManagement.h"
#include "math/Plane.h"
#include "math/Vector3.h"
#include "nodes/accessors/StorageBufferNode.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/ClippingGroup.h"
#include "objects/Mesh.h"
#include "renderers/common/StorageBufferAttribute.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"
#include "textures/DepthTexture.h"
#include "textures/FramebufferTexture.h"

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

void expect(const JSValue& actual, const JSValue& expected, const char* message) {
    if (!actual.strictEquals(expected)) throw std::runtime_error(std::string(message) +
        ": expected " + expected.toString() + ", got " + actual.toString());
}

void expectViewport(const JSValue& vector, std::array<int, 4> components, const char* message) {
    const std::array keys{"x", "y", "z", "w"};
    for (std::size_t i = 0; i < keys.size(); ++i) expect(vector.get(keys[i]), components[i], message);
}

void run() {
    const auto groupClass = nativeGroupConstructor();
    const auto clipClass = nativeClippingGroupConstructor();
    expect(groupClass.getPrototype(), nativeObject3DConstructor(), "Group extends Object3D");
    expect(clipClass.getPrototype(), groupClass, "ClippingGroup extends Group");
    auto group = clipClass.construct();
    expect(group.getPrototype().getPrototype(), groupClass.get("prototype"), "ClippingGroup inherits the Group prototype");
    expect(group.get("type"), "Group", "ClippingGroup inherits the Group type");
    expect(group.get("clipShadows"), false, "Shadow clipping defaults off");
    group.set("enabled", false);
    call(group.get("clippingPlanes"), "push", {nativePlaneConstructor().construct()});
    const auto clone = call(group, "clone");
    expect(clone.getPrototype(), clipClass.get("prototype"), "Cloning preserves the derived constructor");
    expect(clone.get("enabled"), true, "Inherited clone keeps the constructor clipping defaults");
    expect(clone.get("clippingPlanes").get("length"), 0, "Clones start with a fresh plane array");

    WebGPURenderer renderer(VulkanRendererParameters{32, 20});
    auto runtime = renderer.object();
    expect(runtime.get("initRenderTarget").get("length"), 1, "initRenderTarget arity");
    std::string initError;
    try { renderer.initRenderTarget(nativeRenderTargetConstructor().construct()); }
    catch (const std::exception& error) { initError = error.what(); }
    expect(initError, "THREE.Renderer: .initRenderTarget() called before the backend is initialized. Use \"await renderer.init();\" before using this method.",
           "Initializing a render target before the renderer throws the upstream error");
    runtime.set("_samples", 4);
    const auto frameBuffer = [&] { return call(runtime, "_getFrameBufferTarget"); };
    expect(renderer.getOutputRenderTarget(), nullptr, "Initial output target");
    expect(runtime.get("isOutputTarget"), true, "Canvas is an output target");
    expect(runtime.get("needsFrameBufferTarget"), true, "Default sRGB output needs conversion");
    expect(runtime.get("currentSamples"), 0, "Output pass to canvas is single sampled");

    const auto canvasBuffer = frameBuffer();
    expect(canvasBuffer.get("width"), 32, "Canvas intermediate width");
    expect(canvasBuffer.get("height"), 20, "Canvas intermediate height");
    expect(canvasBuffer.get("depth"), 1, "Canvas intermediate layers");
    expect(canvasBuffer.get("samples"), 4, "Scene renders to multisampled intermediate");
    expect(canvasBuffer.get("isPostProcessingRenderTarget"), true, "Postprocessing target marker");
    const auto color = canvasBuffer.get("texture");
    expect(color.get("type"), HalfFloatType, "Default intermediate precision");
    expect(color.get("format"), RGBAFormat, "Intermediate format");
    expect(color.get("colorSpace"), LinearSRGBColorSpace, "Intermediate color space");
    expect(color.get("generateMipmaps"), false, "Intermediate mipmaps");
    expect(color.get("minFilter"), LinearFilter, "Intermediate minification");
    expect(color.get("magFilter"), LinearFilter, "Intermediate magnification");
    expect(frameBuffer(), canvasBuffer, "Consecutive canvas renders reuse intermediate");

    renderer.setPixelRatio(2);
    call(runtime, "setViewport", {2, 1, 7, 6});
    call(runtime, "setScissor", {1, 3, 8, 4});
    call(runtime, "setScissorTest", {true});
    expect(frameBuffer(), canvasBuffer, "Canvas pixel ratio changes reuse the intermediate");
    expect(canvasBuffer.get("width"), 64, "Canvas intermediate width in physical pixels");
    expect(canvasBuffer.get("height"), 40, "Canvas intermediate height in physical pixels");
    expectViewport(canvasBuffer.get("viewport"), {4, 2, 14, 12}, "Canvas viewport in physical pixels");
    expectViewport(canvasBuffer.get("scissor"), {2, 6, 16, 8}, "Canvas scissor in physical pixels");
    expect(canvasBuffer.get("scissorTest"), true, "Canvas scissor enable propagation");
    const auto canvas = runtime.get("_canvasTarget");
    expectViewport(canvas.get("_viewport"), {2, 1, 7, 6}, "Canvas retains its logical viewport");
    expectViewport(canvas.get("_scissor"), {1, 3, 8, 4}, "Canvas retains its logical scissor");

    runtime.set("outputColorSpace", LinearSRGBColorSpace);
    expect(runtime.get("needsFrameBufferTarget"), false, "Direct linear canvas output");
    expect(frameBuffer(), nullptr, "Linear canvas without tone mapping bypasses intermediate");
    expect(runtime.get("currentSamples"), 4, "Direct canvas uses configured samples");
    auto context = JSValue::object();
    context.set("fullscreenPass", true);
    runtime.set("_currentRenderContext", context);
    expect(runtime.get("currentSamples"), 0, "Fullscreen canvas pass overrides configured samples");
    runtime.set("_currentRenderContext", nullptr);
    runtime.set("toneMapping", LinearToneMapping);
    expect(runtime.get("needsFrameBufferTarget"), true, "Tone mapping alone requires an intermediate");
    expect(frameBuffer(), canvasBuffer, "Reenabling conversion reuses the canvas intermediate");

    auto destination = nativeRenderTargetConstructor().construct({13, 9});
    destination.set("samples", 2);
    call(destination, "setSize", {13, 9, 3});
    call(destination.get("viewport"), "set", {2, 1, 7, 6});
    call(destination.get("scissor"), "set", {1, 3, 8, 4});
    destination.set("scissorTest", true);
    destination.set("useArrayDepthTexture", true);
    destination.set("resolveDepthBuffer", false);
    destination.set("storeMultisampledStencilBuffer", false);
    renderer.setOutputRenderTarget(destination);
    expect(call(runtime, "getOutputRenderTarget"), destination, "Typed and runtime output targets agree");
    expect(renderer.getRenderTarget(), nullptr, "Setting the destination preserves explicit target selection");
    auto offscreenBuffer = frameBuffer();
    expect(offscreenBuffer.strictEquals(canvasBuffer), false, "Different destinations have different intermediates");
    expect(offscreenBuffer.get("width"), 13, "Custom destination width");
    expect(offscreenBuffer.get("height"), 9, "Custom destination height");
    expect(offscreenBuffer.get("depth"), 3, "Custom destination layer count");
    expect(offscreenBuffer.get("samples"), 4, "Intermediate uses renderer samples");
    expect(offscreenBuffer.get("useArrayDepthTexture"), true, "Layered depth propagation");
    expect(offscreenBuffer.get("resolveDepthBuffer"), false, "Depth resolve propagation");
    expect(offscreenBuffer.get("storeMultisampledStencilBuffer"), false, "Stencil store propagation");
    expect(offscreenBuffer.get("scissorTest"), true, "Scissor enable propagation");
    expectViewport(offscreenBuffer.get("viewport"), {2, 1, 7, 6}, "Destination viewport");
    expectViewport(offscreenBuffer.get("scissor"), {1, 3, 8, 4}, "Destination scissor");
    call(destination.get("viewport"), "set", {1, 2, 5, 3});
    expectViewport(offscreenBuffer.get("viewport"), {2, 1, 7, 6}, "Intermediate owns its viewport");
    expect(frameBuffer(), offscreenBuffer, "Viewport update preserves intermediate identity");
    expectViewport(offscreenBuffer.get("viewport"), {1, 2, 5, 3}, "Viewport refresh on reuse");

    runtime.set("outputColorSpace", SRGBColorSpace);
    renderer.setRenderTarget(destination);
    runtime.set("_currentRenderContext", context);
    expect(runtime.get("isOutputTarget"), true, "Explicit target equals configured destination");
    expect(runtime.get("currentSamples"), 2, "Explicit target sample count takes precedence over fullscreen pass");
    expect(runtime.get("currentColorSpace"), SRGBColorSpace, "Output color space on explicit destination");
    expect(runtime.get("currentToneMapping"), LinearToneMapping, "Output tone mapping on explicit destination");
    runtime.set("_currentRenderContext", nullptr);
    const auto other = nativeRenderTargetConstructor().construct({13, 9});
    renderer.setRenderTarget(other);
    expect(runtime.get("isOutputTarget"), false, "Independent target with the same dimensions");
    expect(runtime.get("currentToneMapping"), NoToneMapping, "Independent target tone mapping");
    auto management = nativeColorManagement();
    const auto previousSpace = management.get("workingColorSpace");
    management.set("workingColorSpace", SRGBColorSpace);
    const auto independentSpace = runtime.get("currentColorSpace");
    const auto independentIntermediate = frameBuffer();
    management.set("workingColorSpace", previousSpace);
    expect(independentSpace, SRGBColorSpace, "Independent target follows the current working color space");
    expect(independentIntermediate, nullptr, "Independent target bypasses conversion");
    renderer.setRenderTarget(nullptr);

    auto events = JSValue::object();
    events.set("count", 0);
    auto listener = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures.at(0);
        state.set("count", state.get("count").toNumber() + 1);
        return {};
    }, {events});
    call(offscreenBuffer, "addEventListener", {"dispose", listener});
    call(destination, "setSize", {17, 11, 2});
    expect(events.get("count"), 1, "Resizing the destination disposes its intermediate");
    const auto replacement = frameBuffer();
    expect(replacement.strictEquals(offscreenBuffer), false, "Resize replaces the cached intermediate");
    expect(replacement.get("width"), 17, "Resized intermediate width");
    expect(replacement.get("depth"), 2, "Resized intermediate layers");
    call(destination, "dispose");
    expect(events.get("count"), 1, "The disposed intermediate is no longer subscribed");
    expect(frameBuffer().strictEquals(replacement), false, "Explicit disposal evicts the replacement");
    call(runtime, "setOutputRenderTarget", {nullptr});
    expect(renderer.getOutputRenderTarget(), nullptr, "Runtime setter resets the typed destination");
    expect(frameBuffer(), canvasBuffer, "Returning to the canvas keeps its original cache entry");
}

JSValue observeSettlement(const JSValue& promise) {
    auto result = JSValue::object();
    const auto record = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set(captures[1], args.at(0));
            return {};
        }, {result, key});
    };
    awaitNativePromise(promise, record("value"), record("reason"));
    return result;
}

void waitForSettlement(const JSValue& result) {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!result.has("value") && !result.has("reason")) {
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Renderer promise timed out");
        if (drainMicrotasks() || drainHostTasks()) continue;
        std::this_thread::sleep_for(1ms);
    }
}

JSValue awaitResult(const JSValue& promise) {
    const auto result = observeSettlement(promise);
    waitForSettlement(result);
    if (result.has("reason")) throw std::runtime_error(result.get("reason").toString());
    return result.get("value");
}

void runDisposeOrder() {
    WebGPURenderer renderer(VulkanRendererParameters{8, 8});
    auto runtime = renderer.object();
    const auto a = nativeRenderTargetConstructor().construct({8, 8});
    const auto b = nativeRenderTargetConstructor().construct({8, 8});
    renderer.setRenderTarget(a, 3, 2);
    const auto cold = renderer.dispose();
    expect(isNativePromise(cold), true, "dispose returns a Promise before initialization");
    expect(renderer.getRenderTarget(), nullptr, "A never-initialized renderer resets its target synchronously");
    expect(renderer.getActiveCubeFace(), 0, "Cold disposal resets the face");
    expect(renderer.getActiveMipmapLevel(), 0, "Cold disposal resets the mip");
    expect(awaitResult(cold).isUndefined(), true, "Cold disposal fulfills with undefined");

    auto events = JSValue::array();
    const auto record = [&](const char* field, JSValue result = {}) {
        return JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
            call(c[0], "push", {c[1]});
            return c[2];
        }, {events, field, result});
    };
    const auto history = [&] { return call(events, "join", {","}); };
    // Control the two await boundaries independently and check observable hook order.
    const auto init = createNativePromiseCapability();
    runtime.set("_initPromise", init.promise);
    runtime.set("init", record("init", init.promise));
    runtime.set("_initialized", true);
    constexpr std::array managerNames{"_inspector", "_animation", "_objects", "_geometries", "_attributes",
        "_pipelines", "_nodes", "_bindings", "_renderLists", "_renderContexts", "_textures", "info"};
    for (const char* name : managerNames) {
        auto manager = JSValue::object();
        manager.set("dispose", record(name));
        runtime.set(name, manager);
    }
    auto backend = runtime.get("backend");
    const auto gpu = createNativePromiseCapability();
    backend.set("dispose", record("backend", gpu.promise));
    // The real target dispose listeners evict their own Map keys during iteration.
    const auto bufferA = call(runtime, "_getFrameBufferTarget");
    call(bufferA, "addEventListener", {"dispose", record("canvas-buffer")});
    renderer.setOutputRenderTarget(b);
    const auto bufferB = call(runtime, "_getFrameBufferTarget");
    call(bufferB, "addEventListener", {"dispose", record("destination-buffer")});
    renderer.setRenderTarget(a, 3, 2);

    const auto promise = call(runtime, "dispose");
    const auto result = observeSettlement(promise);
    expect(history(), "init", "Disposal calls init before touching managers");
    drainMicrotasks();
    expect(history(), "init", "A pending initialization prevents cleanup");
    init.resolve.call({}, {runtime});
    drainMicrotasks();
    const std::string released = "init,_inspector,_animation,_objects,_geometries,_attributes,_pipelines,_nodes,"
                                 "_bindings,_renderLists,_renderContexts";
    const std::string finalHooks = ",_textures,info,backend";
    expect(history(), released + ",canvas-buffer,destination-buffer" + finalHooks,
           "Managers and both output buffers dispose in three.js order");
    expect(runtime.get("_frameBufferTargets").get("size"), 0, "Disposing outputs evicts both cached keys");
    expect(renderer.getRenderTarget(), a, "Pending backend keeps the previous target");
    expect(renderer.getActiveCubeFace(), 3, "Pending backend keeps the face");
    expect(renderer.getActiveMipmapLevel(), 2, "Pending backend keeps the mip");
    expect(!result.has("value") && !result.has("reason"), true, "Promise remains pending during backend disposal");
    const auto reason = JSValue::object();
    gpu.reject.call({}, {reason});
    drainMicrotasks();
    expect(result.get("reason"), reason, "Backend rejection preserves its reason");
    expect(renderer.getRenderTarget(), a, "Backend rejection preserves the selected target");
    expect(renderer.getActiveCubeFace(), 3, "Backend rejection preserves the face");
    expect(renderer.getActiveMipmapLevel(), 2, "Backend rejection preserves the mip");

    events.set("length", 0);
    backend.set("dispose", record("backend"));
    const auto second = renderer.dispose();
    expect(history(), "init", "Repeated disposal still awaits completed initialization");
    expect(awaitResult(second).isUndefined(), true, "Repeated disposal fulfills with undefined");
    expect(history(), released + finalHooks, "Repeated disposal calls managers again after outputs are evicted");
    expect(renderer.getRenderTarget(), nullptr, "A successful backend disposal resets the selected target");
    expect(renderer.getActiveCubeFace(), 0, "Successful disposal resets the face");
    expect(renderer.getActiveMipmapLevel(), 0, "Successful disposal resets the mip");
    expect(runtime.get("_initialized"), true, "three.js retains its initialized flag after disposal");
    expect(renderer.getOutputRenderTarget(), b, "Explicit output destination survives disposal");

    events.set("length", 0);
    runtime.get("_animation").set("dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        throw JSThrownValue(captures.at(0));
    }, {reason}));
    renderer.setRenderTarget(a, 3, 2);
    const auto interrupted = observeSettlement(renderer.dispose());
    drainMicrotasks();
    expect(interrupted.get("reason"), reason, "Manager exceptions reject disposal with the original value");
    expect(history(), "init,_inspector", "A manager exception skips remaining managers and backend cleanup");
    expect(renderer.getRenderTarget(), a, "Interrupted disposal leaves the target selected");

    events.set("length", 0);
    runtime.set("init", record("init", rejectNativePromise(reason)));
    const auto rejected = observeSettlement(renderer.dispose());
    drainMicrotasks();
    expect(rejected.get("reason"), reason, "Initialization rejection preserves its reason");
    expect(history(), "init", "Failed initialization skips all cleanup");
    expect(renderer.getRenderTarget(), a, "Failed initialization preserves the selected target");
}

std::array<int, 4> pixelChannels(const JSValue& pixel) {
    expect(pixel.get("length"), 4, "Target readback size");
    std::array<int, 4> actual;
    for (unsigned i = 0; i < actual.size(); ++i) actual[i] = static_cast<int>(pixel.get(JSValue(i)).toNumber());
    return actual;
}

std::array<int, 4> readPixel(WebGPURenderer& renderer, const JSValue& target, unsigned x, unsigned y,
                             unsigned layer = 0) {
    return pixelChannels(awaitResult(renderer.readRenderTargetPixelsAsync(target, x, y, 1, 1, 0, layer)));
}

void expectGray(const std::array<int, 4>& actual, int gray, const std::string& message) {
    const std::array expected{gray, gray, gray, 255};
    for (unsigned i = 0; i < actual.size(); ++i) {
        if (std::abs(actual[i] - expected[i]) > 1) throw std::runtime_error(message +
            " channel " + std::to_string(i) + " expected " + std::to_string(expected[i]) +
            ", got " + std::to_string(actual[i]));
    }
}

void runLayeredOutput(WebGPURenderer& renderer) {
    constexpr unsigned extent = 12, layers = 3;
    constexpr std::array grays{0.25, 0.5, 0.75};
    constexpr std::array encoded{137, 188, 225};
    auto options = JSValue::object();
    options.set("depth", layers);
    options.set("useArrayDepthTexture", true);
    const auto target = nativeRenderTargetConstructor().construct({extent, extent, options});
    const auto cameras = JSValue::array();
    const auto scene = nativeSceneConstructor().construct();
    const auto plane = nativePlaneGeometryConstructor().construct({2, 2});
    const auto vec4 = nativeTSLBase().get("vec4");
    for (unsigned layer = 0; layer < layers; ++layer) {
        const auto view = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
        call(view.get("position"), "set", {0, 0, 4});
        call(view, "updateMatrixWorld");
        call(view.get("layers"), "set", {layer});
        call(cameras, "push", {view});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        const auto gray = grays[layer];
        material.set("fragmentNode", vec4.call({}, {gray, gray, gray, 1}));
        const auto mesh = nativeMeshConstructor().construct({plane, material});
        call(mesh.get("layers"), "set", {layer});
        call(scene, "add", {mesh});
    }
    const auto camera = nativeArrayCameraConstructor().construct({cameras});
    call(camera.get("layers"), "enableAll");

    renderer.setOutputRenderTarget(target);
    renderer.setRenderTarget(nullptr, 1);
    const auto runtime = renderer.object();
    const auto intermediate = call(runtime, "_getFrameBufferTarget");
    expect(intermediate.get("texture").get("isArrayTexture"), true, "Intermediate has an array texture");
    const auto quads = runtime.get("_quadCache");
    const auto renderFrame = [&](unsigned rotation) {
        renderer.render(scene, camera);
        expect(renderer.getRenderTarget(), target, "Layered rendering restores the output destination");
        expect(renderer.getActiveCubeFace(), 1, "Output loop restores the incoming middle layer");
        for (unsigned layer = 0; layer < layers; ++layer) {
            const auto actual = readPixel(renderer, target, extent / 2, extent / 2, layer);
            expectGray(actual, encoded[(layer + rotation) % layers],
                "Array output frame " + std::to_string(rotation + 1) + " layer " + std::to_string(layer));
        }
    };
    renderFrame(0);
    const auto entry = call(quads, "get", {intermediate});
    const auto quad = entry.get("quad");
    const auto fragment = quad.get("material").get("fragmentNode");
    for (unsigned layer = 0; layer < layers; ++layer)
        call(cameras.get(JSValue(layer)).get("layers"), "set", {(layer + 1) % layers});
    renderFrame(1);
    expect(call(runtime, "_getFrameBufferTarget"), intermediate, "Layered intermediate is reused");
    expect(call(quads, "get", {intermediate}).get("quad"), quad, "All views and frames share the output quad");
    expect(quad.get("material").get("fragmentNode"), fragment, "Layer selection reuses the output fragment node");
    renderer.setRenderTarget(nullptr);
    renderer.setOutputRenderTarget(nullptr);
    call(target, "dispose");
    expect(call(quads, "has", {intermediate}), false, "Disposing the layered destination evicts its output quad");
}

struct ContextScene {
    JSValue scene = nativeSceneConstructor().construct();
    JSValue camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    JSValue mesh;
    JSValue seen = JSValue::object();

    explicit ContextScene(double gray) {
        call(camera.get("position"), "set", {0, 0, 4});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", nativeTSLBase().get("vec4").call({}, {gray, gray, gray, 1}));
        material.set("depthTest", false);
        material.set("depthWrite", false);
        mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
        call(scene, "add", {mesh});
        const auto observe = [&](const char* stage) {
            return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                auto seen = captures[0];
                const auto context = args[0].get("_currentRenderContext");
                auto event = JSValue::object();
                event.set("context", context);
                event.set("cameraArgument", args[2]);
                if (args.size() == 4) event.set("targetArgument", args[3]);
                if (context.isObject()) {
                    for (const auto* field : {"camera", "renderTarget", "textures", "depthTexture", "width", "height",
                                              "activeCubeFace", "activeMipmapLevel", "viewport", "scissor"})
                        event.set(field, context.get(field));
                    const auto viewport = context.get("viewportValue");
                    event.set("viewportValue", call(viewport, "clone"));
                    event.set("scissorValue", call(context.get("scissorValue"), "clone"));
                    event.set("minDepth", viewport.get("minDepth"));
                    event.set("maxDepth", viewport.get("maxDepth"));
                }
                seen.set(captures[1], event);
                return {};
            }, {seen, stage});
        };
        scene.set("onBeforeRender", observe("sceneBefore"));
        mesh.set("onBeforeRender", observe("objectBefore"));
        mesh.set("onAfterRender", observe("objectAfter"));
        scene.set("onAfterRender", observe("sceneAfter"));
    }
};

void runRenderContexts(WebGPURenderer& renderer) {
    auto options = JSValue::object();
    options.set("depthBuffer", false);
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    const auto primeTarget = nativeRenderTargetConstructor().construct({16, 12, options});
    call(primeTarget.get("viewport"), "set", {1.75, 0.5, 13.875, 11.75});
    auto primeViewport = primeTarget.get("viewport");
    primeViewport.set("minDepth", 0.25);
    primeViewport.set("maxDepth", 0.75);
    ContextScene prime(0.5);
    renderer.setRenderTarget(primeTarget, 0, 1);
    renderer.render(prime.scene, prime.camera);
    const auto primeDraw = prime.seen.get("objectBefore");
    expect(primeDraw.get("activeMipmapLevel"), 1, "Object sees the selected mip level");
    expect(primeDraw.get("width"), 8, "Mip width");
    expect(primeDraw.get("height"), 6, "Mip height");
    expectViewport(primeDraw.get("viewportValue"), {1, 0, 6, 5}, "Mip viewport floors the origin and shifts only the extent");
    expect(primeDraw.get("minDepth"), 0.25, "Mip viewport retains minDepth");
    expect(primeDraw.get("maxDepth"), 0.75, "Mip viewport retains maxDepth");

    auto outerOptions = JSValue::object();
    outerOptions.set("depthBuffer", false);
    outerOptions.set("depth", 2);
    auto outerTarget = nativeRenderTargetConstructor().construct({16, 12, outerOptions});
    call(outerTarget.get("viewport"), "set", {1, 1, 12, 10});
    call(outerTarget.get("scissor"), "set", {3, 2, 20, 16});
    call(renderer.object(), "setScissorTest", {true});
    outerTarget.set("scissorTest", true);
    const auto innerTarget = nativeRenderTargetConstructor().construct({10, 8, options});
    ContextScene outer(0.25), inner(0.75);
    outer.mesh.set("onBeforeRender", JSValue::function(+[](const JSValue& mesh, const Args& args, const Args& c) -> JSValue {
        c[0].call(mesh, args);
        const auto renderer = args[0];
        const auto context = renderer.get("_currentRenderContext");
        const auto target = call(renderer, "getRenderTarget");
        const auto face = call(renderer, "getActiveCubeFace");
        const auto mip = call(renderer, "getActiveMipmapLevel");
        call(renderer, "setRenderTarget", {c[1]});
        call(renderer, "render", {c[2], c[3]});
        expect(renderer.get("_currentRenderContext"), context, "Nested render returns to the outer object context");
        call(renderer, "setRenderTarget", {target, face, mip});
        return {};
    }, {outer.mesh.get("onBeforeRender"), innerTarget, inner.scene, inner.camera}));
    renderer.setRenderTarget(outerTarget, 1);
    renderer.render(outer.scene, outer.camera);

    const auto before = outer.seen.get("sceneBefore");
    const auto draw = outer.seen.get("objectBefore");
    const auto innerDraw = inner.seen.get("objectBefore");
    const auto outerContext = draw.get("context");
    expect(before.get("context"), primeDraw.get("context"), "Compatible attachments share the top-level context");
    expect(before.get("context"), outerContext, "Scene and mesh see the same context");
    expect(before.get("cameraArgument"), outer.camera, "Scene receives this render's camera");
    expect(before.get("targetArgument"), outerTarget, "Scene receives this render's target");
    expect(before.get("camera"), prime.camera, "Scene callback precedes assigning the current camera");
    expect(before.get("renderTarget"), primeTarget, "Scene callback precedes assigning the current target");
    expect(before.get("activeMipmapLevel"), 1, "Scene callback still sees the preceding mip level");
    expectViewport(before.get("viewportValue"), {1, 1, 12, 10}, "Scene sees the incoming viewport");
    expectViewport(before.get("scissorValue"), {3, 2, 20, 16}, "Scene receives the scissor before clipping");
    expect(draw.get("camera"), outer.camera, "Outer object sees its camera");
    expect(draw.get("renderTarget"), outerTarget, "Outer object sees its target");
    expect(draw.get("textures"), outerTarget.get("textures"), "Context exposes the active attachment array");
    expect(draw.get("depthTexture"), nullptr, "Color-only target has no depth texture");
    expect(draw.get("activeCubeFace"), 1, "Outer object sees its selected array layer");
    expect(draw.get("activeMipmapLevel"), 0, "Outer object sees the new mip level");
    expect(draw.get("viewport"), true, "Non-full viewport is active");
    expect(draw.get("scissor"), true, "Partial scissor is active when enabled on the canvas");
    expectViewport(draw.get("scissorValue"), {3, 2, 13, 10}, "Object sees the scissor clipped to target bounds");
    expect(innerDraw.get("context").strictEquals(outerContext), false, "Reentry isolates otherwise compatible contexts");
    expect(innerDraw.get("camera"), inner.camera, "Nested object sees its camera");
    expect(innerDraw.get("renderTarget"), innerTarget, "Nested object sees its target");
    expect(innerDraw.get("width"), 10, "Nested target width");
    expect(innerDraw.get("height"), 8, "Nested target height");
    expect(inner.seen.get("objectAfter").get("context"), innerDraw.get("context"), "Inner object finishes inside the inner context");
    expect(inner.seen.get("sceneAfter").get("context"), outerContext, "Inner scene finishes after restoring the outer context");
    expect(outer.seen.get("objectAfter").get("renderTarget"), outerTarget, "Outer object resumes on its array target");
    expect(outer.seen.get("objectAfter").get("activeCubeFace"), 1, "Outer object resumes on the selected layer");
    expect(outer.seen.get("sceneAfter").get("context"), nullptr, "Top-level scene finishes after restoring the idle context");
    expectGray(readPixel(renderer, outerTarget, 7, 6, 1), 64, "Outer draw resumes on its original layer");
    expectGray(readPixel(renderer, outerTarget, 2, 6, 1), 0, "Canvas scissor excludes pixels inside the outer viewport");
    expectGray(readPixel(renderer, innerTarget, 5, 4), 191, "Nested draw writes to its own framebuffer");

    call(renderer.object(), "setScissorTest", {false});
    auto depthTarget = nativeRenderTargetConstructor().construct({10, 8});
    depthTarget.set("scissorTest", true);
    call(depthTarget.get("scissor"), "set", {1, 1, 5, 4});
    renderer.setRenderTarget(depthTarget);
    renderer.render(prime.scene, prime.camera);
    const auto depthDraw = prime.seen.get("objectBefore");
    expect(depthDraw.get("context").strictEquals(outerContext), false, "Depth attachments have a distinct context at the same call depth");
    expect(depthDraw.get("depthTexture").get("isDepthTexture"), true, "Object sees the generated depth attachment");
    expect(depthDraw.get("scissor"), false, "Target scissor alone does not enable the context scissor");
    expectGray(readPixel(renderer, depthTarget, 8, 6), 128, "The whole target is drawn while the canvas scissor is disabled");
    const auto runtime = renderer.object();
    expect(call(runtime, "_renderScene", {prime.scene, prime.camera}), depthDraw.get("context"),
           "Internal render returns its cached context after restoring the outer render");
    expect(renderer.render(prime.scene, prime.camera).isUndefined(), true, "Public render returns undefined");
    renderer.clear();
    const auto clearContext = call(runtime.get("_renderContexts"), "get", {depthTarget, nullptr, -1});
    expect(clearContext.strictEquals(depthDraw.get("context")), false, "Manual clear uses a separate context");
    expect(clearContext.get("renderTarget"), depthTarget, "Manual clear records the selected target");
    expect(clearContext.get("depthTexture"), depthDraw.get("depthTexture"), "Manual clear reuses the target depth texture");
    renderer.setRenderTarget(nullptr);
}

void runFramebufferCopyContexts(WebGPURenderer& renderer, const JSValue& camera) {
    constexpr unsigned extent = 8;
    const auto targetClass = nativeRenderTargetConstructor();
    const auto previous = targetClass.construct({extent, extent});
    const auto current = targetClass.construct({extent, extent});
    const auto readback = targetClass.construct({extent, extent});
    auto options = JSValue::object();
    options.set("type", HalfFloatType);
    const auto halfFloatTarget = targetClass.construct({extent, extent, options});
    const auto copyClass = nativeFramebufferTextureConstructor();
    const auto sceneCopy = copyClass.construct({extent, extent});
    const auto objectCopy = copyClass.construct({extent, extent});
    const auto idleCopy = copyClass.construct({extent, extent});

    auto red = nativeSceneConstructor().construct();
    red.set("background", nativeColorConstructor().construct({1, 0, 0}));
    renderer.setRenderTarget(current);
    renderer.setClearColor(Color(0, 0, 1), 1);
    renderer.clear();
    renderer.setRenderTarget(previous);
    renderer.render(red, camera);

    const auto plane = nativePlaneGeometryConstructor().construct({2, 2});
    auto green = nativeMeshBasicNodeMaterialConstructor().construct();
    green.set("fragmentNode", nativeTSLBase().get("vec4").call({}, {0, 1, 0, 1}));
    auto mesh = nativeMeshConstructor().construct({plane, green});
    auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    scene.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto renderer = args.at(0);
        const auto selected = call(renderer, "getRenderTarget");
        call(renderer, "setRenderTarget", {captures.at(1)});
        call(renderer, "copyFramebufferToTexture", {captures.at(0)});
        return call(renderer, "setRenderTarget", {selected});
    }, {sceneCopy, halfFloatTarget}));
    mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        return call(args.at(0), "copyFramebufferToTexture", {captures.at(0)});
    }, {objectCopy}));
    renderer.setRenderTarget(current);
    renderer.render(scene, camera);
    renderer.copyFramebufferToTexture(idleCopy);

    const auto uv = nativeTSLBase().get("vec2").call({}, {.5, .5});
    const auto sample = nativeTextureNodeBinding("texture");
    const auto check = [&](const JSValue& copy, std::array<int, 4> expected, const char* message) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", sample.call({}, {copy, uv}));
        const auto preview = nativeSceneConstructor().construct();
        call(preview, "add", {nativeMeshConstructor().construct({plane, material})});
        renderer.setRenderTarget(readback);
        renderer.render(preview, camera);
        const auto actual = readPixel(renderer, readback, extent / 2, extent / 2);
        for (unsigned i = 0; i < actual.size(); ++i) expect(actual[i], expected[i], message);
    };
    check(sceneCopy, {255, 0, 0, 255}, "Scene callback copies the previous red target before the attachment changes");
    expect(sceneCopy.get("type"), HalfFloatType, "FramebufferTexture takes its public type from the temporarily selected target");
    check(objectCopy, {0, 0, 255, 255}, "Object callback copies the current blue target before the green draw");
    expect(objectCopy.get("type"), UnsignedByteType, "Object callback initializes the texture from the restored selection");
    check(idleCopy, {0, 255, 0, 255}, "Copy after render reads the selected target after the green draw");

    auto runtime = renderer.object();
    const auto colorSpace = runtime.get("outputColorSpace");
    runtime.set("outputColorSpace", LinearSRGBColorSpace);
    renderer.setRenderTarget(nullptr);
    renderer.setClearColor(Color(1, 1, 0), 1);
    renderer.clear();
    auto twoAttachments = JSValue::object();
    twoAttachments.set("count", 2);
    twoAttachments.set("depthBuffer", false);
    const auto firstUse = targetClass.construct({extent, extent, twoAttachments});
    const auto screenCopy = copyClass.construct({extent, extent});
    renderer.setRenderTarget(firstUse);
    renderer.setClearColor(Color(1, 0, 1), 1);
    renderer.clear();
    auto empty = nativeSceneConstructor().construct();
    empty.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        return call(args.at(0), "copyFramebufferToTexture", {captures.at(0)});
    }, {screenCopy}));
    renderer.render(empty, camera);
    check(screenCopy, {255, 255, 0, 255}, "First scene callback with two color attachments copies the yellow screen");
    runtime.set("outputColorSpace", colorSpace);
    renderer.setClearColor(Color(0, 0, 0), 1);
    renderer.setRenderTarget(nullptr);
}

void runFramebufferDepthCopyContext(WebGPURenderer& renderer, const JSValue& camera) {
    constexpr unsigned baseSize = 8, mipSize = baseSize / 2;
    const auto targets = nativeRenderTargetConstructor();
    auto options = JSValue::object();
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    auto previous = targets.construct({baseSize, baseSize, options});
    const auto current = targets.construct({mipSize, mipSize});
    const auto depth = nativeDepthTextureConstructor();
    const auto replacement = depth.construct({mipSize, mipSize, UnsignedIntType});
    auto replacementOptions = JSValue::object();
    replacementOptions.set("depthTexture", replacement);
    const auto owner = targets.construct({mipSize, mipSize, replacementOptions});
    const auto empty = nativeSceneConstructor().construct();
    const auto savedDepth = renderer.getClearDepth();

    renderer.setRenderTarget(owner);
    renderer.setClearDepth(.875);
    renderer.clear();
    renderer.setRenderTarget(current);
    renderer.setClearDepth(.125);
    renderer.clear();
    renderer.setRenderTarget(previous);
    renderer.setClearDepth(.25);
    renderer.render(empty, camera);
    const auto baseCopy = depth.construct({baseSize, baseSize, UnsignedIntType});
    renderer.copyFramebufferToTexture(baseCopy);
    renderer.setRenderTarget(previous, 0, 1);
    renderer.setClearDepth(.625);
    renderer.render(empty, camera);

    // The previous pass still references its implicit mip attachment after this edit.
    previous.set("depthTexture", replacement);
    const auto mipCopy = depth.construct({mipSize, mipSize, UnsignedIntType});
    auto scene = nativeSceneConstructor().construct();
    scene.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        return call(args.at(0), "copyFramebufferToTexture", {captures.at(0)});
    }, {mipCopy}));
    renderer.setRenderTarget(current);
    renderer.render(scene, camera);
    renderer.setClearDepth(savedDepth);

    const auto texel = nativeTSLBaseBinding("ivec2").call({}, {1, 1});
    const auto load = nativeTextureNodeBinding("textureLoad");
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {
        load.call({}, {baseCopy, texel}), load.call({}, {mipCopy, texel}), load.call({}, {replacement, texel}), 1}));
    const auto preview = nativeSceneConstructor().construct();
    call(preview, "add", {nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material})});
    renderer.render(preview, camera);
    const auto pixel = readPixel(renderer, current, mipSize / 2, mipSize / 2);
    expect(pixel[0], 64, "Copy outside render reads the base mip depth");
    expect(pixel[1], 159, "Scene callback copies the preceding implicit depth attachment at mip one");
    expect(pixel[2], 223, "The replacement depth attachment retains its distinct value");
    renderer.setRenderTarget(nullptr);
}

void runInitRenderTarget(WebGPURenderer& renderer) {
    const auto createTarget = nativeRenderTargetConstructor();
    const auto runtime = renderer.object();
    const auto memory = renderer.info.get("memory");
    const auto targetCount = memory.get("renderTargets").toNumber();
    auto options = JSValue::object();
    options.set("count", 2);
    const auto initialized = createTarget.construct({3, 2, options});
    const auto first = initialized.get("texture");
    auto image = JSValue::object();
    image.set("width", 9);
    image.set("height", 5);
    auto wrapper = JSValue::object();
    wrapper.set("image", image);
    first.get("source").set("data", wrapper);
    initialized.get("textures").get(JSValue(1)).get("source").set("data", image);
    const auto originalVersion = first.get("version").toNumber();
    auto layerOptions = JSValue::object();
    layerOptions.set("depth", 2);
    layerOptions.set("depthBuffer", false);
    const auto selected = createTarget.construct({12, 8, layerOptions});
    renderer.setRenderTarget(selected, 1);
    auto backend = runtime.get("backend");
    auto observed = JSValue::object();
    const auto hook = backend.get("initRenderTarget");
    backend.set("initRenderTarget", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto result = captures[0];
        result.set("context", args.at(0));
        result.set("width", args.at(0).get("width"));
        result.set("height", args.at(0).get("height"));
        return {};
    }, {observed}));
    expect(call(runtime, "initRenderTarget", {initialized}).isUndefined(), true, "initRenderTarget return value");
    backend.set("initRenderTarget", hook);
    const auto context = call(runtime.get("_renderContexts"), "get", {initialized});
    expect(observed.get("context"), context, "Backend receives the cached default-MRT context");
    expect(observed.get("width"), 9, "Backend sees the initialized width");
    expect(observed.get("height"), 5, "Backend sees the initialized height");
    expect(context.get("renderTarget"), initialized, "Initialized context target");
    expect(context.get("textures"), initialized.get("textures"), "All MRT color attachments are exposed");
    expect(context.get("depth"), true, "Initialized context uses depth");
    expect(context.get("stencil"), false, "Initialized context stencil default");
    const auto depth = context.get("depthTexture");
    expect(depth.get("renderTarget"), initialized, "Implicit depth texture belongs to the initialized target");
    expect(memory.get("renderTargets"), targetCount + 1, "Initializing allocates one render target");
    expect(first.get("version"), originalVersion + 1, "First initialization increments the attachment version");
    renderer.initRenderTarget(initialized);
    expect(first.get("version"), originalVersion + 1, "Repeating initialization preserves the attachment version");
    expect(context.get("depthTexture"), depth, "Repeating initialization retains the implicit depth attachment");
    expect(memory.get("renderTargets"), targetCount + 1, "Repeated initialization reuses the GPU allocation");
    expect(awaitResult(renderer.readRenderTargetPixelsAsync(initialized, 8, 4, 1, 1, 1)).get("length"), 4,
           "GPU attachment dimensions follow the nested texture image even before the first draw");
    expect(renderer.getRenderTarget(), selected, "Initializing a different target preserves the selected target");
    expect(renderer.getActiveCubeFace(), 1, "Initializing a different target preserves the selected layer");
    auto depthOptions = JSValue::object();
    depthOptions.set("count", 0);
    const auto explicitDepth = nativeDepthTextureConstructor().construct({7, 3});
    depthOptions.set("depthTexture", explicitDepth);
    const auto depthOnly = createTarget.construct({3, 2, depthOptions});
    ContextScene draw(.75);
    draw.mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        call(args[0], "initRenderTarget", {c[0]});
        expect(call(args[0], "getActiveCubeFace"), 1, "Initialization in a draw keeps the current layer");
        return {};
    }, {depthOnly}));
    renderer.render(draw.scene, draw.camera);
    const auto depthContext = call(runtime.get("_renderContexts"), "get", {depthOnly});
    expect(depthContext.get("textures").get("length"), 0, "Depth-only initialization keeps an empty color list");
    expect(depthContext.get("depthTexture"), explicitDepth, "Depth-only target retains its explicit depth texture");
    expect(depthContext.get("width"), 7, "Depth-only width comes from the depth image");
    expect(depthContext.get("height"), 3, "Depth-only height comes from the depth image");
    expectGray(readPixel(renderer, selected, 6, 4, 1), 191, "Draw resumes on its original target and layer");
    call(initialized, "dispose");
    call(selected, "dispose");
    call(depthOnly, "dispose");
    expect(memory.get("renderTargets"), targetCount, "Disposal releases all three initialized targets");
    renderer.setRenderTarget(nullptr);
}

void runClippingPixels(WebGPURenderer& renderer) {
    const auto scene = nativeSceneConstructor().construct();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {0, 0, 4});
    const auto geometry = nativePlaneGeometryConstructor().construct({3, 3});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto mesh = [&](double gray, double z, int order) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {gray, gray, gray, 1}));
        auto result = nativeMeshConstructor().construct({geometry, material});
        result.set("renderOrder", order);
        result.get("position").set("z", z);
        return result;
    };
    auto group = nativeClippingGroupConstructor().construct();
    const auto clipPlane = [](int x, int y) {
        return nativePlaneConstructor().construct({nativeVector3Constructor().construct({x, y, 0}), 0});
    };
    auto x = clipPlane(1, 0);
    call(group.get("clippingPlanes"), "push", {x});
    const auto subgroup = nativeGroupConstructor().construct();
    call(subgroup, "add", {mesh(0.75, 0, 0)});
    call(group, "add", {subgroup});
    call(scene, "add", {group, mesh(0.25, -0.5, 1)});
    const auto target = nativeRenderTargetConstructor().construct({16, 16});
    renderer.setRenderTarget(target);
    const auto check = [&](unsigned col, unsigned row, int gray, const char* why) {
        expectGray(readPixel(renderer, target, col, row), gray, why);
    };
    renderer.render(scene, camera);
    check(3, 8, 64, "Outside the group plane the root mesh remains visible");
    check(10, 8, 191, "The grouped mesh covers the positive half-space");

    x.set("constant", -0.5);
    renderer.render(scene, camera);
    check(10, 8, 64, "Editing the plane in place moves the clip boundary");
    check(13, 8, 191, "Pixels beyond the moved plane remain visible");
    camera.get("position").set("x", 0.25);
    renderer.render(scene, camera);
    check(10, 8, 191, "The clipping plane remains in world space as the camera moves");
    camera.get("position").set("x", 0);
    group.set("enabled", false);
    renderer.render(scene, camera);
    check(3, 8, 191, "Disabling the group restores the formerly clipped pixels");

    group.set("enabled", true);
    x.set("constant", 0);
    call(group.get("clippingPlanes"), "push", {clipPlane(0, 1)});
    renderer.render(scene, camera);
    check(3, 3, 64, "Union discards when only the x plane clips");
    check(12, 12, 64, "Union discards when only the y plane clips");
    check(12, 3, 191, "Union preserves pixels inside both planes");
    group.set("clipIntersection", true);
    renderer.render(scene, camera);
    check(3, 3, 191, "Intersection retains a pixel clipped by just the x plane");
    check(12, 12, 191, "Intersection retains a pixel clipped by just the y plane");
    check(3, 12, 64, "Intersection discards a pixel clipped by both planes");
    renderer.setRenderTarget(nullptr);
}

void runSharedBackendDispose(VulkanRenderer& backend) {
    const auto targets = nativeRenderTargetConstructor();
    const auto privateTarget = targets.construct({8, 8});
    const auto sharedTarget = targets.construct({8, 8});
    WebGPURenderer first(backend), second(backend);
    awaitResult(first.init());
    awaitResult(second.init());
    ContextScene dark(.25), light(.75);

    first.setOutputRenderTarget(privateTarget);
    first.render(dark.scene, dark.camera);
    expectGray(readPixel(first, privateTarget, 4, 4), 137, "First renderer converts linear gray into its private output");
    const auto quads = first.object().get("_quadCache");
    const auto intermediate = call(first.object(), "_getFrameBufferTarget");
    expect(call(quads, "has", {intermediate}), true, "Private output caches its fullscreen quad");
    first.setRenderTarget(sharedTarget);
    first.render(dark.scene, dark.camera);
    second.setRenderTarget(sharedTarget);
    second.render(light.scene, light.camera);
    expectGray(readPixel(second, sharedTarget, 4, 4), 191, "Both renderers have used the shared target");

    const auto uint32 = nativeGlobalBinding("Uint32Array");
    const auto privateBuffer = nativeStorageBufferAttributeConstructor().construct({1, 1, uint32});
    const auto sharedBuffer = nativeStorageBufferAttributeConstructor().construct({1, 1, uint32});
    const auto kernel = [](const JSValue& attribute, int value) {
        const auto storage = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "uint", 1});
        const auto constant = nativeTSLBaseBinding("uint").call({}, {value});
        const auto fn = nativeTSLBaseBinding("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& c) -> JSValue {
                call(call(c[0], "element", {0}), "assign", {c[1]});
                return {};
            }, {storage, constant})});
        return call(fn.call(), "compute", {1});
    };
    const auto baseline = backend.getInfo().computePipelines;
    const auto privateKernel = kernel(privateBuffer, 17);
    const auto sharedKernel = kernel(sharedBuffer, 29);
    first.compute(privateKernel);
    first.compute(sharedKernel);
    second.compute(sharedKernel);
    expect(backend.getInfo().computePipelines, baseline + 2, "Two distinct compute pipelines serve both renderers");

    // Identical sources isolate transfer ownership from target and buffer ownership.
    const auto canceledPixels = observeSettlement(first.readRenderTargetPixelsAsync(sharedTarget, 4, 4, 1, 1));
    const auto survivingPixels = observeSettlement(second.readRenderTargetPixelsAsync(sharedTarget, 4, 4, 1, 1));
    const auto canceledStorage = observeSettlement(first.getArrayBufferAsync(sharedBuffer));
    const auto survivingStorage = observeSettlement(second.getArrayBufferAsync(sharedBuffer));
    drainMicrotasks();
    for (const auto& read : {canceledPixels, survivingPixels, canceledStorage, survivingStorage})
        expect(!read.has("value") && !read.has("reason"), true, "Both renderers' transfers await a host task");
    awaitResult(first.dispose());
    for (const auto& read : {canceledPixels, canceledStorage}) {
        waitForSettlement(read);
        expect(read.has("reason"), true, "Pending read on the disposed renderer rejects");
    }
    waitForSettlement(survivingPixels);
    waitForSettlement(survivingStorage);
    expectGray(pixelChannels(survivingPixels.get("value")), 191, "Peer disposal preserves the pending GPU pixel copy");
    expect(uint32.construct({survivingStorage.get("value")}).get("0"), 29, "Peer disposal preserves the pending storage copy");
    expect(backend.getInfo().computePipelines, baseline + 1, "Disposal releases only the private compute pipeline");
    const auto retired = observeSettlement(second.getArrayBufferAsync(privateBuffer));
    waitForSettlement(retired);
    expect(retired.has("reason"), true, "Private storage is gone after its sole renderer is disposed");
    const auto retiredPixels = observeSettlement(second.readRenderTargetPixelsAsync(privateTarget, 4, 4, 1, 1));
    waitForSettlement(retiredPixels);
    expect(retiredPixels.has("reason"), true, "Private GPU output is gone after its sole renderer is disposed");
    expect(call(quads, "has", {intermediate}), false, "Disposal evicts the fullscreen quad of the private output");
    expect(second.getRenderTarget(), sharedTarget, "Peer disposal preserves the second renderer's selected target");
    expectGray(readPixel(second, sharedTarget, 4, 4), 191, "Peer disposal preserves the previous GPU pixels");

    const auto scopedTarget = targets.construct({8, 8});
    {
        WebGPURenderer scoped(backend);
        awaitResult(scoped.init());
        scoped.compute(privateKernel);
        scoped.setRenderTarget(scopedTarget);
        scoped.render(light.scene, light.camera);
        expectGray(readPixel(scoped, scopedTarget, 4, 4), 191, "Scoped renderer owns a readable GPU target");
        expect(backend.getInfo().computePipelines, baseline + 2, "Scoped renderer adds a private compute pipeline");
    }
    expect(backend.getInfo().computePipelines, baseline + 1, "Wrapper destruction removes its private compute pipeline");
    const auto afterScope = observeSettlement(second.readRenderTargetPixelsAsync(scopedTarget, 4, 4, 1, 1));
    waitForSettlement(afterScope);
    expect(afterScope.has("reason"), true, "Wrapper destruction removes its private GPU target");
    second.render(dark.scene, dark.camera);
    expectGray(readPixel(second, sharedTarget, 4, 4), 64, "Surviving renderer can draw and read back another frame");
    awaitResult(second.dispose());
    expect(backend.getInfo().computePipelines, baseline, "The last renderer releases the shared compute pipeline");

    WebGPURenderer initializing(backend);
    initializing.setRenderTarget(privateTarget, 3, 2);
    const auto pending = initializing.init();
    const auto disposed = initializing.dispose();
    expect(initializing.getRenderTarget(), privateTarget, "Real initialization defers the target reset");
    expect(awaitResult(pending), initializing.object(), "Initialization completes when disposal is already pending");
    expect(awaitResult(disposed).isUndefined(), true, "Real disposal fulfills after initialization");
    expect(initializing.getRenderTarget(), nullptr, "Disposing during real initialization resets the target");
}

void runOwnerBackendDispose(WebGPURenderer& owner) {
    auto& device = owner.vulkanBackend();
    const auto lifetime = device.weak_from_this();
    WebGPURenderer borrower(device);
    awaitResult(borrower.init());
    const auto target = nativeRenderTargetConstructor().construct({8, 8});
    ContextScene gray(.5), dark(.25);
    auto guard = JSValue::object();
    gray.scene.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        try { call(args.at(0).get("backend"), "dispose"); }
        catch (const std::logic_error&) {
            auto guard = c.at(0);
            guard.set("rejected", true);
            return {};
        }
        throw std::runtime_error("Backend disposal unexpectedly succeeded during onBeforeRender");
    }, {guard}));
    borrower.setRenderTarget(target);
    borrower.render(gray.scene, gray.camera);
    expect(guard.get("rejected"), true, "Synchronous backend disposal is rejected from onBeforeRender");
    expectGray(readPixel(borrower, target, 4, 4), 128, "The interrupted disposal leaves the current frame intact");
    awaitResult(owner.dispose());
    expect(lifetime.expired(), false, "The borrower keeps the owned Vulkan device alive");
    expectGray(readPixel(borrower, target, 4, 4), 128, "The borrower's image survives disposal of the device owner");
    borrower.render(dark.scene, dark.camera);
    expectGray(readPixel(borrower, target, 4, 4), 64, "The borrower can still submit and read back a new frame");
    for (const auto& message : device.getValidationMessages()) throw std::runtime_error(message);
    awaitResult(borrower.dispose());
    expect(lifetime.expired(), true, "The last borrower releases the owned Vulkan device");
}

void runPixels(bool validation) {
    constexpr unsigned extent = 16;
    WebGPURenderer renderer(VulkanRendererParameters{extent, extent, validation});
    awaitResult(renderer.init());
    auto& backend = renderer.vulkanBackend();
    if (validation && !backend.getInfo().validationEnabled) throw std::runtime_error("Validation layer was not enabled");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {0, 0, 4});
    const auto plane = nativePlaneGeometryConstructor().construct({2, 2});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto scene = [&](double gray, double opacity = 1) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {gray, gray, gray, opacity}));
        material.set("transparent", opacity != 1);
        material.set("depthTest", false);
        material.set("depthWrite", false);
        const auto result = nativeSceneConstructor().construct();
        call(result, "add", {nativeMeshConstructor().construct({plane, material})});
        return result;
    };
    const auto checkAt = [&](const JSValue& target, unsigned x, unsigned y, int gray, const char* message) {
        std::array<int, 4> actual;
        if (target.isNull()) {
            const auto pixels = backend.readPixels();
            if (pixels.size() != extent * extent * 4) throw std::runtime_error("Canvas readback size mismatch");
            const auto offset = (y * extent + x) * 4;
            for (unsigned i = 0; i < actual.size(); ++i) actual[i] = pixels[offset + i];
        } else {
            actual = readPixel(renderer, target, x, y);
        }
        expectGray(actual, gray, message);
    };
    const auto check = [&](const JSValue& target, int gray, const char* message) {
        checkAt(target, extent / 2, extent / 2, gray, message);
    };
    const auto gray = scene(.25);
    const auto lightGray = scene(.5);
    const auto custom = nativeRenderTargetConstructor().construct({extent, extent});
    const auto ordinary = nativeRenderTargetConstructor().construct({extent, extent});

    renderer.render(gray, camera);
    check(nullptr, 137, "Default sRGB canvas converts linear gray");
    const auto quadrants = nativeSceneConstructor().construct();
    const auto tile = nativePlaneGeometryConstructor().construct({1, 1});
    struct Sample { double x, y, linear; int encoded; };
    const std::array corners{Sample{-.5, .5, .25, 137}, Sample{.5, .5, .5, 188},
                             Sample{-.5, -.5, .75, 225}, Sample{.5, -.5, 1, 255}};
    for (const auto& [x, y, linear, encoded] : corners) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {linear, linear, linear, 1}));
        const auto mesh = nativeMeshConstructor().construct({tile, material});
        call(mesh.get("position"), "set", {x, y, 0});
        call(quadrants, "add", {mesh});
    }
    renderer.render(quadrants, camera);
    for (const auto& [x, y, linear, encoded] : corners) {
        checkAt(nullptr, x < 0 ? extent / 4 : 3 * extent / 4, y > 0 ? extent / 4 : 3 * extent / 4,
                encoded, "Output pass keeps each quadrant at its screen coordinates");
    }
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    renderer.render(gray, camera);
    check(nullptr, 64, "Direct linear canvas render");
    renderer.setOutputRenderTarget(custom);
    renderer.render(gray, camera);
    check(custom, 64, "Direct linear render to custom destination");
    renderer.setRenderTarget(ordinary);
    renderer.object().set("outputColorSpace", SRGBColorSpace);
    renderer.render(lightGray, camera);
    check(ordinary, 128, "Independent target preserves linear output");
    check(custom, 64, "Independent draw preserves the destination");
    renderer.setRenderTarget(nullptr);
    renderer.render(gray, camera);
    check(custom, 137, "Custom sRGB destination converts linear gray");
    check(ordinary, 128, "Custom output preserves the independent target");

    renderer.object().set("toneMapping", LinearToneMapping);
    renderer.object().set("toneMappingExposure", 2);
    renderer.render(gray, camera);
    check(custom, 188, "Linear tone mapping doubles .25 before sRGB conversion");
    renderer.object().set("toneMappingExposure", 3);
    renderer.render(gray, camera);
    check(custom, 225, "Changing only exposure updates the next frame");
    renderer.object().set("toneMapping", NoToneMapping);
    renderer.render(gray, camera);
    check(custom, 137, "Switching tone mapping off restores the original output");
    renderer.object().set("toneMappingExposure", 1);

    renderer.setRenderTarget(nullptr);
    renderer.setClearColor(Color(.5, .5, .5), 1);
    renderer.clear();
    check(custom, 188, "Custom sRGB destination presents the converted manual clear");
    renderer.setRenderTarget(nullptr);
    renderer.setOutputRenderTarget(nullptr);
    renderer.setClearColor(Color(0, 0, 0), 1);
    renderer.clear();
    check(nullptr, 0, "Canvas presents the manual black clear");
    renderer.object().set("autoClear", false);
    const auto transparentWhite = scene(1, .5);
    renderer.render(transparentWhite, camera);
    check(nullptr, 188, "First blended frame converts linear .5");
    renderer.render(transparentWhite, camera);
    check(nullptr, 225, "Second frame blends into retained linear color and converts .75");
    renderer.object().set("autoClear", true);
    runLayeredOutput(renderer);
    runRenderContexts(renderer);
    runInitRenderTarget(renderer);
    runClippingPixels(renderer);
    runFramebufferCopyContexts(renderer, camera);
    runFramebufferDepthCopyContext(renderer, camera);
    runSharedBackendDispose(backend);
    runOwnerBackendDispose(renderer);
}
}

int main(int argc, char** argv) {
    try {
        if (argc > 1) {
            if (std::string_view(argv[1]) != "--gpu" || argc > 3 ||
                (argc == 3 && std::string_view(argv[2]) != "--validation"))
                throw std::invalid_argument("Expected --gpu [--validation]");
            runPixels(argc == 3);
            std::cout << "Modern renderer output target pixels passed\n";
            return 0;
        }
        run();
        runDisposeOrder();
        std::cout << "Modern renderer output target selection and lifecycle passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
