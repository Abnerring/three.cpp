#include <constants.h>
#include "cameras/ArrayCamera.h"
#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "core/RenderTarget.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "math/Color.h"
#include "math/ColorManagement.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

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
    WebGPURenderer renderer(VulkanRendererParameters{32, 20});
    auto runtime = renderer.object();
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

JSValue awaitResult(const JSValue& promise) {
    auto result = JSValue::object();
    const auto record = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set(captures[1], args.at(0));
            return {};
        }, {result, key});
    };
    awaitNativePromise(promise, record("value"), record("error"));
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!result.has("value") && !result.has("error")) {
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("GPU promise timed out");
        if (drainMicrotasks() || drainHostTasks()) continue;
        std::this_thread::sleep_for(1ms);
    }
    if (result.has("error")) throw std::runtime_error(result.get("error").toString());
    return result.get("value");
}

std::array<int, 4> readPixel(WebGPURenderer& renderer, const JSValue& target, unsigned x, unsigned y,
                             unsigned layer = 0) {
    const auto pixel = awaitResult(renderer.readRenderTargetPixelsAsync(target, x, y, 1, 1, 0, layer));
    expect(pixel.get("length"), 4, "Target readback size");
    std::array<int, 4> actual;
    for (unsigned i = 0; i < actual.size(); ++i) actual[i] = static_cast<int>(pixel.get(JSValue(i)).toNumber());
    return actual;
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
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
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
        std::cout << "Modern renderer output target selection and lifecycle passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
