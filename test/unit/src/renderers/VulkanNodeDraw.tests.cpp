#include "cameras/ArrayCamera.h"
#include "cameras/OrthographicCamera.h"
#include "core/BufferAttribute.h"
#include "core/InterleavedBuffer.h"
#include "core/InterleavedBufferAttribute.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "core/NativeObject.h"
#include "core/RenderTarget.h"
#include "core/RenderTarget3D.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "math/Color.h"
#include "math/Vector4.h"
#include "math/Vector2.h"
#include "nodes/accessors/Camera.h"
#include "nodes/accessors/CubeTextureNode.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/StorageBufferNode.h"
#include "nodes/accessors/StorageTexture3DNode.h"
#include "nodes/accessors/StorageTextureNode.h"
#include "nodes/accessors/Texture3DNode.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/accessors/TextureSizeNode.h"
#include "nodes/functions/BSDF/DFGLUT.h"
#include "nodes/core/AttributeNode.h"
#include "nodes/core/IndexNode.h"
#include "nodes/core/MRTNode.h"
#include "nodes/core/PropertyNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/common/BlendMode.h"
#include "renderers/common/CubeRenderTarget.h"
#include "renderers/common/Storage3DTexture.h"
#include "renderers/common/StorageArrayTexture.h"
#include "renderers/common/StorageBufferAttribute.h"
#include "renderers/common/StorageTexture.h"
#include "renderers/vulkan/VulkanNodeRender.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"
#include "loaders/DataTextureLoader.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/MaterialLoader.h"
#include "loaders/TextureLoader.h"
#include "textures/Texture.h"
#include "textures/DataTexture.h"
#include "textures/Data3DTexture.h"
#include "textures/DataArrayTexture.h"
#include "textures/DepthTexture.h"
#include "textures/FramebufferTexture.h"
#include "utils.h"
#ifdef THREECPP_TEST_DISPLAY_ADDONS
#include "nodes/accessors/UV.h"
#include "loaders/LUTCubeLoader.h"
#include "tsl/display/ChromaticAberrationNode.h"
#include "tsl/display/DotScreenNode.h"
#include "tsl/display/Lut3DNode.h"
#include "cameras/PerspectiveCamera.h"
#include "lights/PointLight.h"
#include "lighting/ClusteredLighting.h"
#include "materials/nodes/MeshLambertNodeMaterial.h"
#include "tsl/lighting/ClusteredLightsNode.h"
#include "tsl/display/RGBShiftNode.h"
#include "tsl/display/SharpenNode.h"
#include "tsl/display/SobelOperatorNode.h"
#include "tsl/display/FilmNode.h"
#include "tsl/display/CRT.h"
#include "tsl/display/TransitionNode.h"
#include "tsl/display/MotionBlur.h"
#include "tsl/display/Shape.h"
#include "tsl/display/boxBlur.h"
#include "tsl/display/depthAwareBlend.h"
#include "tsl/display/depthAwareBlur.h"
#include "tsl/display/hashBlur.h"
#include "tsl/display/lensDirt.h"
#include "tsl/display/radialBlur.h"
#include "tsl/math/Bayer.h"
#include "tsl/utils/SpecularHelpers.h"
#endif

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
using RGB = std::array<std::uint8_t, 3>;

constexpr std::uint32_t size = 48;
constexpr RGB red{255, 0, 0};
constexpr RGB green{0, 255, 0};
constexpr RGB blue{0, 0, 255};
constexpr RGB black{0, 0, 0};
constexpr RGB yellow{255, 255, 0};
constexpr RGB magenta{255, 0, 255};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

JSValue await(const JSValue& promise) {
    auto result = JSValue::object();
    awaitNativePromise(promise, JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("value", args.at(0));
            return {};
        }, {result}), JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("error", args.at(0));
            return {};
        }, {result}));
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!result.has("value") && !result.has("error")) {
        require(std::chrono::steady_clock::now() < deadline, "Timed out waiting for the native GPU promise");
        if (hasPendingMicrotasks() && drainMicrotasks() != 0) continue;
        if (hasPendingHostTasks() && drainHostTasks() != 0) continue;
        std::this_thread::sleep_for(1ms);
    }
    const auto error = result.get("error");
    if (!error.isUndefined()) {
        throw std::runtime_error("Promise rejected: " +
            (error.isObject() ? error.get("message") : error).toString());
    }
    return result.get("value");
}

JSValue quad(const JSValue& geometry, const JSValue& fragment, double x, double z, int renderOrder) {
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", fragment);
    auto mesh = nativeMeshConstructor().construct({geometry, material});
    call(mesh.get("position"), "set", {x, 0, z});
    mesh.set("renderOrder", renderOrder);
    return mesh;
}

void expectPixel(const std::vector<std::uint8_t>& pixels, std::uint32_t x, std::uint32_t y,
                 RGB expected, const char* sample, int tolerance = 0) {
    require(pixels.size() == size * size * 4, "Unexpected readback extent");
    const auto offset = (y * size + x) * 4;
    const RGB actual{pixels[offset], pixels[offset + 1], pixels[offset + 2]};
    const auto colorString = [](RGB color) {
        return std::to_string(color[0]) + ", " + std::to_string(color[1]) + ", " + std::to_string(color[2]);
    };
    if (std::abs(int(actual[0]) - int(expected[0])) > tolerance ||
        std::abs(int(actual[1]) - int(expected[1])) > tolerance ||
        std::abs(int(actual[2]) - int(expected[2])) > tolerance) {
        throw std::runtime_error(std::string(sample) + " at (" + std::to_string(x) + ", " +
                                 std::to_string(y) + ") expected RGB " + colorString(expected) +
                                 ", got " + colorString(actual));
    }
}

void expectPixel(const std::vector<std::uint8_t>& pixels, std::uint32_t x, RGB expected, const char* sample) {
    expectPixel(pixels, x, size / 2, expected, sample);
}

void runRenderObjectFunction(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    require(!validation || renderer.vulkanBackend().getInfo().validationEnabled, "Khronos validation is inactive");
    require(renderer.getRenderObjectFunction().isNull(), "The initial render object function should be null");
    const auto scene = nativeSceneConstructor().construct();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, .8});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto left = quad(geometry, vec4.call({}, {1, 0, 0, 1}), -.5, 0, 0);
    const auto right = quad(geometry, vec4.call({}, {0, 1, 0, 1}), .5, 0, 1);
    auto replacement = nativeMeshBasicNodeMaterialConstructor().construct();
    replacement.set("fragmentNode", vec4.call({}, {0, 0, 1, 1}));
    call(scene, "add", {left, right});
    const auto nestedTarget = nativeRenderTargetConstructor().construct({size, size});
    auto trace = JSValue::object();
    trace.set("count", 0);
    const auto hook = JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        auto trace = captures[0];
        const auto count = trace.get("count").toNumber();
        trace.set("count", count + 1);
        require(receiver.strictEquals(captures[1]) && args.size() == 9, "Unexpected render object receiver or arity");
        require(args[0].strictEquals(captures[count == 0 ? 4 : 5]) && args[1].strictEquals(captures[2]) &&
                args[2].strictEquals(captures[3]) && args[3].strictEquals(args[0].get("geometry")) &&
                args[4].strictEquals(args[0].get("material")) && args[5].isNull() &&
                args[6].isObject() && args[7].isObject() && args[8].isNull(), "Unexpected render item arguments");
        if (count == 0) {
            call(receiver, "setRenderObjectFunction", {nullptr});
            call(receiver, "setRenderTarget", {captures[6]});
            call(receiver, "render", {args[1], args[2]});
            call(receiver, "setRenderTarget", {nullptr});
        } else {
            Args delegated = args;
            delegated[4] = captures[7];
            call(receiver, "renderObject", delegated);
        }
        return {};
    }, {trace, renderer.object(), scene, camera, left, right, nestedTarget, replacement});
    renderer.setRenderObjectFunction(hook);
    require(renderer.getRenderObjectFunction().strictEquals(hook), "Setter lost render object function identity");
    renderer.render(scene, camera);
    require(trace.get("count").strictEquals(2) && renderer.getRenderObjectFunction().isNull(),
            "Nested render changed the outer callback or the reset did not persist");
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, size / 4, black, "Outer callback skipped the left mesh");
    expectPixel(pixels, size * 3 / 4, blue, "Outer callback delegated with replacement material");
    for (const auto x : {size / 4, size * 3 / 4}) {
        const auto sample = await(renderer.readRenderTargetPixelsAsync(nestedTarget, x, size / 2, 1, 1));
        const auto expected = x == size / 4 ? red : green;
        for (unsigned i = 0; i < 3; ++i)
            require(sample.get(JSValue(i)).strictEquals(int(expected[i])), "Nested default drawing lost an original material");
    }

    call(scene, "remove", {left});
    auto material = right.get("material");
    material.set("transmission", 1);
    material.set("side", DoubleSide);
    material.set("forceSinglePass", false);
    trace.set("count", 0);
    renderer.setRenderObjectFunction(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto trace = captures[0];
        const auto count = trace.get("count").toNumber();
        require(count == 0 ? args[8].strictEquals("backSide") && args[4].get("side").strictEquals(BackSide) :
                             args[8].isNull() && args[4].get("side").strictEquals(FrontSide),
                "Wrong transparent pass ID or material side");
        trace.set("count", count + 1);
        return {};
    }, {trace}));
    renderer.render(scene, camera);
    require(trace.get("count").strictEquals(2) && material.get("side").strictEquals(DoubleSide),
            "A transmissive mesh requires two callback passes and restoration of its original side");
    renderer.setRenderObjectFunction(nullptr);
    call(nestedTarget, "dispose");
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
}

void runOverrideMaterial(bool validation) {
    VulkanRendererParameters parameters{size, size, validation};
    parameters.alpha = true;
    WebGPURenderer renderer(parameters);
    await(renderer.init());
    require(!validation || renderer.vulkanBackend().getInfo().validationEnabled, "Khronos validation is inactive");
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    auto shadows = renderer.object().get("shadowMap");
    shadows.set("transmitted", true);
    const auto target = nativeRenderTargetConstructor().construct({size, size});
    renderer.setRenderTarget(target);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({.26, .5});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto shift = [&](double x) {
        return call(nativePositionBinding("positionLocal"), "add", {tsl.get("vec3").call({}, {x, 0, 0})});
    };
    auto source = nativeMeshBasicNodeMaterialConstructor().construct();
    source.set("colorNode", vec4.call({}, {1, 0, 0, 1}));
    source.set("positionNode", shift(.25));
    source.set("castShadowNode", vec4.call({}, {1, 0, 1, 1}));
    source.set("castShadowPositionNode", shift(.5));
    source.set("depthNode", tsl.get("float").call({}, {.375}));
    source.set("alphaTest", .25);
    const auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
    call(bytes, "fill", {255});
    auto map = nativeDataTextureConstructor().construct({bytes, 1, 1});
    map.set("needsUpdate", true);
    source.set("alphaMap", map);
    auto exempt = nativeMeshBasicNodeMaterialConstructor().construct();
    exempt.set("colorNode", vec4.call({}, {0, 1, 0, 1}));
    exempt.set("allowOverride", false);
    auto left = nativeMeshConstructor().construct({geometry, source});
    auto right = nativeMeshConstructor().construct({geometry, exempt});
    left.get("position").set("x", -.5);
    right.get("position").set("x", .5);
    right.set("renderOrder", 1);
    call(scene, "add", {left, right});

    auto replacement = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto color = vec4.call({}, {0, 0, 1, 1}), depth = tsl.get("float").call({}, {.75}), position = shift(-.25);
    replacement.set("colorNode", color);
    replacement.set("depthNode", depth);
    replacement.set("positionNode", position);
    replacement.set("side", DoubleSide);
    replacement.set("displacementMap", map);
    replacement.set("displacementScale", 3);
    replacement.set("displacementBias", 2);
    auto events = JSValue::object();
    for (auto mesh : {left, right}) {
        for (const auto* method : {"onBeforeRender", "onAfterRender"}) {
            const bool after = std::string_view(method) == "onAfterRender";
            mesh.set(method, JSValue::function(+[](const JSValue& mesh, const Args& args, const Args& c) -> JSValue {
                const auto scene = args.at(1), material = args.at(4);
                const bool applied = mesh.get("material").get("allowOverride").strictEquals(true) &&
                                     scene.get("overrideMaterial").strictEquals(c[3]);
                const auto expected = applied && c[4].toBoolean() ? c[3] : mesh.get("material");
                require(args.size() == 6 && args[0].get("_currentSourceMaterial").isNull() &&
                        scene.strictEquals(c[0]) && args[2].strictEquals(c[1]) && args[3].strictEquals(c[2]) &&
                        material.strictEquals(expected) && args[5].isNull(), "Wrong scene override callback context");
                if (material.strictEquals(c[3])) {
                    require(material.get("colorNode").strictEquals(c[5]) && material.get("depthNode").strictEquals(c[6]) &&
                            material.get("positionNode").strictEquals(c[7]) && material.get("side").strictEquals(DoubleSide) &&
                            material.get("displacementMap").strictEquals(c[8]) && material.get("displacementScale").strictEquals(3) &&
                            material.get("displacementBias").strictEquals(2) && material.get("alphaMap").strictEquals(c[8]) &&
                            material.get("alphaTest").strictEquals(.25), "Wrong override material after drawing");
                }
                auto events = c[9];
                events.set("order", events.get("order").toString() + (mesh.strictEquals(c[10]) ? "L" : "R") +
                                    (c[4].toBoolean() ? "a" : "b"));
                return {};
            }, {scene, camera, geometry, replacement, after, color, depth, position, map, events, left}));
        }
    }

    // Samples from override-material-pixels.html, in order from the unused override position to the exempt mesh.
    struct Case { const char* name; bool shadowPass; int type; bool explicitSide; bool clear; std::array<RGB, 5> expected; };
    const Case cases[] = {
        {"regular", false, PCFShadowMap, false, false, {black, black, blue, black, green}},
        {"PCF", true, PCFShadowMap, false, false, {black, black, black, black, green}},
        {"VSM", true, VSMShadowMap, false, false, {black, black, black, magenta, green}},
        {"explicit front", true, PCFShadowMap, true, false, {black, black, black, magenta, green}},
        {"clear", false, PCFShadowMap, false, true, {black, black, red, black, green}}
    };
    constexpr std::array xs{6, 12, 18, 24, 36};
    for (const auto& test : cases) {
        events.set("order", "");
        scene.set("overrideMaterial", test.clear ? JSValue(nullptr) : replacement);
        replacement.set("isShadowPassMaterial", test.shadowPass);
        replacement.set("needsUpdate", true);
        source.set("shadowSide", test.explicitSide ? JSValue(FrontSide) : JSValue(nullptr));
        shadows.set("type", test.type);
        renderer.render(scene, camera);
        require(events.get("order").strictEquals("LbLaRbRa"), "Unexpected override material callback order");
        for (std::size_t i = 0; i < xs.size(); ++i) {
            const auto rgba = await(renderer.readRenderTargetPixelsAsync(target, xs[i], 24, 1, 1));
            for (int channel = 0; channel < 4; ++channel) {
                const int expected = channel == 3 ? (test.expected[i] == black ? 0 : 255) : test.expected[i][channel];
                const auto actual = rgba.get(JSValue(channel)).toNumber();
                if (actual != expected) {
                    throw std::runtime_error(std::string("Scene override ") + test.name + " at x=" +
                        std::to_string(xs[i]) + ", channel " + std::to_string(channel) + " expected " +
                        std::to_string(expected) + ", got " + std::to_string(actual));
                }
            }
        }
    }
    renderer.setRenderTarget(nullptr);
    for (auto resource : {geometry, source, exempt, replacement, map, target}) call(resource, "dispose");
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
}

void runCustomSort(WebGPURenderer& renderer, const JSValue& camera) {
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 1});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto first = vec4.call({}, {1, 0, 0, 1});
    const auto second = vec4.call({}, {0, 1, 0, 1});
    for (const bool transparent : {false, true}) {
        for (const int order : {0, 1}) {
            const auto mesh = quad(geometry, order ? second : first, transparent ? .6 : -.4, 0, order);
            auto material = mesh.get("material");
            material.set("depthTest", false);
            material.set("depthWrite", false);
            material.set("transparent", transparent);
            call(scene, "add", {mesh});
        }
    }
    const auto descending = JSValue::function(+[](const JSValue&, const Args& items, const Args&) -> JSValue {
        return items.at(1).get("renderOrder").toNumber() - items.at(0).get("renderOrder").toNumber();
    });
    const auto expectOrder = [&](RGB opaque, RGB transparent) {
        renderer.render(scene, camera);
        const auto pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, size / 4, opaque, "Opaque mesh drawn last");
        expectPixel(pixels, size * 3 / 4, transparent, "Transparent mesh drawn last");
    };
    renderer.setOpaqueSort(descending);
    expectOrder(red, green);
    renderer.setOpaqueSort(nullptr);
    renderer.setTransparentSort(descending);
    expectOrder(green, red);
    renderer.setTransparentSort(nullptr);
    expectOrder(green, green);
}

void runBasicMaterial(WebGPURenderer& renderer, const JSValue& camera) {
    const auto material = nativeMeshBasicMaterialConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 1});
    const auto mesh = nativeMeshConstructor().construct({geometry, material});
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    call(material.get("color"), "setRGB", {1, 0, 0});
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, red, "MeshBasicMaterial");
    call(material.get("color"), "setRGB", {0, 1, 0});
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, green, "Updated MeshBasicMaterial");
}

void runPositionNode(WebGPURenderer& renderer, const JSValue& camera) {
    const auto scene = nativeSceneConstructor().construct();
    const auto tsl = nativeTSLBase();
    const auto geometry = nativePlaneGeometryConstructor().construct({.4, .8});
    const auto fragment = tsl.get("vec4").call({}, {0, 0, 1, 1});
    const auto mesh = quad(geometry, fragment, .1, 0, 0);
    auto translation = nativeUniformFactory().call({}, {-.45, "float"});
    const auto offset = tsl.get("vec3").call({}, {translation, 0, 0});
    auto material = mesh.get("material");
    material.set("positionNode", call(nativePositionBinding("positionLocal"), "add", {offset}));
    call(scene, "add", {mesh});

    renderer.render(scene, camera);
    auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, blue, "positionNode shifted the mesh left");
    expectPixel(pixels, 24, black, "Original mesh center after the left shift");
    expectPixel(pixels, 34, black, "Right sample before the uniform changed");

    translation.set("value", .45);
    renderer.render(scene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, black, "Left sample after the uniform changed");
    expectPixel(pixels, 34, blue, "positionNode used the updated uniform");
}

void runSharedVertexAttributes(WebGPURenderer& renderer, const JSValue& camera) {
    const auto tsl = nativeTSLBase();
    const auto attribute = nativeAttributeNodeBinding("attribute").call({}, {"level"});
    const auto value = tsl.get("float").call({}, {attribute});
    const auto fragment = tsl.get("vec4").call({}, {value, call(value, "oneMinus"), 0, 1});
    for (const bool interleaved : {false, true}) {
        auto values = nativeGlobalBinding("Float32Array").construct({interleaved ? 8 : 4});
        call(values, "fill", {1});
        const auto buffer = interleaved ? InterleavedBuffer::constructor().construct({values, 2}) :
            nativeFloat32BufferAttributeConstructor().construct({values, 1});
        const auto scene = nativeSceneConstructor().construct();
        const auto makeMesh = [&](int offset) {
            const auto geometry = nativePlaneGeometryConstructor().construct({.8, .8});
            const auto view = interleaved ? InterleavedBufferAttribute::constructor().construct({buffer, 1, offset}) : buffer;
            call(geometry, "setAttribute", {"level", view});
            return quad(geometry, fragment, offset == 0 ? -.5 : .5, 0, offset);
        };
        const auto left = makeMesh(0);
        auto right = makeMesh(1);
        call(scene, "add", {left, right});
        renderer.render(scene, camera);
        auto pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, 12, red, "Initial shared vertex attribute on the first draw");
        expectPixel(pixels, 36, red, "Initial shared vertex attribute on the second draw");

        auto state = JSValue::object();
        state.set("armed", true);
        right.set("onBeforeRender", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                auto state = captures[1];
                if (!state.get("armed").toBoolean()) return {};
                state.set("armed", false);
                auto buffer = captures[0];
                auto values = buffer.get("array");
                call(values, "fill", {0});
                call(buffer, "addUpdateRange", {0, values.get("length")});
                buffer.set("needsUpdate", true);
                return {};
            }, {buffer, state}));
        renderer.render(scene, camera);
        pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, 12, red, "The first draw keeps its shared vertex data for this render call");
        expectPixel(pixels, 36, red, interleaved ? "A second interleaved view keeps the same GPU data" :
                    "The second draw keeps the shared vertex data after its callback updated the CPU data");
        require(buffer.get("version").strictEquals(1) && buffer.get("updateRanges").length() == 1,
                "The second draw leaves the new vertex version and its pending update range for the next render call");

        renderer.render(scene, camera);
        pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, 12, green, "The next render call uploads the new vertex data for the first draw");
        expectPixel(pixels, 36, green, "The next render call reuses the new vertex data for the second draw");
        require(buffer.get("updateRanges").length() == 0, "Uploading the pending vertex data clears its update range");
    }
}

void runNestedSharedVertexAttribute(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    auto runtime = renderer.object();
    runtime.set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    const auto stats = runtime.get("info").get("render");
    const auto node = nativeAttributeNodeBinding("attribute").call({}, {"color", "vec3"});
    const auto fragment = nativeTSLBase().get("vec4").call({}, {node, 1});
    const auto sample = [&](const JSValue& target, int x) {
        const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, x, 8, 1, 1));
        require(pixel.get("length").strictEquals(4) && pixel.get("3").strictEquals(255), "Invalid probe pixel");
        return RGB{std::uint8_t(pixel.get("0").toNumber()), std::uint8_t(pixel.get("1").toNumber()), std::uint8_t(pixel.get("2").toNumber())};
    };
    const auto describe = [](const RGB& color) {
        return std::to_string(color[0]) + "," + std::to_string(color[1]) + "," + std::to_string(color[2]);
    };
    bool parity = true;
    for (const bool interleaved : {false, true}) {
        const auto outerTarget = nativeRenderTargetConstructor().construct({32, 16});
        const auto innerTarget = nativeRenderTargetConstructor().construct({32, 16});
        const auto outer = nativeSceneConstructor().construct();
        const auto inner = nativeSceneConstructor().construct();
        const auto state = JSValue::object();
        auto init = nativeGlobalBinding("Float32Array").construct({interleaved ? 24 : 12});
        for (std::size_t i = 0; i < init.get("length").toNumber(); i += 3) init.set(i, 1);
        auto source = interleaved ? InterleavedBuffer::constructor().construct({init, 6}) :
            nativeFloat32BufferAttributeConstructor().construct({init, 3});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", fragment);
        material.set("blending", NoBlending);
        const auto makeDraw = [&](const JSValue& scene, double x, int order, int offset) {
            const auto geometry = nativePlaneGeometryConstructor().construct({.52, 1.5});
            const auto view = interleaved ? InterleavedBufferAttribute::constructor().construct({source, 3, offset}) : source;
            call(geometry, "setAttribute", {"color", view});
            auto object = nativeMeshConstructor().construct({geometry, material});
            call(object.get("position"), "set", {x, 0, 0});
            object.set("renderOrder", order);
            call(scene, "add", {object});
            return object;
        };
        makeDraw(outer, .65, 3, 3);
        auto trigger = makeDraw(outer, 0, 2, 3);
        auto queued = makeDraw(outer, -.65, 1, 0);
        auto nested = makeDraw(inner, 0, 1, 3);
        renderer.setRenderTarget(outerTarget);
        renderer.render(outer, camera);
        for (int x : {5, 16, 26}) require(sample(outerTarget, x) == red, "Seed draws should use red");

        const auto mutate = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto source = captures.at(0);
            auto values = source.get("array");
            const auto length = values.get("length").toNumber();
            const auto channel = std::size_t(args.at(0).toNumber());
            for (std::size_t i = 0; i < length; ++i) values.set(i, i % 3 == channel ? 1 : 0);
            call(source, "addUpdateRange", {0, length});
            source.set("needsUpdate", true);
            return {};
        }, {source});
        queued.set("onAfterRender", JSValue::function(+[](const JSValue&, const Args&, const Args& capture) -> JSValue {
            auto state = capture.at(0);
            state.set("queuedCalls", capture.at(1).get("calls"));
            return {};
        }, {state, stats}));
        nested.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args&, const Args& capture) -> JSValue {
            auto state = capture.at(0);
            state.set("nestedCalls", capture.at(1).get("calls"));
            capture.at(2).call({}, {1});
            return {};
        }, {state, stats, mutate}));
        trigger.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args&, const Args& capture) -> JSValue {
            const auto backend = capture.at(0);
            call(backend, "setRenderTarget", {capture.at(1)});
            call(backend, "render", {capture.at(2), capture.at(3)});
            call(backend, "setRenderTarget", {capture.at(4)});
            require(capture.at(5).get("updateRanges").length() == 0, "Nested upload should clear the green range");
            capture.at(6).call({}, {2});
            return {};
        }, {runtime, innerTarget, inner, camera, outerTarget, source, mutate}));
        const auto callsBefore = stats.get("calls").toNumber();
        renderer.render(outer, camera);
        const auto queuedPixel = sample(outerTarget, 5);
        const auto triggerPixel = sample(outerTarget, 16);
        const auto laterPixel = sample(outerTarget, 26);
        const auto nestedPixel = sample(innerTarget, 16);
        const auto pendingAfterNested = source.get("updateRanges").length();
        std::cout << (interleaved ? "interleaved" : "plain") << ": queued=" << describe(queuedPixel) << " trigger=" << describe(triggerPixel)
                  << " later=" << describe(laterPixel) << " nested=" << describe(nestedPixel)
                  << " pending=" << pendingAfterNested << " calls=" << state.get("queuedCalls").toString() << "/" << state.get("nestedCalls").toString() << '\n';
        require(state.get("queuedCalls").strictEquals(callsBefore + 1) && state.get("nestedCalls").strictEquals(callsBefore + 2)
            && stats.get("calls").strictEquals(callsBefore + 2) && pendingAfterNested == 1,
            "The nested render advances the counter and the outer continuation retains the blue update");
        trigger.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; }));
        renderer.render(outer, camera);
        for (int x : {5, 16, 26}) require(sample(outerTarget, x) == blue, "The next render uploads blue");
        require(source.get("updateRanges").length() == 0, "The blue upload clears the range");
        parity = parity && queuedPixel == green && triggerPixel == green && laterPixel == green && nestedPixel == green;
    }
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
    require(parity, "Outer draws recorded before the nested write must also read the updated data");
}

void runVertexAttributeTypeChange(WebGPURenderer& renderer, const JSValue& camera) {
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 1});
    const auto setAttribute = [&](const JSValue& attributeCtor, int value) {
        auto values = JSValue::array();
        for (std::size_t i = 0; i < 4; ++i) values.set(i, value);
        call(geometry, "setAttribute", {"level", attributeCtor.construct({values, 1})});
    };
    setAttribute(nativeFloat32BufferAttributeConstructor(), 1);

    const auto tsl = nativeTSLBase();
    const auto attribute = nativeAttributeNodeBinding("attribute").call({}, {"level"});
    const auto value = tsl.get("float").call({}, {attribute});
    const auto scene = nativeSceneConstructor().construct();
    const auto fragment = tsl.get("vec4").call({}, {value, call(value, "oneMinus"), 0, 1});
    const auto mesh = quad(geometry, fragment, .1, 0, 0);
    call(scene, "add", {mesh});
    auto debug = renderer.object().get("debug");
    const auto previousCallback = debug.get("onNodeBuilderCreated");
    const auto builds = JSValue::array();
    debug.set("onNodeBuilderCreated", JSValue::function(
        +[](const JSValue&, const Args& arguments, const Args& captures) -> JSValue {
            if (arguments.size() > 1 && arguments[1].sameValue(captures[0])) {
                auto builds = captures[1];
                builds.set(builds.length(), true);
            }
            return {};
        }, {mesh, builds}));
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, red, "Float vertex attribute");
    require(builds.length() == 1, "The float vertex input did not build its shader");

    setAttribute(nativeUint32BufferAttributeConstructor(), 0);
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, green, "Unsigned replacement vertex attribute");
    require(builds.length() == 2, "Changing the vertex input from float to unsigned reused the float shader");
    debug.set("onNodeBuilderCreated", previousCallback);
}

void runArrayCamera(WebGPURenderer& renderer, const JSValue& singleCamera) {
    auto left = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    auto right = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    left.set("viewport", nativeVector4Constructor().construct({0, 2, 22, 26}));
    right.set("viewport", nativeVector4Constructor().construct({26, 13, 20, 30}));
    call(left.get("position"), "set", {0, 0, 3});
    call(right.get("position"), "set", {.5, 0, 3});
    call(left, "updateMatrixWorld");
    call(right, "updateMatrixWorld");
    call(right.get("layers"), "enable", {1});
    auto cameras = JSValue::array();
    call(cameras, "push", {left, right});
    const auto camera = nativeArrayCameraConstructor().construct({cameras});
    call(camera.get("layers"), "enable", {1});
    call(camera.get("position"), "set", {10, 0, 3});

    const auto tsl = nativeTSLBase();
    const auto index = tsl.get("float").call({}, {nativeCameraBinding("cameraIndex")});
    const auto viewportX = nativeCameraBinding("cameraViewport").get("x");
    const auto positionX = nativeCameraBinding("cameraPosition").get("x");
    const auto color = tsl.get("vec4").call({}, {
        call(index, "oneMinus"), call(viewportX, "div", {26}), call(positionX, "mul", {2}), 1});
    const auto geometry = nativePlaneGeometryConstructor().construct({.45, .4});
    auto mesh = quad(geometry, color, 0, 0, 0);
    const auto secondMesh = quad(geometry, color, 0, 0, 1);
    secondMesh.get("position").set("y", -.6);
    const auto greenNode = tsl.get("vec4").call({}, {0, 1, 0, 1});
    const auto mask = quad(geometry, greenNode, .5, 0, 1);
    mask.get("position").set("y", .6);
    call(mask.get("layers"), "set", {1});
    auto culled = quad(geometry, greenNode, 30, 0, 0);
    culled.set("onBeforeRender", JSValue::function(
        +[](const JSValue&, const Args&, const Args&) -> JSValue {
            throw std::runtime_error("A mesh outside both subcamera frustums reached onBeforeRender");
        }));
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh, secondMesh, mask, culled});

    auto calls = JSValue::object();
    for (const auto* name : {"onBeforeRender", "onAfterRender"}) {
        calls.set(name, 0);
        mesh.set(name, JSValue::function(
            +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                require(args[2].strictEquals(captures[0]), "ArrayCamera callback used a subcamera");
                auto calls = captures[1];
                calls.set(captures[2], calls.get(captures[2]).toNumber() + 1);
                return {};
            }, {camera, calls, name}));
    }

    const auto stats = renderer.object().get("info").get("render");
    const auto drawCalls = stats.get("drawCalls").toNumber();
    renderer.render(scene, camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 11, 15, red, "Left ArrayCamera viewport and camera index");
    expectPixel(pixels, 31, 28, {0, 255, 255}, "Right ArrayCamera matrices and uniforms");
    expectPixel(pixels, 31, 37, {0, 255, 255}, "Rebuilt program keeps right cameraPosition");
    expectPixel(pixels, 36, 28, black, "Right subcamera view shifted the common mesh left");
    expectPixel(pixels, 36, 19, green, "Layer 1 only in the right subcamera");
    expectPixel(pixels, 17, 7, black, "Layer 1 absent in the left subcamera");
    require(stats.get("drawCalls").toNumber() - drawCalls == 5, "ArrayCamera draw count should count each view");
    require(calls.get("onBeforeRender").strictEquals(1) && calls.get("onAfterRender").strictEquals(1),
            "ArrayCamera should call each object callback once");

    // Reuse the material and views after changing a matrix and camera position.
    right.get("position").set("x", 0);
    call(right, "updateMatrixWorld");
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 36, 28, green, "Updated right ArrayCamera view and position");

    const auto next = nativeSceneConstructor().construct();
    call(next, "add", {quad(nativePlaneGeometryConstructor().construct({3, 3}), greenNode, 0, 0, 0)});
    renderer.render(next, singleCamera);
    expectPixel(renderer.vulkanBackend().readPixels(), 47, 0, green, "ArrayCamera viewport restored after render");
}

void setTexel(JSValue bytes, std::size_t index, RGB rgb) {
    for (std::size_t channel = 0; channel < rgb.size(); ++channel) {
        bytes.set(JSValue(index * 4 + channel), rgb[channel]);
    }
    bytes.set(JSValue(index * 4 + 3), 255);
}

JSValue textureScene(const JSValue& material) {
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto mesh = nativeMeshConstructor().construct({geometry, material});
    call(mesh.get("position"), "set", {.1, 0, 0});
    call(scene, "add", {mesh});
    return scene;
}

#ifdef THREECPP_TEST_DISPLAY_ADDONS
template<class Render>
void checkBayerPixels(const Render& render) {
    const auto vec3 = nativeTSLBaseBinding("vec3"), vec4 = nativeTSLBaseBinding("vec4");
    const auto color = vec3.call({}, {.25, .5, .75});
    const auto dither = nativeBayerBinding("bayerDither");
    for (const int steps : {32, 4}) {
        const auto result = steps == 32 ? dither.call({}, {color}) : dither.call({}, {color, steps});
        const auto pixels = render(vec4.call({}, {result, 1}));
        for (unsigned y = 0; y < size; ++y) {
            for (unsigned x = 0; x < size; ++x) {
                // Bayer.js uses a four-by-four screen-space pattern before quantization.
                const unsigned cell = 17 * ((x % 4) + 1) * ((y % 4) + 1) % 16;
                const double offset = (cell / 16.0 - .5) / steps;
                const auto channel = [&](double base) {
                    return static_cast<std::uint8_t>(std::lround((base + offset) * 255));
                };
                expectPixel(pixels, x, y, {channel(.25), channel(.5), channel(.75)}, "Bayer dither RGB", 1);
            }
        }
    }

    // Both coordinates exceed the 256 x 256 embedded image. Only the addon's
    // 16-texel wrap can retrieve the intended tile, even on a robust GPU.
    const auto coords = call(nativeScreenNodeBinding("screenCoordinate"), "add",
        {nativeTSLBaseBinding("vec2").call({}, {261, 519})});
    const auto pixels = render(nativeBayerBinding("bayer16").call({}, {coords}));
    for (unsigned y = 0; y < size; ++y) {
        for (unsigned x = 0; x < size; ++x) {
            const unsigned column = (x + 261) % 16, row = 15 - ((y + 519) % 16);
            // Each level of the pinned PNG's Bayer matrix has quadrant ranks
            // [0,2;3,1]. ImageBitmapLoader flips its scanlines before upload.
            constexpr unsigned quadrant[2][2] = {{0, 2}, {3, 1}};
            std::uint8_t rank = 0;
            for (unsigned bit = 0; bit < 4; ++bit) {
                rank = static_cast<std::uint8_t>(4 * rank + quadrant[(row >> bit) & 1][(column >> bit) & 1]);
            }
            expectPixel(pixels, x, y, {rank, rank, rank}, "Bayer16 wrapped texel");
        }
    }
}

void runClusteredLights(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    await(renderer.init());
    require(!validation || renderer.vulkanBackend().getInfo().validationEnabled,
            "Khronos validation layer was not enabled");
    renderer.setSize(size, size);
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    renderer.vulkanBackend().srgbOutput = false;
    const auto camera = nativePerspectiveCameraConstructor().construct({90, 1, 1, 9});
    call(camera, "updateMatrixWorld");
    const auto node = nativeClusteredLightsNodeConstructor().construct({8, 24, 2, 1});
    auto lights = JSValue::array();
    for (auto position : std::array<std::array<int, 3>, 4>{{
             {-1, 1, -2}, {1, -1, -2}, {-1, 1, -2}, {-3, -3, -6}}}) {
        const auto light = nativePointLightConstructor().construct({0xffffff, 1, .15});
        call(light.get("position"), "set", {position[0], position[1], position[2]});
        call(light, "updateMatrixWorld");
        call(lights, "push", {light});
    }
    auto frame = JSValue::object();
    frame.set("camera", camera);
    frame.set("renderer", renderer.object());
    call(node, "setLights", {lights});
    call(node, "updateBefore", {frame});
    const auto storage = node.get("_lightIndexes").get("value");
    const auto read = [&] {
        return nativeGlobalBinding("Int32Array").construct({await(renderer.getArrayBufferAsync(storage))});
    };
    const auto words = read();
    require(words.get("length").strictEquals(32), "Eight clusters must each store one ivec4");
    // One-based indices refer to lights sorted by increasing view-space z. Of
    // the two lights in the first cluster only the first fits its one slot.
    const std::array<int, 8> expected{2, 0, 0, 3, 0, 0, 1, 0};
    for (unsigned i = 0; i < 32; ++i) {
        const int expectedIndex = i % 4 == 0 ? expected[i / 4] : 0;
        const auto actualIndex = words.get(JSValue(i));
        if (!actualIndex.strictEquals(expectedIndex))
            throw std::runtime_error("Cluster " + std::to_string(i / 4) + ", slot " + std::to_string(i % 4) +
                                     " expected light index " + std::to_string(expectedIndex) + ", got " + actualIndex.toString());
    }

    // Red and green inspect fixed near and far slices. Blue uses the
    // fragment's own depth (-2), selecting the first slice.
    const auto count = [&](int slice) {
        return call(node, "getClusterLightCount", {nativeTSLBaseBinding("int").call({}, {slice})});
    };
    const auto fragment = nativeTSLBaseBinding("vec4").call({}, {count(0), count(1), count(-1), 1});
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {quad(nativePlaneGeometryConstructor().construct({4.1, 4.1}), fragment, 0, -2, 0)});
    renderer.render(scene, camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 12, magenta, "Near light in the top left tile");
    expectPixel(pixels, 36, 12, black, "Empty top right tile");
    expectPixel(pixels, 12, 36, green, "Far light in the bottom left tile");
    expectPixel(pixels, 36, 36, magenta, "Near light in the bottom right tile");

    call(node, "setLights", {JSValue::array()});
    call(node, "updateBefore", {frame});
    const auto cleared = read();
    for (unsigned i = 0; i < 32; ++i)
        require(cleared.get(JSValue(i)).strictEquals(0), "Removed lights left stale cluster indices");
    call(node, "dispose");

    ClusteredLighting manager(8, 24, 2, 4);
    renderer.lighting = manager;
    const auto litScene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({4.1, 4.1});
    const auto surface = nativeMeshConstructor().construct({geometry, nativeMeshLambertNodeMaterialConstructor().construct()});
    call(surface.get("position"), "set", {0, 0, -2});
    auto light = nativePointLightConstructor().construct({0xff0000, std::numbers::pi / 2, 0, 0});
    call(light.get("position"), "set", {0, 0, -1});
    call(litScene, "add", {surface, light});
    const auto sceneNode = manager.getNode(litScene);
    const auto previousLights = call(sceneNode, "getLights");
    renderer.render(litScene, camera);
    // White Lambert with no attenuation: (pi/2)/pi times the normal-light cosine.
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {127, 0, 0}, "Clustered point light on a Lambert surface", 1);
    require(call(sceneNode, "getLights").sameValue(previousLights), "Renderer failed to restore the scene light selection");
    light.set("distance", .5);
    renderer.render(litScene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, black, "Clustered point light outside its radius");
    call(litScene, "remove", {light});
    renderer.render(litScene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, black, "Lambert surface after removing its light");
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
}

void runSpecularHelpers(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    backend.srgbOutput = false;
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {.1, 0, 3});
    const auto vec2 = nativeTSLBaseBinding("vec2"), vec3 = nativeTSLBaseBinding("vec3");
    const auto vec4 = nativeTSLBaseBinding("vec4"), scalar = nativeTSLBaseBinding("float");
    const auto unitRGB = [](const JSValue& direction) { return call(call(direction, "mul", {.5}), "add", {.5}); };
    const auto check = [&](const JSValue& rgb, RGB expected, const char* label) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {rgb, 1}));
        renderer.render(textureScene(material), camera);
        expectPixel(backend.readPixels(), 24, 24, expected, label, 1);
    };
    // RGBA8 readbacks from the fixed three.js WebGPURenderer in specular-helpers-pixels.html.
    struct Sample {
        double viewX, viewY, roughness, metalness, u, v;
        RGB direction, weight, terms, f0;
    };
    for (const Sample& s : {
            Sample{.6, .8, .65, .8, .125, .625, {33,93,205}, {22,57,83}, {73,163,108}, {33,114,175}},
            Sample{-.8, .6, .37, 0, .75, .25, {227,165,198}, {16,16,16}, {207,122,35}, {10,10,10}}}) {
        const auto sample = nativeSpecularHelpersBinding("ggxReflectionSample").call({}, {
            vec3.call({}, {0, .8, .6}), vec3.call({}, {s.viewX, s.viewY, 0}),
            scalar.call({}, {s.roughness}), scalar.call({}, {s.metalness}),
            vec3.call({}, {.15, .55, .85}), vec4.call({}, {s.u, s.v, 0, 0})});
        const auto member = [&](const char* name) { return call(sample, "get", {name}); };
        check(unitRGB(member("reflectDir")), s.direction, "GGX reflected direction");
        check(member("sampleWeight"), s.weight, "GGX sample weight");
        const auto pdf = member("pdf");
        check(vec3.call({}, {call(pdf, "div", {call(pdf, "add", {1})}), member("NdotV"), member("alpha")}),
              s.terms, "GGX direction PDF, view cosine and roughness");
        check(member("f0"), s.f0, "GGX Fresnel reflectance");
    }
    const auto direction = nativeSpecularHelpersBinding("equirectUvToDir").call({}, {vec2.call({}, {.625, .75})});
    check(unitRGB(direction), {191,218,191}, "Environment direction");
    check(vec3.call({}, {nativeSpecularHelpersBinding("equirectDirPdf").call({}, {direction}),
                         nativeSpecularHelpersBinding("misPowerHeuristic").call({}, {.25, .75}),
                         nativeSpecularHelpersBinding("getSpecularDominantFactor").call({}, {.35, .8})}),
          {18,25,161}, "Environment PDF, MIS weight and dominant factor");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runDepthAwareBlur(bool validation) {
    const std::array<std::array<unsigned, 2>, 5> points{{{3,3}, {15,21}, {21,21}, {27,21}, {39,39}}};
    // depth-aware-blur-pixels.html reads the same channels on the fixed three.js WebGPU backend.
    const std::array<std::array<RGB, 5>, 5> reference{{
        {{{50,50,39}, {62,68,75}, {57,91,45}, {174,137,171}, {168,168,152}}},
        {{{50,50,39}, {64,68,75}, {75,91,45}, {155,137,170}, {168,168,152}}},
        {{{50,50,39}, {65,68,75}, {80,91,45}, {149,137,170}, {168,168,152}}},
        {{{50,50,39}, {62,68,75}, {57,91,45}, {174,137,172}, {168,168,152}}},
        {{{50,50,39}, {62,68,75}, {62,91,45}, {169,137,170}, {168,168,152}}}
    }};
    std::size_t referenceRow = 0;
    for (const bool logarithmic : {false, true}) {
        WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
        renderer.object().set("logarithmicDepthBuffer", logarithmic);
        await(renderer.init());
        auto& backend = renderer.vulkanBackend();
        require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");
        renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
        backend.srgbOutput = false;
        const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
        call(camera.get("position"), "set", {0, 0, 3});
        auto depthCamera = nativePerspectiveCameraConstructor().construct({60, 1, .5, 12});
        const auto makeMap = [](const auto& redValue) {
            auto bytes = nativeGlobalBinding("Uint8Array").construct({8 * 8 * 4});
            for (unsigned i = 0; i < 64; ++i)
                setTexel(bytes, i, {static_cast<std::uint8_t>(redValue(i % 8, i / 8)), 255, 17});
            auto image = nativeDataTextureConstructor().construct({bytes, 8, 8});
            image.set("minFilter", NearestFilter);
            image.set("magFilter", NearestFilter);
            image.set("needsUpdate", true);
            return nativeTextureNodeBinding("texture").call({}, {image});
        };
        const auto input = makeMap([](unsigned x, unsigned y) { return (x < 4 ? 15 : 125) + x % 3 * 15 + y % 3 * 30; });
        const auto depth = makeMap([](unsigned x, unsigned y) { return (x < 4 ? 72 : 206) + (y < 4 ? 0 : 20); });
        const auto blur = nativeDepthAwareBlurBinding("depthAwareBlur");
        const auto vec2 = nativeTSLBaseBinding("vec2"), scalar = nativeTSLBaseBinding("float");
        const auto horizontal = vec2.call({}, {.125, 0}), vertical = vec2.call({}, {0, .125});
        const auto vec4 = nativeTSLBaseBinding("vec4");
        const auto fragment = [&](const JSValue& depthInput) {
            return vec4.call({}, {blur.call({}, {input, depthInput, horizontal, depthCamera}),
                blur.call({}, {input, depthInput, horizontal, depthCamera, 0}),
                blur.call({}, {input, depthInput, vertical, depthCamera, scalar.call({}, {.5}), scalar.call({}, {2})}), 1});
        };
        const auto scene = nativeSceneConstructor().construct();
        const auto mesh = quad(nativePlaneGeometryConstructor().construct({2, 2}), fragment(depth), 0, 0, 0);
        call(scene, "add", {mesh});
        const auto sample = [&] {
            renderer.render(scene, camera);
            const auto pixels = backend.readPixels();
            for (std::size_t i = 0; i < points.size(); ++i)
                expectPixel(pixels, points[i][0], points[i][1], reference[referenceRow][i], "Depth-aware blur", 1);
            ++referenceRow;
        };
        sample();
        depthCamera.set("near", .08);
        depthCamera.set("far", 2);
        sample();
        if (!logarithmic) {
            auto depthImage = nativeDepthTextureConstructor().construct({8, 8, FloatType});
            auto options = JSValue::object();
            options.set("depthTexture", depthImage);
            const auto depthTarget = nativeRenderTargetConstructor().construct({8, 8, options});
            const auto depthScene = nativeSceneConstructor().construct();
            const auto plane = nativePlaneGeometryConstructor().construct({1, 2});
            const auto white = vec4.call({}, {1, 1, 1, 1});
            call(depthScene, "add", {quad(plane, white, -.5, 1.9, 0), quad(plane, white, .5, -5, 0)});
            renderer.setRenderTarget(depthTarget);
            renderer.render(depthScene, camera);
            renderer.setRenderTarget(nullptr);
            auto material = mesh.get("material");
            material.set("fragmentNode", fragment(nativeTextureNodeBinding("texture").call({}, {depthImage})));
            material.set("needsUpdate", true);
            sample();
        }
        for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
    }
}

void runDisplayAddons(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    backend.srgbOutput = false;
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {.1, 0, 3});
    const auto render = [&](const JSValue& fragment) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", fragment);
        renderer.render(textureScene(material), camera);
        return backend.readPixels();
    };
    checkBayerPixels(render);
    const auto texture = [&](unsigned width, unsigned height, const std::vector<RGB>& colors,
                             const std::vector<std::uint8_t>& alpha = {}) {
        require(colors.size() == width * height, "Invalid display texture fixture");
        require(alpha.empty() || alpha.size() == colors.size(), "Invalid display texture alpha fixture");
        auto bytes = nativeGlobalBinding("Uint8Array").construct({colors.size() * 4});
        for (std::size_t i = 0; i < colors.size(); ++i) setTexel(bytes, i, colors[i]);
        for (std::size_t i = 0; i < alpha.size(); ++i) bytes.set(JSValue(i * 4 + 3), alpha[i]);
        auto map = nativeDataTextureConstructor().construct({bytes, width, height});
        map.set("minFilter", NearestFilter);
        map.set("magFilter", NearestFilter);
        map.set("needsUpdate", true);
        return nativeTextureNodeBinding("texture").call({}, {map});
    };

    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto vec4 = nativeTSLBaseBinding("vec4");
    {
        auto depthImage = nativeDepthTextureConstructor().construct({8, 8, FloatType});
        auto options = JSValue::object();
        options.set("depthTexture", depthImage);
        const auto depthScene = nativeSceneConstructor().construct();
        const auto plane = nativePlaneGeometryConstructor().construct({1, 2});
        // The camera and full-screen mesh are both translated by 0.1 in this fixture.
        call(depthScene, "add", {quad(plane, vec4.call({}, {1, 1, 1, 1}), -.4, 1.9, 0),
                                 quad(plane, vec4.call({}, {1, 1, 1, 1}), .6, -5, 0)});
        const auto target = nativeRenderTargetConstructor().construct({8, 8, options});
        renderer.setRenderTarget(target);
        renderer.render(depthScene, camera);
        renderer.setRenderTarget(nullptr);
        const auto depth = nativeTextureNodeBinding("texture").call({}, {depthImage});
        const auto depthCamera = nativePerspectiveCameraConstructor().construct({60, 1, .1, 10});
        const auto base = texture(8, 8, std::vector<RGB>(64, {20,60,100}), std::vector<std::uint8_t>(64, 80));
        std::vector<RGB> effectPixels;
        for (int i = 0; i < 64; ++i) effectPixels.push_back({static_cast<std::uint8_t>(32 * (i % 8)), 0, 0});
        const auto effect = texture(8, 8, effectPixels);
        auto custom = JSValue::object();
        custom.set("edgeRadius", 0);
        custom.set("edgeStrength", 4);
        custom.set("blendColor", vec3.call({}, {.2, .7, .4}));
        // depth-aware-blend-pixels.html covers samples on both sides of the depth step.
        const std::array<unsigned, 5> xs{6,17,23,26,40};
        const std::array<RGB, 5> defaults{{{49,84,102},{79,109,124},{49,84,102},{197,207,212},{197,207,212}}};
        const std::array<RGB, 5> zeroRadius{{{24,75,102},{28,90,124},{32,105,146},{36,119,168},{43,149,212}}};
        for (const bool changeOptions : {false, true}) {
            Args args{base, effect, depth, depthCamera};
            if (changeOptions) args.push_back(custom);
            const auto blend = nativeDepthAwareBlendBinding("depthAwareBlend").call({}, args);
            const auto pixels = render(vec4.call({}, {blend.get("r"), blend.get("g"), blend.get("a"), 1}));
            for (std::size_t i = 0; i < xs.size(); ++i)
                expectPixel(pixels, xs[i], 24, changeOptions ? zeroRadius[i] : defaults[i], "Depth-aware blend", 1);
        }
    }
    const auto circle = nativeTSLShapeBinding("circle").call({}, {nativeTSLBaseBinding("float").call({}, {1})});
    const auto circlePixels = render(vec4.call({}, {vec3.call({}, {circle}), 1}));
    expectPixel(circlePixels, 24, 24, {255, 255, 255}, "Circle center");
    expectPixel(circlePixels, 2, 2, black, "Circle outside its radius");
    // At the pixel center the normalized radius is 0.72946, within the default soft edge.
    expectPixel(circlePixels, 41, 24, {143, 143, 143}, "Circle soft falloff", 2);

    const auto dotScreen = nativeDotScreenNodeBinding("dotScreen");
    const auto color = vec4.call({}, {.24, .52, .8, .35});
    const auto dotPixels = [&](const Args& args) {
        const auto effect = dotScreen.call({}, args);
        return render(vec4.call({}, {effect.get("r"), effect.get("g"), effect.get("a"), 1}));
    };
    // Pinned WebGPURenderer samples on the same 48 x 48 quad. The blue channel
    // carries the node's alpha so readback can check it independently of blending.
    const auto defaultDots = dotPixels({color});
    expectPixel(defaultDots, 31, 29, {88, 88, 89}, "Default dot rotation and input alpha", 1);
    expectPixel(defaultDots, 12, 12, {20, 20, 89}, "Default dot transition", 1);
    expectPixel(defaultDots, 18, 32, {126, 126, 89}, "Default dot midtone", 1);
    const auto rotated = dotPixels({color, .42, .19});
    expectPixel(rotated, 25, 22, {127, 127, 89}, "Rotated and scaled dot midtone", 1);
    expectPixel(rotated, 11, 9, {0, 0, 89}, "Rotated dark dot", 1);
    expectPixel(rotated, 31, 29, {255, 255, 89}, "Rotated bright dot", 1);
    expectPixel(dotPixels({color, 0, 0}), 18, 32, {51, 51, 89}, "Zero scale leaves average input luminance", 1);

    // rgb-shift-pixels.html samples a 3 x 3 texture with distinct R, G, B and alpha at every texel.
    std::vector<RGB> channelColors;
    std::vector<std::uint8_t> channelAlpha;
    for (int i = 0; i < 9; ++i) {
        channelColors.push_back({static_cast<std::uint8_t>(10 + 20 * i), static_cast<std::uint8_t>(100 + i),
                                 static_cast<std::uint8_t>(210 - 15 * i)});
        channelAlpha.push_back(static_cast<std::uint8_t>(30 + 13 * i));
    }
    const auto grid = texture(3, 3, channelColors, channelAlpha);
    const auto rgbShift = nativeRGBShiftNodeBinding("rgbShift");
    const auto renderShift = [&](const Args& args, bool alpha = false) {
        const auto shifted = rgbShift.call({}, args);
        return render(vec4.call({}, {shifted.get(alpha ? "aaa" : "rgb"), 1}));
    };
    const Args horizontal{grid, 1.0 / 3, 0};
    const auto horizontalPixels = renderShift(horizontal);
    expectPixel(horizontalPixels, 24, 24, {110, 104, 165}, "Horizontal RGB shift");
    expectPixel(horizontalPixels, 2, 24, {90, 103, 165}, "Horizontal RGB shift clamps left");
    expectPixel(renderShift(horizontal, true), 2, 24, {69, 69, 69}, "RGB shift keeps center alpha");
    const Args vertical{grid, 1.0 / 3, std::numbers::pi / 2};
    const auto verticalPixels = renderShift(vertical);
    expectPixel(verticalPixels, 24, 24, {150, 104, 195}, "Vertical RGB shift");
    expectPixel(verticalPixels, 24, 2, {150, 107, 150}, "Vertical RGB shift clamps top");
    expectPixel(renderShift(vertical, true), 24, 2, {121, 121, 121}, "Vertical shift keeps center alpha");
    const auto fixedUV = [&](double x, double y) {
        return call(grid, "sample", {nativeTSLBaseBinding("vec2").call({}, {x, y})});
    };
    const auto defaultShift = renderShift({fixedUV(.332, .5)});
    expectPixel(defaultShift, 12, 8, {90, 103, 165}, "Default RGB shift crosses a texel boundary");
    expectPixel(defaultShift, 38, 40, {90, 103, 165}, "RGB shift honors custom UV across the quad");
    expectPixel(renderShift({fixedUV(.85, .15), 0, 1}), 24, 24, {50, 102, 180}, "Zero RGB shift");

    const auto edgeTexture = [&](unsigned width, unsigned height) {
        std::vector<RGB> colors;
        std::vector<std::uint8_t> alpha;
        for (unsigned y = 0; y < height; ++y) {
            for (unsigned x = 0; x < width; ++x) {
                colors.push_back({static_cast<std::uint8_t>(x < width / 2 ? 0 : 80),
                                  static_cast<std::uint8_t>(y < height / 2 ? 0 : 34), 37});
                alpha.push_back(static_cast<std::uint8_t>((y * width + x) * 9));
            }
        }
        return texture(width, height, colors, alpha);
    };
    auto sobelInput = edgeTexture(6, 4);
    const auto sobel = nativeSobelOperatorNodeBinding("sobel").call({}, {sobelInput});
    auto edgeMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    edgeMaterial.set("fragmentNode", vec4.call({}, {sobel.get("r"), sobel.get("g"), sobel.get("a"), 1}));
    const auto edgeScene = textureScene(edgeMaterial);
    renderer.render(edgeScene, camera);
    const auto firstEdges = backend.readPixels();
    // sobel-pixels.html reads the gradient into red/green and the effect's alpha into blue.
    expectPixel(firstEdges, 4, 6, blue, "Sobel ignores source alpha in a flat region");
    expectPixel(firstEdges, 20, 6, {68, 68, 255}, "Sobel detects a vertical red edge", 1);
    expectPixel(firstEdges, 4, 18, {97, 97, 255}, "Sobel detects a horizontal green edge", 1);
    expectPixel(firstEdges, 20, 18, {119, 119, 255}, "Sobel combines both gradients", 1);
    expectPixel(firstEdges, 44, 42, blue, "Sobel clamps samples at a texture corner");

    sobelInput.set("value", edgeTexture(4, 6).get("value"));
    // updateBeforeType is FRAME. Submit the next draw after the renderer advances its clock.
    const auto nextFrame = createNativePromiseCapability();
    await(renderer.setAnimationLoop(nextFrame.resolve));
    await(nextFrame.promise);
    await(renderer.setAnimationLoop(nullptr));
    renderer.render(edgeScene, camera);
    const auto nextEdges = backend.readPixels();
    expectPixel(nextEdges, 14, 4, {68, 68, 255}, "Sobel uses the next frame's texel width", 1);
    expectPixel(nextEdges, 6, 20, {97, 97, 255}, "Sobel updates the horizontal edge", 1);
    expectPixel(nextEdges, 18, 20, {119, 119, 255}, "Sobel updates both gradient axes", 1);
    expectPixel(nextEdges, 6, 33, blue, "Sobel uses the next frame's texel height");
    expectPixel(nextEdges, 44, 42, blue, "Sobel keeps the new flat corner black");

    std::vector<RGB> sharpenColors;
    std::vector<std::uint8_t> sharpenAlpha;
    for (int y = 0; y < 5; ++y) {
        for (int x = 0; x < 5; ++x) {
            sharpenColors.push_back({static_cast<std::uint8_t>(50 + 13*x + 4*y),
                                     static_cast<std::uint8_t>(70 + 8*y), static_cast<std::uint8_t>(145 - 7*x)});
            sharpenAlpha.push_back(static_cast<std::uint8_t>(12 + 7*(5*y + x)));
        }
    }
    sharpenColors[12] = {138, 120, 155};
    sharpenAlpha[12] = 91;
    const auto sharpenInput = texture(5, 5, sharpenColors, sharpenAlpha);
    const auto sharpenTarget = nativeRenderTargetConstructor().construct({size, size});
    const auto sharpen = nativeSharpenNodeBinding("sharpen");
    renderer.setRenderTarget(sharpenTarget);
    // Match sharpen-pixels.html, including the separate half-float pass and the restored outer target.
    const auto checkSharpen = [&](const Args& args, const char* channels, RGB center, RGB neighbor) {
        auto effect = sharpen.call({}, args);
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {effect.get(channels), 1}));
        renderer.render(textureScene(material), camera);
        require(renderer.getRenderTarget().strictEquals(sharpenTarget), "Sharpen lost the outer render target");
        for (const auto& [x, expected] : {std::pair{24, center}, std::pair{14, neighbor}}) {
            const auto bytes = await(renderer.readRenderTargetPixelsAsync(sharpenTarget, x, 24, 1, 1));
            for (std::size_t channel = 0; channel < expected.size(); ++channel) {
                const auto actual = bytes.get(JSValue(channel)).toNumber();
                if (std::abs(actual - expected[channel]) > 1) {
                    throw std::runtime_error("Sharpen at x=" + std::to_string(x) + " channel " + std::to_string(channel) +
                        " expected " + std::to_string(expected[channel]) + ", got " + std::to_string(actual));
                }
            }
        }
        call(effect, "dispose");
    };
    checkSharpen({sharpenInput}, "rgb", {205, 162, 185}, {63, 81, 134});
    checkSharpen({sharpenInput, 2, false}, "rgb", {148, 126, 159}, {69, 85, 137});
    checkSharpen({sharpenInput, 0, true}, "rgb", {168, 139, 168}, {63, 81, 134});
    checkSharpen({sharpenInput, 0, false}, "rgb", {232, 179, 197}, {61, 80, 134});
    checkSharpen({sharpenInput}, "aaa", {91, 91, 91}, {89, 89, 89});
    renderer.setRenderTarget(nullptr);
    call(sharpenTarget, "dispose");

    const auto band = texture(4, 1, {{90, 0, 0}, {0, 60, 0}, {0, 0, 30}, black});
    const auto velocity = nativeTSLBaseBinding("vec2").call({}, {0.5, 0});
    const auto samples = nativeTSLBaseBinding("int").call({}, {3});
    const auto motion = nativeMotionBlurBinding("motionBlur").call({}, {band, velocity, samples});
    const auto motionPixels = render(motion);
    // The initial sample plus the inclusive loop use offsets 0, 0, 0.25 and 0.5, divided by 3.
    expectPixel(motionPixels, 9, 24, {60, 20, 10}, "Motion blur starting in the red band", 1);
    expectPixel(motionPixels, 21, 24, {0, 40, 10}, "Motion blur starting in the green band", 1);

    const auto hashBlur = nativeHashBlurBinding("hashBlur");
    const auto redBlue = texture(2, 1, {red, blue}, {255, 0});
    // Expose the sampled alpha in the blue readback channel of the opaque material.
    const auto renderBlur = [&](const Args& args) {
        const auto blurred = hashBlur.call({}, args);
        return render(vec4.call({}, {blurred.get("rba"), 1}));
    };
    // The default displacement is at most 0.11 UV, well inside either half at these pixels.
    const auto defaultBlur = renderBlur({redBlue});
    expectPixel(defaultBlur, 6, 24, {255, 0, 255}, "Default hash blur preserves the opaque red texel");
    expectPixel(defaultBlur, 41, 24, {0, 255, 0}, "Default hash blur preserves RGB in the transparent texel");

    // With radius one, the two taps at 0 and pi clamp to opposite ends for every hash value.
    const auto radius = nativeTSLBaseBinding("float").call({}, {1});
    auto options = JSValue::object();
    options.set("repeats", 2);
    const auto straight = renderBlur({redBlue, radius, options});
    expectPixel(straight, 24, 24, {128, 128, 128}, "Hash blur averages both texels and their alpha", 1);
    options.set("premultipliedAlpha", true);
    const auto premultiplied = renderBlur({redBlue, radius, options});
    expectPixel(premultiplied, 24, 24, {255, 0, 128}, "Premultiplied hash blur excludes transparent blue", 1);

    // One opaque red texel in a field of transparent blue is a known 2D impulse response.
    std::vector<RGB> colors(15, blue);
    std::vector<std::uint8_t> alpha(15, 0);
    colors[7] = red;
    alpha[7] = 255;
    const auto impulse = texture(5, 3, colors, alpha);
    const auto boxBlur = nativeBoxBlurBinding("boxBlur");
    const auto renderBox = [&](const Args& args) {
        const auto blurred = boxBlur.call({}, args);
        return render(vec4.call({}, {blurred.get("rba"), 1}));
    };
    const auto box = renderBox({impulse});
    expectPixel(box, 24, 24, {28, 227, 28}, "Default box blur averages nine texels", 1);
    expectPixel(box, 14, 4, {28, 227, 28}, "Box blur includes the diagonal texel", 1);
    expectPixel(box, 4, 24, {0, 255, 0}, "Texel two columns away falls outside the default kernel");
    auto boxOptions = JSValue::object();
    const auto integer = nativeTSLBaseBinding("int");
    boxOptions.set("size", integer.call({}, {2}));
    expectPixel(renderBox({impulse, boxOptions}), 24, 24, {10, 245, 10}, "Radius two averages 25 texels", 1);
    boxOptions.set("size", integer.call({}, {1}));
    boxOptions.set("separation", integer.call({}, {2}));
    expectPixel(renderBox({impulse, boxOptions}), 4, 24, {28, 227, 28}, "Separation two reaches the central texel", 1);
    boxOptions.set("separation", integer.call({}, {0}));
    expectPixel(renderBox({impulse, boxOptions}), 14, 24, {28, 227, 28}, "Separation zero clamps to one", 1);
    boxOptions.set("premultipliedAlpha", true);
    const auto premultipliedBox = renderBox({impulse, boxOptions});
    expectPixel(premultipliedBox, 24, 24, {255, 0, 28}, "Premultiplied box blur keeps the red contribution", 1);
    expectPixel(premultipliedBox, 4, 24, black, "Premultiplied box blur handles zero total alpha");
    boxOptions.set("size", 0);
    expectPixel(renderBox({impulse, boxOptions}), 24, 24, {255, 0, 255}, "Zero radius samples only the central texel");

    {
        const auto source = texture(4, 2, {{72, 24, 140}, {16, 86, 28}, {96, 30, 16}, {0, 80, 120},
                                           {12, 110, 80}, {124, 10, 42}, {40, 32, 128}, {76, 116, 8}},
                                    {255, 180, 0, 160, 0, 128, 255, 0});
        const auto radialBlur = nativeRadialBlurBinding("radialBlur");
        const auto renderRadial = [&](const Args& args) {
            const auto blurred = radialBlur.call({}, args);
            return render(vec4.call({}, {blurred.get("rba"), 1}));
        };
        const auto defaultRadial = renderRadial({source});
        auto radialOptions = JSValue::object();
        const auto floatNode = nativeTSLBaseBinding("float");
        radialOptions.set("center", nativeTSLBaseBinding("vec2").call({}, {.82, .3}));
        radialOptions.set("weight", floatNode.call({}, {.625}));
        radialOptions.set("decay", floatNode.call({}, {.5}));
        radialOptions.set("count", integer.call({}, {5}));
        radialOptions.set("exposure", floatNode.call({}, {3}));
        const auto weightedRadial = renderRadial({source, radialOptions});
        radialOptions.set("premultipliedAlpha", true);
        const auto premultipliedRadial = renderRadial({source, radialOptions});

        // WebGPU readback from three.js 11738a9d. The blue readback channel stores the output alpha.
        struct Sample { unsigned x, y; RGB defaults, weighted, premultiplied; };
        constexpr std::array<Sample, 4> points{{
            {8, 4, {110, 141, 116}, {43, 105, 130}, {30, 36, 130}},
            {44, 4, {144, 74, 143}, {97, 20, 90}, {0, 18, 90}},
            {3, 42, {127, 246, 255}, {81, 153, 255}, {49, 97, 255}},
            {32, 42, {205, 35, 22}, {114, 40, 105}, {0, 32, 105}},
        }};
        for (const auto& point : points) {
            expectPixel(defaultRadial, point.x, point.y, point.defaults, "Default radial blur", 1);
            expectPixel(weightedRadial, point.x, point.y, point.weighted, "Weighted radial blur toward a custom center", 1);
            expectPixel(premultipliedRadial, point.x, point.y, point.premultiplied, "Radial blur of premultiplied samples", 1);
        }

        const auto aberration = nativeChromaticAberrationNodeBinding("chromaticAberration");
        const auto vec2 = nativeTSLBaseBinding("vec2");
        const auto center = vec2.call({}, {.82, .3});
        const auto scaledUV = call(nativeUVBinding("uv").call(), "mul", {vec2.call({}, {.72, .64})});
        const auto customUV = call(scaledUV, "add", {vec2.call({}, {.18, .09})});
        const auto customSource = call(source, "sample", {customUV});
        const auto target = nativeRenderTargetConstructor().construct({size, size});
        renderer.setRenderTarget(target);
        const auto renderAberration = [&](const JSValue& input, double strength) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("blending", NoBlending);
            material.set("fragmentNode", aberration.call({}, {input, strength, center, 2.75}));
            renderer.render(textureScene(material), camera);
            return await(renderer.readRenderTargetPixelsAsync(target, 0, 0, size, size));
        };
        const auto zeroStrength = renderAberration(source, 0);
        const auto aberrated = renderAberration(source, 8);
        const auto customAberrated = renderAberration(customSource, 8);
        renderer.setRenderTarget(nullptr);

        // Fixed three.js 11738a9d WebGPU readback, including alpha at the original UV.
        using RGBA = std::array<std::uint8_t, 4>;
        struct AberrationSample { unsigned x, y; RGBA zero, distorted, custom; };
        constexpr std::array<AberrationSample, 4> samples{{
            {18, 12, {124, 10, 42, 128}, {12, 10, 128, 128}, {124, 10, 16, 128}},
            {18, 25, {16, 86, 28, 180}, {12, 86, 16, 180}, {16, 86, 16, 180}},
            {34, 28, {96, 30, 16, 0}, {96, 30, 120, 0}, {96, 30, 120, 0}},
            {29, 20, {40, 32, 128, 255}, {40, 32, 16, 255}, {40, 30, 16, 0}},
        }};
        const auto expectAberration = [&](const JSValue& pixels, const AberrationSample& sample, RGBA expected,
                                         const char* label) {
            const auto offset = (sample.y * size + sample.x) * 4;
            for (unsigned channel = 0; channel < expected.size(); ++channel) {
                const auto value = pixels.get(JSValue(offset + channel)).toNumber();
                if (value != expected[channel]) {
                    throw std::runtime_error(std::string(label) + " at (" + std::to_string(sample.x) + ", " +
                                             std::to_string(sample.y) + "), channel " + std::to_string(channel) +
                                             " expected " + std::to_string(expected[channel]) + ", got " +
                                             std::to_string(value));
                }
            }
        };
        for (const auto& sample : samples) {
            expectAberration(zeroStrength, sample, sample.zero, "Chromatic aberration at zero strength");
            expectAberration(aberrated, sample, sample.distorted, "Chromatic aberration of red and blue");
            expectAberration(customAberrated, sample, sample.custom, "Chromatic aberration with custom UV");
        }
    }

    {
        auto options = JSValue::object();
        options.set("colorSpace", LinearSRGBColorSpace);
        options.set("minFilter", LinearFilter);
        options.set("magFilter", LinearFilter);
        options.set("generateMipmaps", false);
        const auto volume = nativeRenderTarget3DConstructor().construct({2, 2, 2, options});
        const auto tile = nativePlaneGeometryConstructor().construct({1, 1});
        for (unsigned z = 0; z < 2; ++z) {
            const auto seed = nativeSceneConstructor().construct();
            for (unsigned y = 0; y < 2; ++y) {
                for (unsigned x = 0; x < 2; ++x) {
                    // A different color channel varies along each of the three volume axes.
                    const auto color = vec4.call({}, {(32 + 160 * z) / 255., (16 + 128 * x) / 255.,
                                                      (64 + 128 * y) / 255., 51. / 255.});
                    const auto texel = quad(tile, color, x - .4, 0, 0);
                    texel.get("position").set("y", .5 - y);
                    texel.get("material").set("blending", NoBlending);
                    call(seed, "add", {texel});
                }
            }
            renderer.setRenderTarget(volume, z);
            renderer.render(seed, camera);
        }

        auto outputOptions = JSValue::object();
        outputOptions.set("colorSpace", LinearSRGBColorSpace);
        const auto target = nativeRenderTargetConstructor().construct({size, size, outputOptions});
        const auto lut = nativeTexture3DNodeBinding("texture3D").call({}, {volume.get("texture")});
        const auto lut3D = nativeLut3DNodeBinding("lut3D");
        const auto base = vec4.call({}, {.25, .375, .625, 91. / 255.});
        const auto corner = vec4.call({}, {1, 0, 1, 73. / 255.});
        renderer.setRenderTarget(target);

        // WebGPU readback from three.js 11738a9d confirms filtered RGB and unchanged input alpha.
        struct Sample { JSValue input; double intensity; std::array<int, 4> rgba; const char* label; };
        const std::array<Sample, 4> samples{{
            {base, 0, {64, 96, 159, 91}, "3D LUT at zero strength"},
            {base, .5, {98, 72, 136, 91}, "3D LUT at half strength"},
            {base, 1, {132, 48, 112, 91}, "3D LUT at full strength"},
            {corner, 1, {192, 144, 64, 73}, "3D LUT at a volume corner"},
        }};
        const auto expectLut = [&](const JSValue& lutNode, double lutSize, const Sample& sample) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("blending", NoBlending);
            material.set("fragmentNode", lut3D.call({}, {sample.input, lutNode, lutSize, sample.intensity}));
            renderer.render(textureScene(material), camera);
            const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, size / 2, size / 2, 1, 1));
            require(pixels.get("length").strictEquals(4), "Unexpected 3D LUT readback size");
            for (unsigned channel = 0; channel < sample.rgba.size(); ++channel) {
                const auto value = pixels.get(JSValue(channel)).toNumber();
                if (std::abs(value - sample.rgba[channel]) > (channel == 3 ? 0 : 1)) {
                    throw std::runtime_error(std::string(sample.label) + ", channel " + std::to_string(channel) +
                                             " expected " + std::to_string(sample.rgba[channel]) + ", got " +
                                             std::to_string(value));
                }
            }
        };
        for (const auto& sample : samples) expectLut(lut, 2, sample);

        const char* cube = R"(TITLE "Color axes"
LUT_3D_SIZE 2
0.125 0.0625 0.25
0.125 0.5625 0.25
0.125 0.0625 0.75
0.125 0.5625 0.75
0.75 0.0625 0.25
0.75 0.5625 0.25
0.75 0.0625 0.75
0.75 0.5625 0.75
)";
        const auto byte = LUTCubeLoader().parse(cube);
        const auto byteLut = nativeTexture3DNodeBinding("texture3D").call({}, {nativeTexture(byte.texture3D)});
        expectLut(byteLut, byte.size, {base, .5, {97, 71, 135, 91}, "Loaded byte LUT at half strength"});
        expectLut(byteLut, byte.size, {base, 1, {131, 47, 111, 91}, "Loaded byte LUT at full strength"});

        // These upstream float readbacks use a WebGPU device without float32-filterable.
        const auto loaded = LUTCubeLoader().setType(FloatType).parse(cube);
        const auto loadedLut = nativeTexture3DNodeBinding("texture3D").call({}, {nativeTexture(loaded.texture3D)});
        const std::array<Sample, 4> loadedSamples{{
            {base, 0, {64, 96, 159, 91}, "Loaded LUT at zero strength"},
            {base, .5, {128, 56, 112, 91}, "Loaded float LUT at half strength"},
            {base, 1, {191, 16, 64, 91}, "Loaded float LUT at full strength"},
            {corner, 1, {191, 143, 64, 73}, "Loaded LUT at a volume corner"},
        }};
        for (const auto& sample : loadedSamples) expectLut(loadedLut, loaded.size, sample);

        auto& texels = std::get<Float32Array>(loaded.texture3D->image->data);
        texels[5 * 4] = .25;
        loaded.texture3D->needsUpdate = true;
        expectLut(loadedLut, loaded.size, {corner, 1, {64, 143, 64, 73}, "Updated loaded LUT"});
        texels[5 * 4] = .5;
        loaded.texture3D->dispose();
        expectLut(loadedLut, loaded.size, {corner, 1, {128, 143, 64, 73}, "Reuploaded loaded LUT after dispose"});
        renderer.setRenderTarget(nullptr);
    }

    // The top row of the quad samples row 1. The bottom row has no luminance.
    const auto luminance = texture(1, 2, {black, {128, 255, 64}});
    const auto dirt = texture(4, 1, {blue, {160, 32, 0}, {0, 96, 192}, red});
    const auto intensity = nativeTSLBaseBinding("float").call({}, {0.5});
    const auto lens = nativeLensDirtBinding("lensDirt").call({}, {luminance, dirt, intensity});
    const auto lensPixels = render(lens);
    // A square screen sees only the two inner columns of the 4:1 dirt texture.
    expectPixel(lensPixels, 5, 12, {40, 16, 0}, "Lens dirt cropped left column and per-channel intensity", 1);
    expectPixel(lensPixels, 42, 12, {0, 48, 24}, "Lens dirt cropped right column and per-channel intensity", 1);
    expectPixel(lensPixels, 5, 36, black, "Lens dirt masked by dark input");

    {
        const auto transition = nativeTransitionNodeBinding("transition");
        const auto sourceA = texture(1, 1, {red}, {223});
        const auto sourceB = texture(1, 1, {blue}, {47});
        const auto mask = texture(3, 1, {{0, 255, 120}, {64, 29, 230}, {255, 0, 120}}, {255, 0, 100});
        auto options = JSValue::object();
        options.set("colorSpace", LinearSRGBColorSpace);
        const auto target = nativeRenderTargetConstructor().construct({size, size, options});
        renderer.setRenderTarget(target);
        // Readback from fixed three.js 11738a9d WebGPU includes both source alpha values and their interpolation.
        using RGBA = std::array<std::uint8_t, 4>;
        constexpr std::array<RGBA, 3> masked{{{255, 0, 0, 223}, {126, 0, 128, 134}, {0, 0, 255, 47}}};
        constexpr RGBA linear{64, 0, 191, 91};
        for (const auto useTexture : {1, 0, 2}) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("blending", NoBlending);
            material.set("fragmentNode", transition.call({}, {sourceA, sourceB, mask, .25, .25, useTexture}));
            renderer.render(textureScene(material), camera);
            const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, 0, 0, size, size));
            for (unsigned i = 0; i < masked.size(); ++i) {
                const auto x = 8 + 16 * i;
                const auto offset = (size / 2 * size + x) * 4;
                const auto& expected = useTexture == 1 ? masked[i] : linear;
                for (unsigned channel = 0; channel < expected.size(); ++channel) {
                    const auto value = pixels.get(JSValue(offset + channel)).toNumber();
                    if (std::abs(value - expected[channel]) > 1) {
                        throw std::runtime_error("Transition useTexture=" + std::to_string(useTexture) + " at x=" +
                                                 std::to_string(x) + " channel " + std::to_string(channel) +
                                                 " expected " + std::to_string(expected[channel]) + ", got " +
                                                 std::to_string(value));
                    }
                }
            }
        }
        renderer.setRenderTarget(nullptr);
        call(target, "dispose");
    }

    {
        constexpr unsigned extent = 16;
        auto options = JSValue::object();
        options.set("colorSpace", LinearSRGBColorSpace);
        const auto target = nativeRenderTargetConstructor().construct({extent, extent, options});
        const auto film = nativeFilmNodeBinding("film");
        const auto input = vec4.call({}, {48.0 / 255, 96.0 / 255, 112.0 / 255, 83.0 / 255});
        const auto coordinate = nativeTSLBaseBinding("vec2").call({}, {.75, .75});
        auto frame = renderer.object().get("_nodes").get("nodeFrame");
        require(frame.isObject(), "FilmNode needs the renderer's actual node frame");
        renderer.setRenderTarget(target);

        const auto makeScene = [&](const JSValue& strength, const JSValue& uv) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("blending", NoBlending);
            material.set("fragmentNode", film.call({}, {input, strength, uv}));
            return textureScene(material);
        };
        using RGBA = std::array<std::uint8_t, 4>;
        const auto sample = [&](const JSValue& scene, double time, const RGBA& expected, const char* label) {
            frame.set("time", time);
            frame.set("frameId", frame.get("frameId").toNumber() + 1);
            renderer.render(scene, camera);
            const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, 0, 0, extent, extent));
            for (const auto x : {4u, 11u}) {
                const auto offset = (8u * extent + x) * 4;
                for (unsigned channel = 0; channel < expected.size(); ++channel) {
                    const auto actual = pixels.get(JSValue(offset + channel)).toNumber();
                    if (std::abs(actual - expected[channel]) > (channel == 3 ? 0 : 1)) {
                        throw std::runtime_error(std::string(label) + " at x=" + std::to_string(x) + " channel " +
                                                 std::to_string(channel) + " expected " + std::to_string(expected[channel]) +
                                                 ", got " + std::to_string(actual));
                    }
                }
            }
        };
        const auto fractional = makeScene(.375, coordinate);
        const auto full = makeScene(nullptr, coordinate);
        // RGBA readback from fixed three.js 11738a9d WebGPU with a linear render target.
        sample(makeScene(0, coordinate), .25, {48, 96, 112, 83}, "Zero film intensity");
        sample(fractional, .25, {50, 100, 116, 83}, "Fractional film intensity");
        sample(fractional, .5, {63, 125, 146, 83}, "Film updates the timer on the same material");
        sample(fractional, 1.25, {50, 100, 116, 83}, "Film wraps the animated UV");
        sample(full, .25, {53, 106, 123, 83}, "Default film intensity");
        sample(full, .5, {87, 175, 204, 83}, "Default film intensity after timer update");
        // Supply exactly representable mesh UVs so sin-based grain does not amplify interpolation differences.
        const auto defaultUV = makeScene(nullptr, {});
        const auto mesh = defaultUV.get("children").get("0");
        const auto attribute = call(mesh.get("geometry"), "getAttribute", {"uv"});
        for (unsigned i = 0; i < attribute.get("count").toNumber(); ++i) call(attribute, "setXY", {i, .75, .75});
        sample(defaultUV, .25, {53, 106, 123, 83}, "Film default mesh UV wraps with time");
        sample(defaultUV, .5, {87, 175, 204, 83}, "Film reads the default mesh UV attribute");
        renderer.setRenderTarget(nullptr);
        call(target, "dispose");
    }

    {
        constexpr unsigned extent = 16;
        constexpr std::array<std::array<unsigned, 2>, 4> points{{{1, 1}, {4, 7}, {7, 8}, {11, 9}}};
        auto options = JSValue::object();
        options.set("colorSpace", LinearSRGBColorSpace);
        const auto target = nativeRenderTargetConstructor().construct({extent, extent, options});
        auto frame = renderer.object().get("_nodes").get("nodeFrame");
        renderer.setRenderTarget(target);
        const auto vec2 = nativeTSLBaseBinding("vec2");
        const auto crt = nativeTSLCRTModule();
        const auto coord = vec2.call({}, {.125, .875});
        const auto color = vec3.call({}, {160.0 / 255, 96.0 / 255, 48.0 / 255});
        const auto output = [&](const JSValue& rgb) { return vec4.call({}, {rgb, 91.0 / 255}); };
        const auto barrel = [&](const Args& args) {
            return vec4.call({}, {crt.get("barrelUV").call({}, args), .25, 91.0 / 255});
        };
        const auto mask = [&](double x, double y) {
            return output(vec3.call({}, {crt.get("barrelMask").call({}, {vec2.call({}, {x, y})})}));
        };
        const auto makeScene = [&](const JSValue& fragment) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("blending", NoBlending);
            material.set("fragmentNode", fragment);
            return textureScene(material);
        };
        using Strip = std::array<RGB, points.size()>;
        const auto solid = [](RGB rgb) { return Strip{rgb, rgb, rgb, rgb}; };
        const auto check = [&](const JSValue& scene, double time, const Strip& expected, const char* label) {
            frame.set("time", time);
            frame.set("frameId", frame.get("frameId").toNumber() + 1);
            renderer.render(scene, camera);
            const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, 0, 0, extent, extent));
            for (std::size_t i = 0; i < points.size(); ++i) {
                const auto [x, y] = points[i];
                const auto offset = (y * extent + x) * 4;
                for (unsigned channel = 0; channel < 4; ++channel) {
                    const auto actual = pixels.get(JSValue(offset + channel)).toNumber();
                    const auto reference = channel == 3 ? 91 : expected[i][channel];
                    if (std::abs(actual - reference) > (channel == 3 ? 0 : 1)) {
                        throw std::runtime_error(std::string(label) + " at (" + std::to_string(x) + ", " + std::to_string(y) +
                                                 ") channel " + std::to_string(channel) + " expected " +
                                                 std::to_string(reference) + ", got " + std::to_string(actual));
                    }
                }
            }
        };

        // Readback from fixed three.js 11738a9d WebGPU with the same linear render target.
        check(makeScene(barrel({JSValue{}})), .25, {{{32, 223, 64}, {82, 134, 64}, {121, 121, 64}, {173, 108, 64}}},
              "CRT default barrel curvature and UV");
        check(makeScene(barrel({.275, coord})), .25, solid({65, 190, 64}), "CRT nonzero curvature");
        check(makeScene(barrel({0, coord})), .25, solid({32, 223, 64}), "CRT zero curvature retains input UV");
        check(makeScene(mask(0, 1)), .25, solid({255, 255, 255}), "CRT barrel mask includes boundaries");
        check(makeScene(mask(-.03125, .5)), .25, solid(black), "CRT barrel mask excludes negative x");
        check(makeScene(mask(.5, 1.0625)), .25, solid(black), "CRT barrel mask excludes y greater than one");

        std::vector<RGB> colors;
        for (unsigned x = 0; x < extent; ++x) {
            colors.push_back({static_cast<std::uint8_t>(12 + 13 * x), static_cast<std::uint8_t>(217 - 12 * x),
                              static_cast<std::uint8_t>(15 + 7 * x)});
        }
        auto source = texture(extent, 1, colors, std::vector<std::uint8_t>(extent, 173));
        source.set("uvNode", vec2.call({}, {.9375, .5}));
        const auto bleed = crt.get("colorBleeding");
        const Strip unshifted{{{25, 205, 22}, {64, 169, 43}, {103, 133, 64}, {155, 85, 92}}};
        check(makeScene(output(bleed.call({}, {source}))), .25, unshifted, "CRT default bleed with nearest sampling");
        check(makeScene(output(bleed.call({}, {source, 0}))), .25, unshifted, "CRT zero bleed follows screen UV");
        check(makeScene(output(bleed.call({}, {source, .0625}))), .25,
              {{{20, 208, 21}, {56, 173, 42}, {95, 137, 63}, {147, 89, 91}}}, "CRT bleed mixes distinct left texels by channel");
        check(makeScene(output(bleed.call({}, {color, .0625}))), .25, solid({160, 96, 48}), "CRT bleed converts a color graph to a texture");

        const auto lines = crt.get("scanlines");
        const auto defaultLines = makeScene(output(lines.call({}, {color})));
        const Strip staticPattern{{{152, 91, 46}, {113, 68, 34}, {149, 90, 45}, {139, 83, 42}}};
        check(defaultLines, .25, staticPattern, "CRT default scanlines follow mesh UV");
        check(defaultLines, .5, staticPattern, "CRT default scanlines stay static");
        const auto animated = makeScene(output(lines.call({}, {color, .625, 8, .375, vec2.call({}, {.125, .625})})));
        check(animated, .25, solid({155, 93, 46}), "CRT animated scanlines");
        check(animated, .5, solid({128, 77, 38}), "CRT animated scanlines update on the same material");
        check(makeScene(output(lines.call({}, {color, 0, 8, .375, coord}))), .5, solid({160, 96, 48}), "CRT zero scanline intensity");

        const auto vignette = crt.get("vignette");
        const auto corner = vec2.call({}, {.0625, .9375});
        check(makeScene(output(vignette.call({}, {color}))), .25, {{{117, 70, 35}, {160, 96, 48}, {160, 96, 48}, {160, 96, 48}}},
              "CRT default vignette darkens the corner");
        check(makeScene(output(vignette.call({}, {color, .75, .625, vec2.call({}, {.5, .5})}))), .25,
              solid({160, 96, 48}), "CRT vignette preserves the center");
        check(makeScene(output(vignette.call({}, {color, .75, .625, corner}))), .25, solid({53, 32, 16}), "CRT vignette smooth corner");
        check(makeScene(output(vignette.call({}, {color, 0, .625, corner}))), .25, solid({160, 96, 48}), "CRT zero vignette intensity");

        const auto distorted = crt.get("barrelUV").call({}, {.15});
        const auto input = call(call(source, "sample", {distorted}).get("rgb"), "mul", {crt.get("barrelMask").call({}, {distorted})});
        const auto smeared = bleed.call({}, {input, .0625});
        const auto shaded = vignette.call({}, {smeared, .4, .625, distorted});
        const auto scene = makeScene(output(lines.call({}, {shaded, .5, 8, .375, distorted})));
        check(scene, .25, {{{20, 122, 18}, {56, 132, 40}, {71, 100, 46}, {88, 65, 54}}}, "Composed CRT pipeline");
        check(scene, .5, {{{24, 146, 21}, {44, 103, 31}, {55, 77, 36}, {70, 52, 44}}}, "Composed CRT pipeline changes with time");
        renderer.setRenderTarget(nullptr);
        call(target, "dispose");
    }
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}
#endif

void runDecodedTextures(WebGPURenderer& renderer, const JSValue& camera) {
    // The PNG has a top row of (240,120,60,85) and a bottom row of (0,90,150,170).
    constexpr auto png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAACCAYAAACZgbYnAAAAEklEQVR4nGP4UGETysAQNW0VABLAA5RnuCboAAAAAElFTkSuQmCC";
    const auto checkImage = [&](JSValue map, RGB top, RGB bottom, const char* label) {
        map.set("magFilter", NearestFilter);
        map.set("minFilter", NearestFilter);
        map.set("needsUpdate", true);
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        const auto sampled = nativeTextureNodeBinding("texture").call({}, {map});
        material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {sampled.get("rga"), 1}));
        renderer.render(textureScene(material), camera);
        const auto pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, 24, 8, top, label, 1);
        expectPixel(pixels, 24, 40, bottom, label, 1);
    };
    auto photo = TextureLoader().load(png);
    checkImage(photo, {240,120,85}, {0,90,170}, "TextureLoader PNG orientation and alpha");
    photo.set("premultiplyAlpha", true);
    checkImage(photo, {80,40,85}, {0,60,170}, "TextureLoader PNG premultiplied upload");

    auto options = JSValue::object();
    options.set("imageOrientation", "flipY");
    options.set("premultiplyAlpha", "premultiply");
    ImageBitmapLoader bitmap;
    bitmap.setOptions(options);
    const auto image = bitmap.load(png);
    for (const auto type : {UnsignedByteType, HalfFloatType, FloatType}) {
        auto map = nativeTextureConstructor().construct({image});
        map.set("type", type);
        map.set("flipY", false);
        checkImage(map, {240,120,85}, {0,90,170}, "Premultiplied bitmap to straight texture");
        map.set("flipY", true);
        map.set("premultiplyAlpha", true);
        checkImage(map, {0,60,170}, {80,40,85}, "Bitmap and texture transforms compose");
    }
}

void runSharedLoaderTexture(bool validation) {
    VulkanRenderer backend({size, size, validation});
    backend.srgbOutput = false;
    backend.object().set("outputColorSpace", LinearSRGBColorSpace);
    WebGPURenderer common(backend);
    common.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(common.init());
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto bytes = nativeGlobalBinding("Uint8Array").construct({8});
    setTexel(bytes, 0, red);
    setTexel(bytes, 1, red);
    auto parsed = JSValue::object();
    parsed.set("data", bytes);
    parsed.set("width", 2);
    parsed.set("height", 1);
    DataTextureLoader loader;
    auto facade = loader.object();
    facade.set("parse", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {parsed}));
    auto loaded = loader.createDataTexture(bytes.get("buffer"));

    auto textures = JSValue::object();
    textures.set("loaded", loaded);
    auto materialJson = JSValue::object();
    materialJson.set("type", "MeshBasicMaterial");
    materialJson.set("map", "loaded");
    MaterialLoader materials;
    materials.setTextures(textures);
    const auto material = std::dynamic_pointer_cast<MeshBasicMaterial>(materials.parseMaterial(materialJson));
    require(material && material->map, "MaterialLoader did not expose the typed loader texture");

    Scene legacyScene;
    legacyScene.add(std::make_shared<Mesh>(std::make_shared<PlaneGeometry>(1.8, 1.8), material));
    OrthographicCamera legacyCamera(-1, 1, 1, -1, .1, 10);
    legacyCamera.position.z = 3;

    auto nodeMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto hostMap = nativeTexture(material->map);
    nodeMaterial.set("map", hostMap);
    const auto geometry = nativePlaneGeometryConstructor().construct({1.8, 1.8});
    const auto commonScene = nativeSceneConstructor().construct();
    call(commonScene, "add", {nativeMeshConstructor().construct({geometry, nodeMaterial})});
    const auto commonCamera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    auto commonPosition = commonCamera.get("position");
    commonPosition.set("z", 3);

    const auto checkPixels = [&](RGB left, RGB right, const char* sample) {
        const auto pixels = backend.readPixels();
        expectPixel(pixels, size / 4, left, sample);
        expectPixel(pixels, 3 * size / 4, right, sample);
    };
    const auto edit = [&](RGB left, RGB right) {
        setTexel(bytes, 0, left);
        setTexel(bytes, 1, right);
        call(loaded, "addUpdateRange", {0, 4});
        loaded.set("needsUpdate", true);
    };

    backend.render(legacyScene, legacyCamera);
    checkPixels(red, red, "Legacy typed loader seed");
    common.render(commonScene, commonCamera);
    checkPixels(red, red, "Common typed loader seed");

    edit(green, blue);
    backend.render(legacyScene, legacyCamera);
    checkPixels(green, red, "Legacy partial upload before common");
    common.render(commonScene, commonCamera);
    checkPixels(green, blue, "Common full upload after legacy");

    const auto ranges = loaded.get("updateRanges");
    edit(magenta, yellow);
    common.render(commonScene, commonCamera);
    checkPixels(magenta, yellow, "Common full upload before legacy");
    require(loaded.get("updateRanges").sameValue(ranges) && ranges.get("length").strictEquals(0),
            "Common upload clears the shared updateRanges array in place");
    // Common consumed the pending range. Mark it again to exercise the separate legacy image.
    call(loaded, "addUpdateRange", {0, 4});
    backend.render(legacyScene, legacyCamera);
    checkPixels(magenta, red, "Legacy partial upload after common");

    auto observed = JSValue::object();
    observed.set("calls", 0);
    observed.set("expectedRanges", 1);
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            require(receiver.sameValue(captures.at(1)) && args.size() == 1 && args.at(0).sameValue(receiver),
                    "Common onUpdate receives the public loader texture as receiver and argument");
            const auto ranges = receiver.get("updateRanges");
            require(ranges.sameValue(captures.at(2)) && ranges.get("length").sameValue(observed.get("expectedRanges")),
                    "Common onUpdate sees the original updateRanges array after any upload cleared it");
            observed.set("calls", observed.get("calls").toNumber() + 1);
            if (observed.get("throwOnce").strictEquals(true)) {
                observed.set("throwOnce", false);
                throw JSTypeError("Common loader onUpdate");
            }
            return {};
        }, {observed, loaded, ranges}));

    auto source = loaded.get("source");
    source.set("dataReady", false);
    edit(blue, green);
    const auto beforeDeferred = backend.getInfo().textureUploads;
    common.render(commonScene, commonCamera);
    checkPixels(magenta, yellow, "Common upload deferred while source data is not ready");
    require(observed.get("calls").strictEquals(1) && backend.getInfo().textureUploads == beforeDeferred,
            "A deferred Common update calls onUpdate without uploading pixels");

    source.set("dataReady", true);
    common.render(commonScene, commonCamera);
    checkPixels(magenta, yellow, "Common deferral persists without a version increment");
    require(observed.get("calls").strictEquals(1) && ranges.get("length").strictEquals(1),
            "A Common cache hit preserves the deferred range and skips onUpdate");

    observed.set("expectedRanges", 0);
    loaded.set("needsUpdate", true);
    common.render(commonScene, commonCamera);
    checkPixels(blue, green, "Common uploads the deferred image at its next version");
    require(observed.get("calls").strictEquals(2) && backend.getInfo().textureUploads == beforeDeferred + 1,
            "A ready Common update uploads and calls onUpdate once");

    observed.set("throwOnce", true);
    edit(green, red);
    const auto retryVersion = loaded.get("version");
    const auto beforeThrow = backend.getInfo().textureUploads;
    bool callbackThrew = false;
    try {
        common.render(commonScene, commonCamera);
    } catch (const JSTypeError& error) {
        callbackThrew = std::string_view(error.what()) == "Common loader onUpdate";
    }
    require(callbackThrew && observed.get("calls").strictEquals(3) && ranges.get("length").strictEquals(0) &&
                backend.getInfo().textureUploads == beforeThrow + 1,
            "Common propagates a throwing onUpdate after uploading and clearing ranges");
    const auto retryBytes = nativeGlobalBinding("Uint8Array").construct({8});
    setTexel(retryBytes, 0, green);
    setTexel(retryBytes, 1, magenta);
    loaded.get("image").set("data", retryBytes);
    common.render(commonScene, commonCamera);
    checkPixels(green, magenta, "Common retry uploads current pixels at the same texture version");
    require(loaded.get("version").sameValue(retryVersion) && observed.get("calls").strictEquals(4) &&
                backend.getInfo().textureUploads == beforeThrow + 2,
            "Common retries the whole update after onUpdate throws");

    const auto otherBytes = nativeGlobalBinding("Uint8Array").construct({8});
    setTexel(otherBytes, 0, yellow);
    setTexel(otherBytes, 1, blue);
    parsed.set("data", otherBytes);
    textures.set("loaded", loader.createDataTexture(otherBytes.get("buffer")));
    const auto other = std::dynamic_pointer_cast<MeshBasicMaterial>(materials.parseMaterial(materialJson));
    require(other && other->map, "MaterialLoader did not expose the second typed loader texture");
    nodeMaterial.set("map", nativeTexture(other->map));
    common.render(commonScene, commonCamera);
    checkPixels(yellow, blue, "Common resolves the current typed texture after the material map changes");
    const auto cachedUploads = backend.getInfo().textureUploads;
    nodeMaterial.set("map", hostMap);
    common.render(commonScene, commonCamera);
    checkPixels(green, magenta, "Common reuses the original public texture after restoring the map");
    require(observed.get("calls").strictEquals(4) && backend.getInfo().textureUploads == cachedUploads,
            "Switching back to a cached loader texture skips upload and onUpdate");

    nodeMaterial.set("map", loaded);
    common.render(commonScene, commonCamera);
    checkPixels(green, magenta, "Common reuses the typed loader image when bound as a public texture");
    require(observed.get("calls").strictEquals(4) && backend.getInfo().textureUploads == cachedUploads,
            "The public and typed loader texture bindings share the Common upload cache");
    nodeMaterial.set("map", hostMap);

    const auto checkReupload = [&](RGB right, int expectedCalls, const char* sample) {
        const auto before = backend.getInfo().textureUploads;
        setTexel(retryBytes, 1, right);
        common.render(commonScene, commonCamera);
        checkPixels(green, right, sample);
        require(loaded.get("version").sameValue(retryVersion) &&
                    observed.get("calls").strictEquals(expectedCalls) && backend.getInfo().textureUploads == before + 1,
                sample);
    };
    call(loaded, "dispose");
    checkReupload(blue, 5, "Public loader disposal invalidates the Common cache at the same texture version");
    material->map->dispose();
    checkReupload(yellow, 6, "C++ loader disposal invalidates the Common cache at the same texture version");

    const auto createLoaderTexture = [&](RGB left, RGB right) {
        const auto pixels = nativeGlobalBinding("Uint8Array").construct({8});
        setTexel(pixels, 0, left);
        setTexel(pixels, 1, right);
        parsed.set("data", pixels);
        return loader.createDataTexture(pixels.get("buffer"));
    };
    const auto observePublicDisposals = [](const JSValue& texture) {
        auto count = JSValue::object();
        count.set("value", 0);
        call(texture, "addEventListener", {"dispose", JSValue::function(
            +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
                require(args.at(0).get("target").sameValue(receiver), "Public dispose event targets its texture");
                auto counter = captures.at(0);
                counter.set("value", counter.get("value").toNumber() + 1);
                return {};
            }, {count})});
        return count;
    };

    {
        const auto publicFirst = createLoaderTexture(red, yellow);
        const auto publicDisposals = observePublicDisposals(publicFirst);
        const auto publicVersion = publicFirst.get("version");
        nodeMaterial.set("map", publicFirst);
        common.render(commonScene, commonCamera);
        checkPixels(red, yellow, "Common first uploads the loader's public texture");

        textures.set("loaded", publicFirst);
        const auto typed = std::dynamic_pointer_cast<MeshBasicMaterial>(materials.parseMaterial(materialJson));
        require(typed && typed->map, "MaterialLoader adapts the already rendered public loader texture");
        int nativeDisposals = 0;
        const auto listener = typed->map->addEventListener("dispose", [&](const Event& event) {
            require(event.target == typed->map.get(), "Native dispose event targets the typed loader texture");
            ++nativeDisposals;
        });
        typed->map->dispose();
        require(nativeDisposals == 1 && publicDisposals.get("value").strictEquals(0),
                "Disposing the unbound C++ adapter dispatches one native event and no public event");

        const auto beforePublicReupload = backend.getInfo().textureUploads;
        setTexel(publicFirst.get("image").get("data"), 0, blue);
        common.render(commonScene, commonCamera);
        checkPixels(blue, yellow, "Disposing a new C++ adapter invalidates the existing public texture image");
        require(publicFirst.get("version").sameValue(publicVersion) &&
                    backend.getInfo().textureUploads == beforePublicReupload + 1,
                "The public image uploads again at the same version before its first typed binding");

        nodeMaterial.set("map", nativeTexture(typed->map));
        common.render(commonScene, commonCamera);
        checkPixels(blue, yellow, "The first typed binding uses the restored public image");
        require(backend.getInfo().textureUploads == beforePublicReupload + 1 &&
                    nativeDisposals == 1 && publicDisposals.get("value").strictEquals(0),
                "The first typed binding shares the public cache without dispatching another event");
        typed->map->removeEventListener("dispose", listener);
    }

    {
        auto callbackMap = createLoaderTexture(red, blue);
        const auto publicDisposals = observePublicDisposals(callbackMap);
        auto callbackState = JSValue::object();
        callbackState.set("calls", 0);
        callbackState.set("disposeNext", true);
        callbackMap.set("onUpdate", JSValue::function(
            +[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
                auto state = captures.at(0);
                state.set("calls", state.get("calls").toNumber() + 1);
                if (state.get("disposeNext").strictEquals(true)) {
                    state.set("disposeNext", false);
                    call(receiver, "dispose");
                }
                return {};
            }, {callbackState}));
        nodeMaterial.set("map", callbackMap);
        const auto beforeFirstUpload = backend.getInfo().textureUploads;
        common.render(commonScene, commonCamera);
        checkPixels(red, blue, "Disposal in the first Common onUpdate keeps the uploaded image");
        common.render(commonScene, commonCamera);
        checkPixels(red, blue, "Common reuses the first image after disposal during initial upload");
        require(callbackState.get("calls").strictEquals(1) && publicDisposals.get("value").strictEquals(1) &&
                    backend.getInfo().textureUploads == beforeFirstUpload + 1,
                "Disposal in the first Common onUpdate emits one event and preserves the cache");

        const auto callbackPixels = callbackMap.get("image").get("data");
        setTexel(callbackPixels, 0, yellow);
        callbackMap.set("needsUpdate", true);
        const auto disposedVersion = callbackMap.get("version");
        callbackState.set("disposeNext", true);
        bool bindThrew = false;
        try {
            common.render(commonScene, commonCamera);
        } catch (const JSTypeError& error) {
            bindThrew = std::string_view(error.what()) == "Invalid value used as weak map key";
        }
        require(bindThrew && callbackState.get("calls").strictEquals(2) &&
                    publicDisposals.get("value").strictEquals(2) &&
                    backend.getInfo().textureUploads == beforeFirstUpload + 2,
                "Disposal in a later Common onUpdate invalidates the image before binding it");
        checkPixels(red, blue, "A failed Common render preserves the target pixels");

        setTexel(callbackPixels, 1, magenta);
        common.render(commonScene, commonCamera);
        checkPixels(yellow, magenta, "Common rebuilds the disposed image on its next render");
        require(callbackMap.get("version").sameValue(disposedVersion) &&
                    callbackState.get("calls").strictEquals(3) && publicDisposals.get("value").strictEquals(2) &&
                    backend.getInfo().textureUploads == beforeFirstUpload + 3,
                "The next render uploads the disposed texture at the same version");
    }
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runTexturePartialMipFlipY(bool validation) {
    VulkanRenderer backend({size, size, validation});
    backend.srgbOutput = false;
    backend.object().set("outputColorSpace", LinearSRGBColorSpace);
    WebGPURenderer renderer(backend);
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    auto position = camera.get("position");
    position.set("z", 3);

    using Rows = std::vector<std::string_view>;
    const auto rgb = [](char letter) -> RGB {
        switch (letter) {
            case 'R': return red;
            case 'G': return green;
            case 'B': return blue;
            case 'Y': return yellow;
            case 'C': return {0, 255, 255};
            case 'W': return {255, 255, 255};
            case 'M': return magenta;
            case 'K': return black;
            default: throw std::invalid_argument("Unexpected mip fixture color");
        }
    };
    const auto image = [&](const Rows& rows) {
        const auto width = rows.front().size();
        const auto height = rows.size();
        auto bytes = nativeGlobalBinding("Uint8Array").construct({JSValue(width * height * 4)});
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t x = 0; x < width; ++x)
                setTexel(bytes, y * width + x, rgb(rows[y][x]));
        auto value = JSValue::object();
        value.set("width", JSValue(width));
        value.set("height", JSValue(height));
        value.set("data", bytes);
        return value;
    };

    struct Fixture {
        const char* name;
        bool oddMipCount;
        Rows patch, expected;
        bool retainsHigherMips = false;
    };
    // Pinned WebGPU writes each mip, then flips the entire level zero once per write.
    const std::array fixtures{
        Fixture{"Partial width and height", true, {"CC", "WW"}, {"YYYY", "BBBB", "WWGG", "CCRR"}},
        Fixture{"Retained higher levels", true, {"CC", "WW"}, {"YYYY", "BBBB", "WWGG", "CCRR"}, true},
        Fixture{"Partial width", true, {"CC", "WW", "MM", "KK"}, {"KKYY", "MMBB", "WWGG", "CCRR"}},
        Fixture{"Partial height", true, {"CCCC", "WWWW"}, {"YYYY", "BBBB", "WWWW", "CCCC"}},
        Fixture{"Even mip count", false, {"CC", "WW"}, {"CCRR", "WWGG", "BBBB", "YYYY"}},
    };
    const std::array targets{nativeRenderTargetConstructor().construct({4, 4}),
                             nativeRenderTargetConstructor().construct({2, 2}),
                             nativeRenderTargetConstructor().construct({1, 1})};
    const Rows initial{"RRRR", "GGGG", "BBBB", "YYYY"};
    for (const auto& fixture : fixtures) {
        auto parsed = image(initial);
        const auto initialMipmaps = JSValue::array();
        call(initialMipmaps, "push", {parsed, image({"MM", "CC"})});
        if (fixture.oddMipCount) call(initialMipmaps, "push", {image({"W"})});
        // Keep the full image descriptor separate from the replaceable mip entries.
        auto result = JSValue::object();
        result.set("data", parsed.get("data"));
        result.set("width", 4);
        result.set("height", 4);
        result.set("mipmaps", initialMipmaps);
        result.set("flipY", false);
        DataTextureLoader loader;
        auto facade = loader.object();
        facade.set("parse", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {result}));
        auto texture = loader.createDataTexture(parsed.get("data").get("buffer"));

        const auto coordinates = nativeTSLBase().get("ivec2").call({}, {nativeScreenNodeBinding("screenCoordinate")});
        auto mip = nativeUniformFactory().call({}, {0, "int"});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", nativeTextureNodeBinding("textureLoad").call({}, {texture, coordinates, mip}));
        const auto scene = textureScene(material);
        const auto expectRows = [&](int level, const Rows& rows, const char* sample) {
            const auto extent = 4u >> level;
            const auto& target = targets.at(level);
            mip.set("value", level);
            renderer.setRenderTarget(target);
            renderer.render(scene, camera);
            const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, 0, 0, extent, extent));
            require(pixels.get("length").strictEquals(extent * extent * 4), "Unexpected partial mip readback size");
            for (std::size_t y = 0; y < extent; ++y) {
                for (std::size_t x = 0; x < extent; ++x) {
                    const auto color = rgb(rows[y][x]);
                    const auto pixel = (y * extent + x) * 4;
                    for (std::size_t c = 0; c < 4; ++c) {
                        if (!pixels.get(JSValue(pixel + c)).strictEquals(c == 3 ? 255 : color[c])) {
                            throw std::runtime_error(std::string(fixture.name) + ", " + sample + " at (" +
                                std::to_string(x) + ", " + std::to_string(y) + ")");
                        }
                    }
                }
            }
        };
        expectRows(0, initial, "initial base level");
        auto mipmaps = texture.get("mipmaps");
        mipmaps.set("0", image(fixture.patch));
        if (fixture.retainsHigherMips) mipmaps.set("length", 1);
        else mipmaps.set("1", image({"CM", "KC"}));
        texture.set("flipY", true);
        call(texture, "addUpdateRange", {0, 4});
        const auto ranges = texture.get("updateRanges");
        auto updates = JSValue::object();
        updates.set("count", 0);
        texture.set("onUpdate", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                auto count = captures.at(0);
                count.set("count", count.get("count").toNumber() + 1);
                return {};
            }, {updates}));
        texture.set("needsUpdate", true);
        const auto uploads = backend.getInfo().textureUploads;
        expectRows(0, fixture.expected, "retained base pixels after update");
        if (fixture.retainsHigherMips) expectRows(1, {"MM", "CC"}, "retained mip one rows");
        else expectRows(1, {"CM", "KC"}, "updated mip one rows");
        if (fixture.oddMipCount) expectRows(2, {"W"}, "mip two");
        require(backend.getInfo().textureUploads == uploads + 1 && updates.get("count").strictEquals(1) &&
                texture.get("updateRanges").sameValue(ranges) && ranges.get("length").strictEquals(0),
                "The partial manual mip update must upload and notify once and clear the original range array");
        call(texture, "dispose");
    }
    renderer.setRenderTarget(nullptr);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runTextureImageReadiness(bool validation) {
    VulkanRenderer backend({size, size, validation});
    backend.srgbOutput = false;
    backend.object().set("outputColorSpace", LinearSRGBColorSpace);
    WebGPURenderer renderer(backend);
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");
    renderer.setClearColor(Color(0, 1, 0));
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    auto position = camera.get("position");
    position.set("z", 3);

    const auto draw = [&](const JSValue& scene, RGB expected, const char* sample) {
        renderer.render(scene, camera);
        expectPixel(backend.readPixels(), size / 2, expected, sample);
    };
    const auto expectTypeError = [&](const JSValue& scene, const char* message, std::string_view property = {}) {
        try {
            renderer.render(scene, camera);
        } catch (const JSTypeError& error) {
            if (property.empty() || std::string_view(error.what()).find(property) != std::string_view::npos) return;
            throw std::runtime_error(std::string(message) + ": " + error.what());
        }
        throw std::runtime_error(message);
    };
    const auto makeData = [](RGB color) {
        auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
        setTexel(bytes, 0, color);
        return bytes;
    };
    const auto sampleTexture = [](const JSValue& texture) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        const auto sampled = nativeTextureNodeBinding("texture").call({}, {texture});
        material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {sampled.get("rgb"), 1}));
        return textureScene(material);
    };
    const auto trackUpdates = [](JSValue texture) {
        auto state = JSValue::object();
        state.set("calls", 0);
        texture.set("onUpdate", JSValue::function(
            +[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
                auto state = captures.at(0);
                const auto ranges = receiver.get("updateRanges");
                require(ranges.sameValue(captures.at(1)) && ranges.get("length").strictEquals(0),
                        "A ready image clears the original updateRanges before onUpdate");
                state.set("calls", state.get("calls").toNumber() + 1);
                return {};
            }, {state, texture.get("updateRanges")}));
        return state;
    };

    const auto previousConsole = ThreeUtils::getConsoleFunction();
    const auto warnings = JSValue::array();
    ThreeUtils::setConsoleFunction(JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            if (args.size() >= 2 && args[0].strictEquals("warn")) call(captures.at(0), "push", {args[1]});
            return {};
        }, {warnings}));
    try {
        constexpr auto undefinedWarning = "THREE.Renderer: Texture marked for update but image is undefined.";
        constexpr auto incompleteWarning = "THREE.Renderer: Texture marked for update but image is incomplete.";

        const auto bytes = makeData(red);
        auto parsed = JSValue::object();
        parsed.set("data", bytes);
        parsed.set("width", 1);
        parsed.set("height", 1);
        DataTextureLoader loader;
        auto facade = loader.object();
        facade.set("parse", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {parsed}));
        auto loaded = loader.createDataTexture(bytes.get("buffer"));
        auto textures = JSValue::object();
        textures.set("loaded", loaded);
        auto materialJson = JSValue::object();
        materialJson.set("type", "MeshBasicMaterial");
        materialJson.set("map", "loaded");
        MaterialLoader materials;
        materials.setTextures(textures);
        const auto typed = std::dynamic_pointer_cast<MeshBasicMaterial>(materials.parseMaterial(materialJson));
        require(typed && typed->map, "MaterialLoader did not expose the readiness test texture");
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("map", nativeTexture(typed->map));
        const auto scene = textureScene(material);
        auto image = loaded.get("image");
        const auto ranges = loaded.get("updateRanges");
        const auto callbacks = trackUpdates(loaded);
        draw(scene, red, "Typed MaterialLoader texture before a skipped update");
        require(callbacks.get("calls").strictEquals(1), "The first ready loader image invokes onUpdate");

        const auto skipUpdate = [&](bool missing, RGB oldColor, RGB newColor, int warningIndex) {
            setTexel(bytes, 0, newColor);
            call(loaded, "addUpdateRange", {0, 4});
            const auto range = ranges.get("0");
            const auto beforeUploads = backend.getInfo().textureUploads;
            const auto beforeCallbacks = callbacks.get("calls").toNumber();
            if (missing) loaded.set("image", JSValue{});
            else image.set("complete", false);
            loaded.set("needsUpdate", true);
            const auto skippedVersion = loaded.get("version");
            draw(scene, oldColor, missing ? "Undefined image keeps the previous pixels" :
                                           "Incomplete image keeps the previous pixels");
            require(warnings.get("length").strictEquals(warningIndex + 1) &&
                        warnings.get(JSValue(warningIndex)).strictEquals(missing ? undefinedWarning : incompleteWarning),
                    "A skipped loader image emits its readiness warning once");

            if (missing) loaded.set("image", image);
            else image.set("complete", true);
            require(loaded.get("version").sameValue(skippedVersion), "Assigning the image does not increment version");
            draw(scene, oldColor, "A valid image at the same skipped version stays cached");
            require(backend.getInfo().textureUploads == beforeUploads &&
                        callbacks.get("calls").strictEquals(beforeCallbacks) &&
                        warnings.get("length").strictEquals(warningIndex + 1) &&
                        loaded.get("updateRanges").sameValue(ranges) && ranges.get("length").strictEquals(1) &&
                        ranges.get("0").sameValue(range),
                    "Skipped and cached draws leave uploads, onUpdate, and the pending range intact");

            loaded.set("needsUpdate", true);
            draw(scene, newColor, "A new version uploads the now ready loader image");
            require(backend.getInfo().textureUploads == beforeUploads + 1 &&
                        callbacks.get("calls").strictEquals(beforeCallbacks + 1) &&
                        warnings.get("length").strictEquals(warningIndex + 1) &&
                        loaded.get("updateRanges").sameValue(ranges) && ranges.get("length").strictEquals(0),
                    "The ready version uploads once, clears the range in place and invokes onUpdate once");
        };
        skipUpdate(true, red, blue, 0);
        skipUpdate(false, blue, magenta, 1);

        auto missing = nativeDataTextureConstructor().construct({makeData(red), 1, 1});
        const auto missingScene = sampleTexture(missing);
        const auto missingImage = missing.get("image");
        const auto missingCallbacks = trackUpdates(missing);
        call(missing, "addUpdateRange", {0, 4});
        missing.set("image", JSValue{});
        missing.set("needsUpdate", true);
        const auto missingVersion = missing.get("version");
        const auto beforeMissing = backend.getInfo().textureUploads;
        expectTypeError(missingScene, "A fresh positive version without an image fails during size tracking", "reading 'width'");
        require(warnings.get("length").strictEquals(3) && warnings.get("2").strictEquals(undefinedWarning) &&
                    backend.getInfo().textureUploads == beforeMissing && missingCallbacks.get("calls").strictEquals(0) &&
                    missing.get("updateRanges").get("length").strictEquals(1),
                "A first undefined image warns, skips upload and onUpdate, and retains its range");
        missing.set("image", missingImage);
        draw(missingScene, red, "Replacing a fresh missing image uploads at the same version");
        require(missing.get("version").sameValue(missingVersion) && backend.getInfo().textureUploads == beforeMissing + 1 &&
                    missingCallbacks.get("calls").strictEquals(1) && warnings.get("length").strictEquals(3),
                "Retry after a missing image uploads once and invokes onUpdate without a version increment");

        auto incomplete = nativeDataTextureConstructor().construct({makeData(blue), 1, 1});
        const auto incompleteScene = sampleTexture(incomplete);
        auto incompleteImage = incomplete.get("image");
        const auto incompleteCallbacks = trackUpdates(incomplete);
        call(incomplete, "addUpdateRange", {0, 4});
        incompleteImage.set("complete", false);
        incomplete.set("needsUpdate", true);
        const auto incompleteVersion = incomplete.get("version");
        const auto beforeIncomplete = backend.getInfo().textureUploads;
        expectTypeError(incompleteScene, "A fresh incomplete image has no GPU binding", "reading 'mipLevelCount'");
        require(warnings.get("length").strictEquals(4) && warnings.get("3").strictEquals(incompleteWarning),
                "A first incomplete image warns before binding fails");
        incompleteImage.set("complete", true);
        require(incomplete.get("version").sameValue(incompleteVersion), "Completing the image does not increment version");
        expectTypeError(incompleteScene, "The cached incomplete version still has no GPU binding", "reading 'mipLevelCount'");
        require(warnings.get("length").strictEquals(4) && backend.getInfo().textureUploads == beforeIncomplete &&
                    incompleteCallbacks.get("calls").strictEquals(0) && incomplete.get("updateRanges").get("length").strictEquals(1),
                "The incomplete version warns once, skips upload and onUpdate, and retains its range");
        incomplete.set("needsUpdate", true);
        draw(incompleteScene, blue, "An incremented version uploads the completed image");
        require(backend.getInfo().textureUploads == beforeIncomplete + 1 && incompleteCallbacks.get("calls").strictEquals(1) &&
                    warnings.get("length").strictEquals(4),
                "Recovery from an incomplete version uploads once and invokes onUpdate");

        auto nullable = nativeDataTextureConstructor().construct({makeData(blue), 1, 1});
        const auto nullScene = sampleTexture(nullable);
        const auto nullImage = nullable.get("image");
        const auto nullCallbacks = trackUpdates(nullable);
        call(nullable, "addUpdateRange", {0, 4});
        nullable.set("image", JSValue(nullptr));
        nullable.set("needsUpdate", true);
        const auto nullVersion = nullable.get("version");
        const auto beforeNull = backend.getInfo().textureUploads;
        expectTypeError(nullScene, "Null image throws before a positive version is cached");
        require(warnings.get("length").strictEquals(4) && backend.getInfo().textureUploads == beforeNull &&
                    nullCallbacks.get("calls").strictEquals(0) && nullable.get("updateRanges").get("length").strictEquals(1),
                "Null image skips warnings, uploads and onUpdate, and leaves the range intact");
        nullable.set("image", nullImage);
        draw(nullScene, blue, "A valid replacement for null can upload at the same version");
        require(nullable.get("version").sameValue(nullVersion) && backend.getInfo().textureUploads == beforeNull + 1 &&
                    nullCallbacks.get("calls").strictEquals(1),
                "Retry after null uploads and invokes onUpdate without a version increment");

        auto uninitialized = nativeDataTextureConstructor().construct({makeData(red), 1, 1});
        uninitialized.set("image", JSValue{});
        const auto uninitializedScene = sampleTexture(uninitialized);
        const auto uninitializedCallbacks = trackUpdates(uninitialized);
        call(uninitialized, "addUpdateRange", {0, 4});
        const auto beforeUninitialized = backend.getInfo().textureUploads;
        expectTypeError(uninitializedScene, "A first version zero draw without an image fails during size tracking", "reading 'width'");
        draw(uninitializedScene, black, "Retrying version zero without an image samples the cached placeholder");
        expectPixel(backend.readPixels(), 0, green, "An uncovered pixel distinguishes the clear from the cached placeholder");
        require(uninitialized.get("version").strictEquals(0) && uninitialized.get("image").isUndefined() &&
                    warnings.get("length").strictEquals(4) && backend.getInfo().textureUploads == beforeUninitialized &&
                    uninitializedCallbacks.get("calls").strictEquals(0) && uninitialized.get("updateRanges").get("length").strictEquals(1),
                "The version zero retry retains the range and skips readiness warnings, uploads and onUpdate");

        auto placeholder = nativeDataTextureConstructor().construct({makeData(red), 1, 1});
        const auto placeholderScene = sampleTexture(placeholder);
        const auto placeholderCallbacks = trackUpdates(placeholder);
        const auto beforePlaceholder = backend.getInfo().textureUploads;
        require(placeholder.get("version").strictEquals(0), "The default image requires a version zero texture");
        draw(placeholderScene, black, "A version zero texture samples the default image");
        expectPixel(backend.readPixels(), 0, green, "An uncovered pixel distinguishes the clear from the default image");
        placeholder.set("image", JSValue{});
        placeholder.set("needsUpdate", true);
        draw(placeholderScene, black, "A missing image keeps the existing default binding");
        require(warnings.get("length").strictEquals(5) && warnings.get("4").strictEquals(undefinedWarning) &&
                    backend.getInfo().textureUploads == beforePlaceholder && placeholderCallbacks.get("calls").strictEquals(0),
                "The version zero placeholder remains usable without uploading the missing image or invoking onUpdate");

        auto measured = nativeDataTextureConstructor().construct({makeData(red), 1, 1});
        const auto measuredScene = sampleTexture(measured);
        const auto measuredCallbacks = trackUpdates(measured);
        measured.set("needsUpdate", true);
        draw(measuredScene, red, "The image is uploaded before a dimension getter fails");

        auto incompleteImageWithThrowingWidth = JSValue::object();
        const auto widthError = JSValue::object();
        JSPropertyDescriptor widthGetter;
        widthGetter.getter = JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                throw JSThrownValue(captures.at(0));
            }, {widthError});
        incompleteImageWithThrowingWidth.defineProperty("width", widthGetter);
        auto imageReads = JSValue::object();
        imageReads.set("complete", 0);
        JSPropertyDescriptor completeGetter;
        completeGetter.getter = JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                auto reads = captures.at(0);
                reads.set("complete", reads.get("complete").toNumber() + 1);
                return false;
            }, {imageReads});
        incompleteImageWithThrowingWidth.defineProperty("complete", completeGetter);
        const auto beforeWidthWarnings = warnings.get("length");
        const auto beforeWidthUploads = backend.getInfo().textureUploads;
        const auto measuredRanges = measured.get("updateRanges");
        call(measured, "addUpdateRange", {0, 4});
        const auto measuredRange = measuredRanges.get("0");
        measured.set("image", incompleteImageWithThrowingWidth);
        measured.set("needsUpdate", true);
        const auto measuredVersion = measured.get("version");
        bool caughtWidthError = false;
        try {
            renderer.render(measuredScene, camera);
        } catch (const JSThrownValue& error) {
            require(error.value.sameValue(widthError), "The original width getter error propagates unchanged");
            caughtWidthError = true;
        }
        require(caughtWidthError, "The width getter throws before the incomplete image check");
        expectPixel(backend.readPixels(), size / 2, red, "A failed dimension read retains the previous pixels");
        require(imageReads.get("complete").strictEquals(0) && warnings.get("length").sameValue(beforeWidthWarnings) &&
                    backend.getInfo().textureUploads == beforeWidthUploads && measuredCallbacks.get("calls").strictEquals(1) &&
                    measured.get("updateRanges").sameValue(measuredRanges) && measuredRanges.get("length").strictEquals(1) &&
                    measuredRanges.get("0").sameValue(measuredRange),
                "A failed dimension read skips readiness, upload and onUpdate and retains the original range");

        auto replacementImage = JSValue::object();
        replacementImage.set("width", 1);
        replacementImage.set("height", 1);
        replacementImage.set("data", makeData(blue));
        measured.set("image", replacementImage);
        draw(measuredScene, blue, "A valid replacement uploads after a dimension error at the same version");
        require(measured.get("version").sameValue(measuredVersion) && warnings.get("length").sameValue(beforeWidthWarnings) &&
                    backend.getInfo().textureUploads == beforeWidthUploads + 1 && measuredCallbacks.get("calls").strictEquals(2) &&
                    measuredRanges.get("length").strictEquals(0),
                "The same version retry uploads once, clears its range and invokes onUpdate");

        auto markedDuringMeasurement = nativeDataTextureConstructor().construct({makeData(yellow), 1, 1});
        const auto markedScene = sampleTexture(markedDuringMeasurement);
        const auto markedCallbacks = trackUpdates(markedDuringMeasurement);
        auto markedImage = markedDuringMeasurement.get("image");
        JSPropertyDescriptor widthMarksUpdate;
        widthMarksUpdate.getter = JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                auto texture = captures.at(0);
                if (texture.get("version").strictEquals(0)) texture.set("needsUpdate", true);
                return 1;
            }, {markedDuringMeasurement});
        markedImage.defineProperty("width", widthMarksUpdate);
        call(markedDuringMeasurement, "addUpdateRange", {0, 4});
        const auto beforeMarkedUploads = backend.getInfo().textureUploads;
        require(markedDuringMeasurement.get("version").strictEquals(0),
                "The first size read starts with a version zero texture");
        draw(markedScene, yellow, "A size getter that marks a texture for update uploads in the first draw");
        require(markedDuringMeasurement.get("version").strictEquals(1) &&
                    backend.getInfo().textureUploads == beforeMarkedUploads + 1 && markedCallbacks.get("calls").strictEquals(1),
                "The first draw uploads the version set by the size getter and invokes onUpdate once");
        draw(markedScene, yellow, "The next draw uses the cached version set by the size getter");
        require(backend.getInfo().textureUploads == beforeMarkedUploads + 1 && markedCallbacks.get("calls").strictEquals(1),
                "The cached version skips a second upload and onUpdate");
    } catch (...) {
        ThreeUtils::setConsoleFunction(previousConsole);
        throw;
    }
    ThreeUtils::setConsoleFunction(previousConsole);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runTextureMap(WebGPURenderer& renderer, const JSValue& camera) {
    const auto bytes = nativeGlobalBinding("Uint8Array").construct({16});
    setTexel(bytes, 0, red);
    setTexel(bytes, 1, green);
    setTexel(bytes, 2, blue);
    setTexel(bytes, 3, yellow);
    auto map = nativeDataTextureConstructor().construct({bytes, 2, 2});
    auto uploads = JSValue::object();
    uploads.set("count", 0);
    map.set("onUpdate", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        require(args.size() == 1 && args[0].strictEquals(receiver), "Texture onUpdate received the wrong texture");
        auto stats = captures[0];
        stats.set("count", stats.get("count").toNumber() + 1);
        return {};
    }, {uploads}));
    map.set("needsUpdate", true);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("map", map);
    const auto scene = textureScene(material);

    renderer.render(scene, camera);
    auto pixels = renderer.vulkanBackend().readPixels();
    // PlaneGeometry uses v=1 at the top. DataTexture uploads row zero as v=0.
    expectPixel(pixels, 12, 12, blue, "DataTexture top left");
    expectPixel(pixels, 36, 12, yellow, "DataTexture top right");
    expectPixel(pixels, 12, 36, red, "DataTexture bottom left");
    expectPixel(pixels, 36, 36, green, "DataTexture bottom right");
    require(uploads.get("count").strictEquals(1), "Initial DataTexture upload did not call onUpdate once");

    setTexel(bytes, 2, magenta);
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 12, 12, blue, "DataTexture without needsUpdate");
    require(uploads.get("count").strictEquals(1), "DataTexture uploaded again without a new version");

    map.set("needsUpdate", true);
    renderer.render(scene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 12, magenta, "DataTexture after needsUpdate");
    expectPixel(pixels, 36, 12, yellow, "Unchanged DataTexture texel after upload");

    map.set("flipY", true);
    map.set("needsUpdate", true);
    renderer.render(scene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 12, red, "DataTexture top left after flipY");
    expectPixel(pixels, 36, 12, green, "DataTexture top right after flipY");
    expectPixel(pixels, 12, 36, magenta, "DataTexture bottom left after flipY");
    expectPixel(pixels, 36, 36, yellow, "DataTexture bottom right after flipY");
    require(uploads.get("count").strictEquals(3), "DataTexture did not upload once per changed version");

    call(map, "dispose");
    setTexel(bytes, 0, blue);
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 12, 12, blue, "DataTexture uploaded again after dispose");
    require(uploads.get("count").strictEquals(4), "DataTexture reinitialization did not call onUpdate");
}

void runTextureLoad(WebGPURenderer& renderer, const JSValue& camera) {
    const auto makeImage = [](RGB first, RGB second) {
        const auto bytes = nativeGlobalBinding("Uint8Array").construct({8});
        setTexel(bytes, 0, first);
        setTexel(bytes, 1, second);
        auto image = nativeDataTextureConstructor().construct({bytes, 2, 1});
        image.set("minFilter", LinearFilter);
        image.set("magFilter", LinearFilter);
        image.set("needsUpdate", true);
        return image;
    };
    const auto coords = nativeTSLBase().get("ivec2").call({}, {1, 0});
    auto load = nativeTextureNodeBinding("textureLoad").call({}, {makeImage(red, green), coords});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", load);
    const auto scene = textureScene(material);

    renderer.render(scene, camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 12, green, "textureLoad at fixed texel (1, 0)");
    expectPixel(pixels, 36, 36, green, "textureLoad across the quad");

    load.set("value", makeImage(blue, magenta));
    renderer.render(scene, camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, magenta, "textureLoad after replacing its texture");
}

void runTextureFilterChange(WebGPURenderer& renderer, const JSValue& camera) {
    const auto bytes = nativeGlobalBinding("Uint8Array").construct({8});
    setTexel(bytes, 0, red);
    setTexel(bytes, 1, blue);
    auto texture = nativeDataTextureConstructor().construct({bytes, 2, 1});
    const auto uv = nativeTSLBaseBinding("vec2").call({}, {.5, .5});
    const auto sample = nativeTextureNodeBinding("texture").call({}, {texture, uv});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", sample);
    const auto scene = textureScene(material);

    // Keep the scene, material, and texture node on the same render object when changing the texture.
    const auto draw = [&](double filter, RGB expected, const char* label) {
        texture.set("minFilter", filter);
        texture.set("magFilter", filter);
        texture.set("needsUpdate", true);
        renderer.render(scene, camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, expected, label, 1);
    };
    draw(NearestFilter, blue, "Nearest sample before changing the filters");
    draw(LinearFilter, {128, 0, 128}, "Linear sample after changing the filters");
    draw(NearestFilter, blue, "Nearest sample after restoring the filters");
}

void runSampledDataFormats(WebGPURenderer& renderer, const JSValue& camera) {
    // Read halfway between two texels using the same filters as the DFG lookup texture.
    const auto uv = nativeTSLBaseBinding("vec2").call({}, {.5, .5});
    const auto vec4 = nativeTSLBaseBinding("vec4");
    struct Case {
        const char* name;
        const char* array;
        double format, type;
        std::vector<double> components;
        RGB expected;
    };
    const std::vector<Case> cases{
        {"RG16F linear", "Uint16Array", RGFormat, HalfFloatType, {0xb800, 0x3400, 0x3c00, 0x3a00}, {64, 128, 255}},
        {"RGBA16F linear", "Uint16Array", RGBAFormat, HalfFloatType,
         {0xb800, 0x3400, 0x3000, 0x3400, 0x3c00, 0x3a00, 0x3600, 0x3800}, {64, 128, 96}},
        {"R16F linear", "Uint16Array", RedFormat, HalfFloatType, {0x3800, 0x3c00}, {191, 191, 191}},
        {"RG8 linear", "Uint8Array", RGFormat, UnsignedByteType, {16, 128, 64, 192}, {40, 160, 255}},
        // The backend lacks float32-filterable, so filtered sample() reads the second texel.
        {"RG32F unfilterable", "Float32Array", RGFormat, FloatType, {0, 0, .75, .25}, {191, 64, 255}},
    };
    for (const auto& row : cases) {
        // Use a view into a larger array so an upload that ignores byteOffset reads the guard word.
        auto backing = nativeGlobalBinding(row.array).construct({double(row.components.size() + 1)});
        for (std::size_t i = 0; i < row.components.size(); ++i)
            backing.set(JSValue(double(i + 1)), row.components[i]);
        const auto data = call(backing, "subarray", {1});
        auto image = nativeDataTextureConstructor().construct({data, 2, 1, row.format, row.type});
        image.set("minFilter", LinearFilter);
        image.set("magFilter", LinearFilter);
        image.set("needsUpdate", true);
        const auto sample = nativeTextureNodeBinding("texture").call({}, {image, uv});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        // Read alpha as a color channel. TSL treats RedFormat as a scalar, so each swizzle returns R.
        material.set("fragmentNode", vec4.call({}, {sample.get("r"), sample.get("g"), sample.get("a"), 1}));
        renderer.render(textureScene(material), camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, row.expected, row.name, 1);
        if (row.format == RGBAFormat) {
            material.set("fragmentNode", vec4.call({}, {sample.get("rgb"), 1}));
            material.set("needsUpdate", true);
            renderer.render(textureScene(material), camera);
            expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {64, 128, 64}, "RGBA16F blue component", 1);
        }
    }
    // First texel of the pinned 16x16 lookup table contains half words 0x30b5 and 0x3ad1.
    const auto firstCenter = nativeTSLBaseBinding("float").call({}, {0.5 / 16});
    auto parameters = JSValue::object();
    parameters.set("roughness", firstCenter);
    parameters.set("dotNV", firstCenter);
    const auto dfg = nativeDFGLUT().call({}, {parameters});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", vec4.call({}, {dfg, 0, 1}));
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {38, 217, 0}, "Pinned physical DFG lookup", 1);
}

void runComputeTexture(WebGPURenderer& renderer, const JSValue& camera) {
    const auto inputBytes = nativeGlobalBinding("Uint8Array").construct({16});
    setTexel(inputBytes, 0, red);
    setTexel(inputBytes, 1, green);
    setTexel(inputBytes, 2, blue);
    setTexel(inputBytes, 3, yellow);
    auto input = nativeDataTextureConstructor().construct({inputBytes, 2, 2});
    input.set("needsUpdate", true);

    auto output = nativeStorageTextureConstructor().construct({2, 2});
    output.set("minFilter", NearestFilter);
    output.set("magFilter", NearestFilter);
    const auto write = nativeTSLBase().get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto index = nativeIndexNodeBinding("instanceIndex");
            const auto xy = nativeTSLBase().get("uvec2").call({}, {call(index, "mod", {2}), call(index, "div", {2})});
            const auto rgba = nativeTextureNodeBinding("textureLoad").call({}, {captures[0], xy});
            const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {captures[1], xy, rgba});
            call(store, "toWriteOnly");
            return {};
        }, {input, output})});
    auto workgroupSize = JSValue::array();
    call(workgroupSize, "push", {4});
    auto compute = call(write.call(), "compute", {4, workgroupSize});

    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", nativeTextureNodeBinding("texture").call({}, {output}));
    const auto scene = textureScene(material);
    auto& backend = renderer.vulkanBackend();
    const auto version = output.get("version");

    renderer.compute(compute);
    const auto pipelines = backend.getInfo().computePipelines;
    renderer.render(scene, camera);
    auto pixels = backend.readPixels();
    expectPixel(pixels, 12, 12, blue, "StorageTexture top left after compute");
    expectPixel(pixels, 36, 12, yellow, "StorageTexture top right after compute");
    expectPixel(pixels, 12, 36, red, "StorageTexture bottom left after compute");
    expectPixel(pixels, 36, 36, green, "StorageTexture bottom right after compute");

    setTexel(inputBytes, 1, black);
    setTexel(inputBytes, 2, magenta);
    input.set("needsUpdate", true);
    renderer.compute(compute);
    renderer.render(scene, camera);
    pixels = backend.readPixels();
    expectPixel(pixels, 12, 12, magenta, "StorageTexture top left after second compute");
    expectPixel(pixels, 36, 12, yellow, "StorageTexture top right after second compute");
    expectPixel(pixels, 12, 36, red, "StorageTexture bottom left after second compute");
    expectPixel(pixels, 36, 36, black, "StorageTexture bottom right after second compute");
    require(backend.getInfo().computePipelines == pipelines, "Refreshing the input rebuilt the compute pipeline");
    require(output.get("version").strictEquals(version), "GPU writes changed the StorageTexture version");

    auto events = JSValue::object();
    events.set("disposals", 0);
    call(output, "addEventListener", {"dispose", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto counters = captures[0];
            counters.set("disposals", counters.get("disposals").toNumber() + 1);
            return {};
        }, {events})});
    call(output, "setSize", {2, 2});
    require(events.get("disposals").strictEquals(0), "Unchanged StorageTexture size dispatched dispose");

    const auto attribute = nativeStorageBufferAttributeConstructor().construct(
        {1, 4, nativeGlobalBinding("Float32Array")});
    const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "vec4", 1});
    const auto read = nativeTSLBase().get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto texture = nativeStorageTextureNodeBinding("storageTexture").call({}, {captures[0]});
            const auto readOnly = call(texture, "toReadOnly");
            const auto texel = nativeTSLBase().get("ivec2").call({}, {0, 1});
            call(call(captures[1], "element", {0}), "assign", {call(readOnly, "load", {texel})});
            return {};
        }, {output, result})});
    renderer.compute(call(read.call(), "compute", {1}));
    const auto values = nativeGlobalBinding("Float32Array").construct({await(renderer.getArrayBufferAsync(attribute))});
    require(values.get("0").strictEquals(1) && values.get("1").strictEquals(0) &&
                values.get("2").strictEquals(1) && values.get("3").strictEquals(1),
            "Read-only storage image did not read back the last magenta write");

    call(output, "setSize", {1, 1});
    require(events.get("disposals").strictEquals(1), "Changing StorageTexture size did not dispatch dispose");
    setTexel(inputBytes, 0, green);
    input.set("needsUpdate", true);
    compute.set("count", 1);
    renderer.compute(compute);
    renderer.render(scene, camera);
    pixels = backend.readPixels();
    expectPixel(pixels, 12, 12, green, "Resized StorageTexture top left");
    expectPixel(pixels, 36, 36, green, "Resized StorageTexture bottom right");
}

void runComputeTextureMipmaps(WebGPURenderer& renderer, const JSValue& camera) {
    const auto bytes = nativeGlobalBinding("Uint8Array").construct({8});
    setTexel(bytes, 0, black);
    setTexel(bytes, 1, red);
    auto input = nativeDataTextureConstructor().construct({bytes, 2, 1});
    input.set("minFilter", LinearFilter);
    input.set("magFilter", LinearFilter);
    input.set("needsUpdate", true);

    auto output = nativeStorageTextureConstructor().construct({2, 2});
    output.set("minFilter", LinearMipmapLinearFilter);
    output.set("generateMipmaps", true);
    const auto tsl = nativeTSLBase();
    const auto textureLevel = nativeTextureNodeBinding("textureLevel");
    const auto write = tsl.get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto tsl = nativeTSLBase();
            const auto index = nativeIndexNodeBinding("instanceIndex");
            const auto x = call(index, "mod", {2});
            const auto y = call(index, "div", {2});
            const auto texel = tsl.get("uvec2").call({}, {x, y});
            const auto column = tsl.get("float").call({}, {x});
            // The two output columns sample at 0.375 and 0.625, between input texel centers.
            const auto u = call(call(column, "mul", {.25}), "add", {.375});
            const auto uv = tsl.get("vec2").call({}, {u, .5});
            const auto rgba = captures[2].call({}, {captures[0], uv, 0});
            const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {captures[1], texel, rgba});
            call(store, "toWriteOnly");
            return {};
        }, {input, output, textureLevel})});
    const auto compute = call(write.call(), "compute", {4});

    auto mip = nativeUniformFactory().call({}, {0, "float"});
    const auto uv = tsl.get("vec2").call({}, {.25, .25});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", textureLevel.call({}, {output, uv, mip}));
    const auto scene = textureScene(material);
    auto& backend = renderer.vulkanBackend();

    renderer.compute(compute);
    renderer.render(scene, camera);
    expectPixel(backend.readPixels(), 24, 24, {64, 0, 0}, "Linear compute sample at mip 0", 1);

    mip.set("value", 1);
    renderer.render(scene, camera);
    expectPixel(backend.readPixels(), 24, 24, {128, 0, 0}, "Generated mip 1 after compute", 1);

    setTexel(bytes, 1, blue);
    input.set("needsUpdate", true);
    renderer.compute(compute);
    renderer.render(scene, camera);
    expectPixel(backend.readPixels(), 24, 24, {0, 0, 128}, "Regenerated mip 1 after the next compute", 1);
}

void runExplicitStorageMipLevels(WebGPURenderer& renderer, const JSValue& camera) {
    auto texture = nativeStorageTextureConstructor().construct({2, 2});
    texture.set("generateMipmaps", true);
    texture.set("mipmapsAutoUpdate", false);
    texture.set("minFilter", NearestMipmapNearestFilter);
    texture.set("magFilter", NearestFilter);

    const auto tsl = nativeTSLBase();
    const auto writeMip = [&](int level, RGB color) {
        const auto rgba = tsl.get("vec4").call({}, {color[0] / 255.0, color[1] / 255.0, color[2] / 255.0, 1});
        const auto write = tsl.get("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                const auto index = nativeIndexNodeBinding("instanceIndex");
                const auto texel = nativeTSLBase().get("uvec2").call({}, {call(index, "mod", {2}), call(index, "div", {2})});
                const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {captures[0], texel, captures[1]});
                call(store, "toWriteOnly");
                call(store, "setMipLevel", {captures[2]});
                return {};
            }, {texture, rgba, level})});
        return call(write.call(), "compute", {level == 0 ? 4 : 1});
    };
    renderer.compute(writeMip(0, red));
    renderer.compute(writeMip(1, blue));

    auto mip = nativeUniformFactory().call({}, {0, "float"});
    const auto uv = tsl.get("vec2").call({}, {.25, .25});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", nativeTextureNodeBinding("textureLevel").call({}, {texture, uv, mip}));
    const auto scene = textureScene(material);
    const auto expectMip = [&](int level, RGB color, const char* sample) {
        mip.set("value", level);
        renderer.render(scene, camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, color, sample);
    };
    expectMip(0, red, "Base level after writing mip 1");
    expectMip(1, blue, "Explicit mip 1 after compute");
    renderer.compute(writeMip(0, green));
    expectMip(0, green, "Base level after its second write");
    expectMip(1, blue, "Explicit mip 1 survives a base level write");

    const auto attribute = nativeStorageBufferAttributeConstructor().construct({2, 4, nativeGlobalBinding("Float32Array")});
    const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "vec4", 2});
    const auto read = tsl.get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto texel = nativeTSLBase().get("ivec2").call({}, {0, 0});
            const auto getUniformHash = JSValue::function(+[](const JSValue& node, const Args&, const Args&) -> JSValue {
                return node.get("value").get("uuid").toString() + ":" + node.get("access").toString() + ":" +
                    node.get("mipLevel").toString();
            });
            for (int level = 0; level < 2; ++level) {
                const auto image = nativeStorageTextureNodeBinding("storageTexture").call({}, {captures[0]});
                call(image, "toReadOnly");
                call(image, "setMipLevel", {level});
                auto load = call(image, "load", {texel});
                // As in VXGIVolume, separate the bindings by view instead of merging by texture UUID.
                load.set("getUniformHash", getUniformHash);
                call(call(captures[1], "element", {level}), "assign", {load});
            }
            return {};
        }, {texture, result})});
    renderer.compute(call(read.call(), "compute", {1}));
    const auto rgba = nativeGlobalBinding("Float32Array").construct({await(renderer.getArrayBufferAsync(attribute))});
    constexpr std::array expected{0, 1, 0, 1, 0, 0, 1, 1};
    for (std::size_t i = 0; i < expected.size(); ++i)
        require(rgba.get(JSValue(i)).strictEquals(expected[i]), "Storage loads did not read distinct mip views");

    const auto invalid = writeMip(2, yellow);
    bool rejected = false;
    try {
        renderer.compute(invalid);
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "A nonexistent storage mip level was accepted");
}

void runGraphicsStorageTextures(WebGPURenderer& renderer, const JSValue& camera) {
    auto texture = nativeStorageTextureConstructor().construct({2, 2});
    texture.set("generateMipmaps", true);
    texture.set("mipmapsAutoUpdate", false);
    texture.set("minFilter", NearestMipmapNearestFilter);

    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto coords = tsl.get("ivec2").call({}, {0, 0});
    const auto writeMip = [&](int mip, const JSValue& value) {
        const auto write = tsl.get("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                const auto store = nativeStorageTextureNodeBinding("textureStore").call({},
                    {captures[0], captures[1], captures[2]});
                call(store, "toWriteOnly");
                call(store, "setMipLevel", {captures[3]});
                return {};
            }, {texture, coords, value, mip})});
        renderer.compute(call(write.call(), "compute", {1}));
    };
    writeMip(0, vec4.call({}, {1, 0, 0, 1}));
    writeMip(1, vec4.call({}, {0, 1, 0, 1}));

    const auto image = nativeStorageTextureNodeBinding("storageTexture").call({}, {texture});
    call(image, "toReadOnly");
    call(image, "setMipLevel", {1});
    const auto load = call(image, "load", {coords});
    auto fragmentMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    fragmentMaterial.set("fragmentNode", load);
    renderer.render(textureScene(fragmentMaterial), camera);
    auto& backend = renderer.vulkanBackend();
    expectPixel(backend.readPixels(), 24, green, "Fragment storage load at mip 1");

    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({.4, .8});
    const auto mesh = quad(geometry, load, .1, 0, 0);
    auto material = mesh.get("material");
    const auto offset = tsl.get("vec3").call({}, {call(load.get("g"), "mul", {.45}), 0, 0});
    material.set("positionNode", call(nativePositionBinding("positionLocal"), "add", {offset}));
    call(scene, "add", {mesh});

    renderer.render(scene, camera);
    auto pixels = backend.readPixels();
    expectPixel(pixels, 34, green, "Vertex storage load at mip 1 shifted the mesh right");
    expectPixel(pixels, 24, black, "Original mesh center after the storage load shifted it");

    writeMip(1, vec4.call({}, {0, 0, 1, 1}));
    renderer.render(scene, camera);
    pixels = backend.readPixels();
    expectPixel(pixels, 24, blue, "Both graphics stages read the updated storage mip");
    expectPixel(pixels, 34, black, "Vertex storage load removed the shift");

    const auto output = nativeStorageTextureConstructor().construct({size, size});
    const auto writeFragment = tsl.get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto pixel = nativeTSLBase().get("ivec2").call({}, {nativeScreenNodeBinding("screenCoordinate")});
            const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {captures[0], pixel, captures[1]});
            call(store, "toWriteOnly");
            return captures[1];
        }, {output, vec4.call({}, {1, 0, 1, 1})})});
    auto writeMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    writeMaterial.set("fragmentNode", writeFragment.call());
    bool rejected = false;
    try {
        renderer.render(textureScene(writeMaterial), camera);
    } catch (const std::invalid_argument& error) {
        rejected = std::string_view(error.what()).find("storage textures are read-only") != std::string_view::npos;
    }
    require(rejected, "Fragment shader accepted a writable storage texture");
}

void runStorageTextureFormats(WebGPURenderer& renderer, const JSValue& camera) {
    struct FormatCase {
        const char* name;
        int format;
        int type;
        const char* internalFormat;
        std::array<double, 4> expected;
        double tolerance = 0;
        bool reject = false;
    };
    constexpr FormatCase cases[] = {
        {"rgba8snorm", RGBAFormat, ByteType, nullptr, {-.5, 1, .25, .75}, .005},
        {"rgba16float", RGBAFormat, HalfFloatType, nullptr, {-.5, 1.5, .25, .75}},
        {"rgba32float", RGBAFormat, FloatType, nullptr, {-.5, 1.5, .25, .75}},
        {"rg32float", RGFormat, FloatType, nullptr, {-.5, 1.5, 0, 1}},
        // RedFormat loads a scalar, which the vec4 assignment broadcasts.
        {"r32float", RedFormat, FloatType, nullptr, {-.5, -.5, -.5, -.5}},
        {"matching r32float override", RedFormat, FloatType, "r32float", {-.5, -.5, -.5, -.5}},
        {"mismatched r32float override", RGBAFormat, UnsignedByteType, "r32float", {}, 0, true},
    };
    const auto tsl = nativeTSLBase();
    const auto rgba = tsl.get("vec4").call({}, {-.5, 1.5, .25, .75});
    const auto storeTexel = tsl.get("uvec2").call({}, {0, 0});
    const auto loadTexel = tsl.get("ivec2").call({}, {0, 0});
    for (const auto& test : cases) {
        auto texture = nativeStorageTextureConstructor().construct({1, 1});
        texture.set("format", test.format);
        texture.set("type", test.type);
        if (test.internalFormat) texture.set("internalFormat", test.internalFormat);

        const auto write = tsl.get("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, captures);
                call(store, "toWriteOnly");
                return {};
            }, {texture, storeTexel, rgba})});
        const auto compute = call(write.call(), "compute", {1});
        if (test.reject) {
            try {
                renderer.compute(compute);
            } catch (const std::invalid_argument&) {
                continue;
            }
            throw std::runtime_error("StorageTexture accepted an internalFormat that disagrees with the shader format");
        }
        renderer.compute(compute);

        const auto attribute = nativeStorageBufferAttributeConstructor().construct({1, 4, nativeGlobalBinding("Float32Array")});
        const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "vec4", 1});
        const auto read = tsl.get("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                const auto image = nativeStorageTextureNodeBinding("storageTexture").call({}, {captures[0]});
                call(image, "toReadOnly");
                call(call(captures[1], "element", {0}), "assign", {call(image, "load", {captures[2]})});
                return {};
            }, {texture, result, loadTexel})});
        renderer.compute(call(read.call(), "compute", {1}));
        const auto values = nativeGlobalBinding("Float32Array").construct({await(renderer.getArrayBufferAsync(attribute))});
        for (std::size_t channel = 0; channel < test.expected.size(); ++channel) {
            const double actual = values.get(JSValue(channel)).toNumber();
            if (!(std::abs(actual - test.expected[channel]) <= test.tolerance)) {
                throw std::runtime_error(std::string(test.name) + " channel " + std::to_string(channel) +
                    " expected " + std::to_string(test.expected[channel]) + ", got " + std::to_string(actual));
            }
        }

        if (test.format == RGBAFormat && test.type == FloatType) {
            const auto uv = tsl.get("vec2").call({}, {.5, .5});
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("fragmentNode", nativeTextureNodeBinding("textureLevel").call({}, {texture, uv, 0}));
            renderer.render(textureScene(material), camera);
            expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {0, 255, 64}, "RGBA32Float fragment sample", 1);
        }
    }
}

void runIntegerStorageTextureFormats(WebGPURenderer& renderer) {
    struct FormatCase {
        int format;
        int channels;
        const char* signedType;
        const char* unsignedType;
    };
    constexpr FormatCase formats[] = {
        {RedIntegerFormat, 1, "int", "uint"},
        {RGIntegerFormat, 2, "ivec2", "uvec2"},
        {RGBAIntegerFormat, 4, "ivec4", "uvec4"},
    };
    constexpr std::array<std::int64_t, 4> signedValues{-16777217, 2147483647, -2147483647, 33554435};
    constexpr std::array<std::int64_t, 4> unsignedValues{16777217, 4294967295LL, 2147483651LL, 33554437};
    const auto tsl = nativeTSLBase();
    const auto storeTexel = tsl.get("uvec2").call({}, {1, 0});
    const auto loadTexel = tsl.get("ivec2").call({}, {1, 0});
    const auto sampleUV = tsl.get("vec2").call({}, {.625, .5});

    for (const bool isUnsigned : {false, true}) {
        const auto& expected = isUnsigned ? unsignedValues : signedValues;
        const auto arrayCtor = nativeGlobalBinding(isUnsigned ? "Uint32Array" : "Int32Array");
        const auto scalarCtor = tsl.get(isUnsigned ? "uint" : "int");
        Args components;
        for (const auto value : expected) components.push_back(scalarCtor.call({}, {value}));
        const auto texelValue = tsl.get(isUnsigned ? "uvec4" : "ivec4").call({}, components);

        for (const auto& format : formats) {
            auto texture = nativeStorageTextureConstructor().construct({2, 1});
            texture.set("format", format.format);
            texture.set("type", isUnsigned ? UnsignedIntType : IntType);
            texture.set("generateMipmaps", false);
            const auto write = tsl.get("Fn").call({}, {JSValue::function(
                +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                    const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, captures);
                    call(store, "toWriteOnly");
                    return {};
                }, {texture, storeTexel, texelValue})});
            renderer.compute(call(write.call(), "compute", {1}));

            const auto attribute = nativeStorageBufferAttributeConstructor().construct({2, format.channels, arrayCtor});
            const auto elementType = isUnsigned ? format.unsignedType : format.signedType;
            const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, elementType, 2});
            const auto read = tsl.get("Fn").call({}, {JSValue::function(
                +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                    const auto image = nativeStorageTextureNodeBinding("storageTexture").call({}, {captures[0]});
                    call(image, "toReadOnly");
                    call(call(captures[1], "element", {0}), "assign", {call(image, "load", {captures[2]})});
                    return {};
                }, {texture, result, loadTexel})});
            renderer.compute(call(read.call(), "compute", {1}));
            const auto sample = tsl.get("Fn").call({}, {JSValue::function(
                +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                    const auto sample = nativeTextureNodeBinding("texture").call({}, {captures[0], captures[2]});
                    call(call(captures[1], "element", {1}), "assign", {sample});
                    return {};
                }, {texture, result, sampleUV})});
            renderer.compute(call(sample.call(), "compute", {1}));

            const auto values = arrayCtor.construct({await(renderer.getArrayBufferAsync(attribute))});
            require(values.get("length").strictEquals(2 * format.channels), "Integer texture readback has the wrong length");
            for (int i = 0; i < 2 * format.channels; ++i) {
                const auto value = expected[i % format.channels];
                const auto actual = values.get(JSValue(i));
                if (!actual.strictEquals(value)) {
                    throw std::runtime_error(std::string(elementType) +
                        (i < format.channels ? " storage load" : " texture sample") + " channel " +
                        std::to_string(i % format.channels) + " expected " + std::to_string(value) + ", got " + actual.toString());
                }
            }
        }
    }

    auto mismatched = nativeStorageTextureConstructor().construct({1, 1});
    mismatched.set("format", RedIntegerFormat);
    mismatched.set("type", IntType);
    mismatched.set("internalFormat", "r32uint");
    const auto attribute = nativeStorageBufferAttributeConstructor().construct({1, 1, nativeGlobalBinding("Int32Array")});
    const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "int", 1});
    const auto sample = tsl.get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto sample = nativeTextureNodeBinding("texture").call({}, {captures[0], captures[2]});
            call(call(captures[1], "element", {0}), "assign", {sample});
            return {};
        }, {mismatched, result, sampleUV})});
    bool rejected = false;
    try {
        renderer.compute(call(sample.call(), "compute", {1}));
    } catch (const std::invalid_argument& error) {
        rejected = std::string_view(error.what()).find("sampled component type") != std::string_view::npos;
    }
    require(rejected, "An unsigned storage texture was accepted as a signed sampled image");
}

void runLayeredStorageTextures(WebGPURenderer& renderer, const JSValue& camera) {
    constexpr int width = 5, height = 3, depth = 4;
    struct Texel {
        int mip, x, y, z;
        RGB color;
    };
    const auto tsl = nativeTSLBase();
    for (const bool isArray : {false, true}) {
        auto texture = (isArray ? nativeStorageArrayTextureConstructor() : nativeStorage3DTextureConstructor())
            .construct({width, height, depth});
        texture.set("generateMipmaps", true);
        texture.set("mipmapsAutoUpdate", false);
        texture.set("minFilter", LinearMipmapNearestFilter);
        const auto storageTexture = isArray ? nativeStorageTextureNodeBinding("storageTexture")
                                            : nativeStorageTexture3DNodeBinding("storageTexture3D");
        // An array retains all layers at mip 1. A 3D mip halves its depth.
        const Texel texels[] = {{0, 4, 2, 0, red}, {0, 4, 2, 3, green}, {1, 1, 0, isArray ? 3 : 1, blue}};
        const auto writeMip = [&](const Texel& texel, bool fill = false) {
            const int mipWidth = width >> texel.mip;
            JSValue coords;
            if (fill) {
                const auto index = nativeIndexNodeBinding("instanceIndex");
                coords = tsl.get("uvec2").call({}, {call(index, "mod", {mipWidth}), call(index, "div", {mipWidth})});
            } else {
                coords = isArray ? tsl.get("uvec2").call({}, {texel.x, texel.y})
                                 : tsl.get("uvec3").call({}, {texel.x, texel.y, texel.z});
            }
            const auto& color = texel.color;
            const auto value = tsl.get("vec4").call({}, {color[0] / 255.0, color[1] / 255.0, color[2] / 255.0, 1});
            const auto write = tsl.get("Fn").call({}, {JSValue::function(
                +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                    auto image = captures[0].call({}, {captures[1]});
                    if (!captures[5].isNull()) image = call(image, "depth", {captures[5]});
                    call(image, "setMipLevel", {captures[4]});
                    const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {image, captures[2], captures[3]});
                    call(store, "toWriteOnly");
                    return {};
                }, {storageTexture, texture, coords, value, texel.mip, isArray ? JSValue(texel.z) : JSValue(nullptr)})});
            return call(write.call(), "compute", {fill ? mipWidth * (height >> texel.mip) : 1});
        };
        for (const auto& texel : texels) renderer.compute(writeMip(texel));

        const auto attribute = nativeStorageBufferAttributeConstructor().construct({1, 4, nativeGlobalBinding("Float32Array")});
        const auto result = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "vec4", 1});
        const auto expectStorage = [&](const Texel& texel) {
            const auto coords = isArray ? tsl.get("ivec2").call({}, {texel.x, texel.y})
                                        : tsl.get("ivec3").call({}, {texel.x, texel.y, texel.z});
            const auto read = tsl.get("Fn").call({}, {JSValue::function(
                +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                    auto image = captures[0].call({}, {captures[1]});
                    if (!captures[5].isNull()) image = call(image, "depth", {captures[5]});
                    call(image, "setMipLevel", {captures[4]});
                    call(image, "toReadOnly");
                    const auto value = call(image, "load", {captures[3]});
                    call(call(captures[2], "element", {0}), "assign", {value});
                    return {};
                }, {storageTexture, texture, result, coords, texel.mip, isArray ? JSValue(texel.z) : JSValue(nullptr)})});
            renderer.compute(call(read.call(), "compute", {1}));
            const auto values = nativeGlobalBinding("Float32Array").construct({await(renderer.getArrayBufferAsync(attribute))});
            const auto& color = texel.color;
            require(values.get("0").strictEquals(color[0] / 255.0) &&
                        values.get("1").strictEquals(color[1] / 255.0) &&
                        values.get("2").strictEquals(color[2] / 255.0) && values.get("3").strictEquals(1),
                    isArray ? "Storage load read the wrong array layer or mip" : "Storage load read the wrong 3D texel or mip");
        };

        const auto expectSample = [&](const Texel& texel, const char* label) {
            const double u = (texel.x + .5) / (width >> texel.mip);
            const double v = (texel.y + .5) / (height >> texel.mip);
            JSValue fragment;
            if (isArray) {
                const auto uv = tsl.get("vec2").call({}, {u, v});
                const auto sample = nativeTextureNodeBinding("textureLevel").call({}, {texture, uv, texel.mip});
                fragment = call(sample, "depth", {texel.z});
            } else {
                const double w = (texel.z + .5) / (depth >> texel.mip);
                const auto uvw = tsl.get("vec3").call({}, {u, v, w});
                fragment = nativeTexture3DNodeBinding("texture3DLevel").call({}, {texture, uvw, texel.mip});
            }
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("fragmentNode", fragment);
            renderer.render(textureScene(material), camera);
            expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, texel.color, label);
        };
        for (const auto& texel : texels) {
            expectStorage(texel);
            expectSample(texel, isArray ? "StorageArrayTexture fragment sample" : "Storage3DTexture fragment sample");
        }

        if (isArray) {
            renderer.compute(writeMip({0, 0, 0, 0, red}, true));
            renderer.compute(writeMip({0, 0, 0, 3, green}, true));
            renderer.compute(writeMip({1, 0, 0, 0, yellow}, true));
            renderer.compute(writeMip({1, 0, 0, 3, blue}, true));
            texture.set("mipmapsAutoUpdate", true);
            expectSample({1, 1, 0, 0, yellow}, "Array mip 1 retains its explicit color on layer 0");
            expectSample({1, 1, 0, 3, blue}, "Array mip 1 retains its explicit color on layer 3");

            // A read-only storage binding marks the mip chain for regeneration by the next sampled binding.
            expectStorage({0, 0, 0, 0, red});
            expectSample({1, 1, 0, 0, red}, "Regenerated array mip 1 on layer 0 after read-only storage use");
            expectSample({1, 1, 0, 3, green}, "Regenerated array mip 1 on layer 3 after read-only storage use");
        }

        const auto invalid = writeMip({3, 0, 0, 0, yellow});
        bool rejected = false;
        try {
            renderer.compute(invalid);
        } catch (const std::out_of_range&) {
            rejected = true;
        }
        require(rejected, isArray ? "Array texture accepted mip 3" : "3D texture accepted mip 3");
    }
}

void runMultipleRenderTargets(WebGPURenderer& renderer, const JSValue& camera) {
    const auto tsl = nativeTSLBase();
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("colorNode", tsl.get("vec3").call({}, {1, 0, 0}));
    const auto scene = nativeSceneConstructor().construct();
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, .8}), material});
    call(mesh.get("position"), "set", {.1, .5, 0});
    call(scene, "add", {mesh});
    auto outputs = JSValue::object();
    // The attachment order differs from the declaration order.
    outputs.set("auxColor", tsl.get("vec4").call({}, {0, 1, 0, 1}));
    outputs.set("output", nativePropertyNodeBinding("output"));
    const auto mrt = nativeMRTNodeBinding("mrt").call({}, {outputs});
    call(mrt, "setClearColor", {"auxColor", 0x0000ff});

    const std::array<std::array<std::uint32_t, 2>, 3> targets{{{0, 0}, {4, 0}, {4, 2}}};
    for (const auto& [samples, layer] : targets) {
        auto options = JSValue::object();
        options.set("count", 2);
        options.set("samples", samples);
        options.set("depth", layer + 1);
        const auto target = nativeRenderTargetConstructor().construct({size, size, options});
        const auto attachments = target.get("textures");
        attachments.get("0").set("name", "output");
        attachments.get("1").set("name", "auxColor");

        renderer.setMRT(mrt).setRenderTarget(target, layer);
        require(renderer.getMRT().strictEquals(mrt) && renderer.getRenderTarget().strictEquals(target),
                "Renderer did not retain the active MRT and render target");
        renderer.render(scene, camera);
        renderer.setMRT(nullptr).setRenderTarget(nullptr);

        const auto expectAttachment = [&](const JSValue& renderTarget, std::uint32_t index, std::uint32_t row, RGB color) {
            const auto bytes = await(renderer.readRenderTargetPixelsAsync(renderTarget, size / 2, row, 1, 1, index, layer));
            if (!bytes.get("length").strictEquals(4) || !bytes.get("0").strictEquals(color[0]) ||
                !bytes.get("1").strictEquals(color[1]) || !bytes.get("2").strictEquals(color[2]) ||
                !bytes.get("3").strictEquals(255)) {
                throw std::runtime_error("Incorrect MRT attachment " + std::to_string(index) +
                                         " with samples=" + std::to_string(samples) + " and layer=" + std::to_string(layer));
            }
        };
        expectAttachment(target, 0, size / 4, red);
        expectAttachment(target, 1, size / 4, green);
        expectAttachment(target, 1, size * 3 / 4, blue);

        if (samples == 0) {
            const auto reordered = nativeRenderTargetConstructor().construct({size, size, options});
            reordered.get("textures").get(JSValue(0u)).set("name", "auxColor");
            reordered.get("textures").get(JSValue(1u)).set("name", "output");
            renderer.setMRT(mrt).setRenderTarget(reordered);
            renderer.render(scene, camera);
            expectAttachment(reordered, 0, size / 4, green);
            expectAttachment(reordered, 1, size / 4, red);

            Color previousColor;
            renderer.getClearColor(previousColor);
            const auto previousAlpha = renderer.getClearAlpha();
            renderer.setClearColor(Color(0, 1, 0));
            renderer.setMRT(mrt).setRenderTarget(target, layer);
            renderer.clearColor();
            expectAttachment(target, 0, size / 4, green);
            expectAttachment(target, 1, size / 4, black);
            renderer.setMRT(nullptr).setRenderTarget(nullptr);
            renderer.setClearColor(previousColor, previousAlpha);
        }

        renderer.render(scene, camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 12, red, "Default framebuffer after clearing MRT state");
    }
}

void runMultipleRenderTargetBlending(WebGPURenderer& renderer, const JSValue& camera) {
    auto options = JSValue::object();
    options.set("count", 2);
    const auto target = nativeRenderTargetConstructor().construct({size, size, options});
    const auto attachments = target.get("textures");
    attachments.get("0").set("name", "output");
    attachments.get("1").set("name", "auxColor");

    const auto tsl = nativeTSLBase();
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("colorNode", tsl.get("vec3").call({}, {1, 0, 0}));
    material.set("transparent", true);
    material.set("opacity", .5);
    const auto scene = textureScene(material);
    auto outputs = JSValue::object();
    outputs.set("output", nativePropertyNodeBinding("output"));
    outputs.set("auxColor", tsl.get("vec4").call({}, {0, 1, 0, .5}));
    const auto mrt = nativeMRTNodeBinding("mrt").call({}, {outputs});
    renderer.setMRT(mrt).setRenderTarget(target);

    const auto expectAttachment = [&](std::uint32_t index, RGB expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, size / 2, size / 2, 1, 1, index));
        require(bytes.get("length").strictEquals(4), "Unexpected MRT blend readback length");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            require(std::abs(bytes.get(JSValue(channel)).toNumber() - expected[channel]) <= 1, message);
        }
    };

    renderer.render(scene, camera);
    expectAttachment(0, {128, 0, 0}, "MRT output did not inherit the transparent material's blending");
    expectAttachment(1, green, "MRT auxiliary output did not overwrite its destination");

    call(mrt, "setBlendMode", {"auxColor", nativeBlendModeConstructor().construct({NormalBlending})});
    renderer.render(scene, camera);
    expectAttachment(0, {128, 0, 0}, "Changing auxiliary blending changed the primary output");
    expectAttachment(1, {0, 128, 0}, "MRT auxiliary output did not use the new BlendMode");
    renderer.setMRT(nullptr).setRenderTarget(nullptr);
}

void runMultipleRenderTargetBlendConstants(WebGPURenderer& renderer, const JSValue& camera) {
    auto options = JSValue::object();
    options.set("count", 2);
    const auto target = nativeRenderTargetConstructor().construct({size, size, options});
    target.get("textures").get("0").set("name", "output");
    target.get("textures").get("1").set("name", "auxColor");

    const auto tsl = nativeTSLBase();
    auto outputs = JSValue::object();
    outputs.set("output", nativePropertyNodeBinding("output"));
    outputs.set("auxColor", tsl.get("vec4").call({}, {1, 1, 1, 1}));
    const auto mrt = nativeMRTNodeBinding("mrt").call({}, {outputs});
    auto auxiliary = nativeBlendModeConstructor().construct({CustomBlending});
    auxiliary.set("blendSrc", ConstantColorFactor);
    auxiliary.set("blendDst", ZeroFactor);
    auxiliary.set("blendSrcAlpha", ConstantAlphaFactor);
    auxiliary.set("blendDstAlpha", ZeroFactor);
    call(mrt, "setBlendMode", {"auxColor", auxiliary});
    renderer.setMRT(mrt).setRenderTarget(target);

    auto seedMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    seedMaterial.set("blending", CustomBlending);
    seedMaterial.set("blendSrc", OneFactor);
    seedMaterial.set("blendDst", ZeroFactor);
    call(seedMaterial.get("blendColor"), "setRGB", {.25, .5, .75});
    seedMaterial.set("blendAlpha", .375);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("colorNode", tsl.get("vec3").call({}, {0, 0, 1}));

    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({.5, .8});
    const auto seedGeometry = nativePlaneGeometryConstructor().construct({.5, .8});
    auto seed = nativeMeshConstructor().construct({seedGeometry, seedMaterial});
    auto reader = nativeMeshConstructor().construct({geometry, material});
    call(seed.get("position"), "set", {-.4, 0, 0});
    call(reader.get("position"), "set", {.6, 0, 0});
    reader.set("renderOrder", 1);
    call(scene, "add", {seed, reader});

    const auto expectAttachment = [&](std::uint32_t index, const std::array<int, 4>& expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 36, size / 2, 1, 1, index));
        require(bytes.get("length").strictEquals(4), "Unexpected MRT blend constant readback length");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            require(std::abs(bytes.get(JSValue(channel)).toNumber() - expected[channel]) <= 1, message);
        }
    };

    renderer.render(scene, camera);
    expectAttachment(1, {64, 128, 191, 96}, "MRT auxiliary did not inherit the preceding draw's blend constants");

    call(seedGeometry, "setDrawRange", {0, 0});
    call(seedMaterial.get("blendColor"), "setRGB", {.75, .25, .5});
    seedMaterial.set("blendAlpha", .625);
    renderer.render(scene, camera);
    expectAttachment(1, {191, 64, 128, 159}, "A zero-vertex draw did not set the MRT blend constants");

    seed.set("visible", false);
    renderer.render(scene, camera);
    expectAttachment(0, {0, 0, 255, 255}, "The second draw did not render in the next frame");
    expectAttachment(1, {0, 0, 0, 0}, "MRT auxiliary retained blend constants from the previous render");
    renderer.setMRT(nullptr).setRenderTarget(nullptr);
}

void runRenderTargetMipLevel(WebGPURenderer& renderer, const JSValue& camera) {
    auto options = JSValue::object();
    options.set("minFilter", NearestMipmapNearestFilter);
    options.set("magFilter", NearestFilter);
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto texture = target.get("texture");
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto vec4 = nativeTSLBase().get("vec4");

    const auto baseScene = nativeSceneConstructor().construct();
    call(baseScene, "add", {quad(geometry, vec4.call({}, {1, 0, 0, 1}), .1, 0, 0)});
    renderer.setRenderTarget(target);
    renderer.render(baseScene, camera);

    const auto mipScene = nativeSceneConstructor().construct();
    const auto nearQuad = quad(geometry, vec4.call({}, {0, 1, 0, 1}), .1, .5, 0);
    const auto farQuad = quad(geometry, vec4.call({}, {0, 0, 1, 1}), .1, -.5, 1);
    call(mipScene, "add", {nearQuad, farQuad});
    // At mip 1, the viewport keeps its origin and shrinks to 6 x 4.
    call(target.get("viewport"), "set", {2, 1, 12, 8});
    renderer.setRenderTarget(target, 0, 1);
    renderer.render(mipScene, camera);

    const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 4, 3, 1, 1));
    require(bytes.get("length").strictEquals(4) && bytes.get("0").strictEquals(255) &&
            bytes.get("1").strictEquals(0) && bytes.get("2").strictEquals(0) && bytes.get("3").strictEquals(255),
            "Reading the target while mip 1 is active did not return the preserved mip 0");

    renderer.setRenderTarget(nullptr);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", nativeTextureNodeBinding("textureLevel").call({}, {texture, JSValue(), 1}));
    renderer.render(textureScene(material), camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 45, 24, green, "Mip 1 viewport and depth buffer");
    expectPixel(pixels, 9, 24, black, "Mip 1 viewport retained its x origin");
    expectPixel(pixels, 45, 2, black, "Mip 1 viewport used the scaled height");

    // WebGPU regenerates the chain from mip 0 even after rendering to mip 1.
    auto targetTexture = texture;
    targetTexture.set("mipmapsAutoUpdate", true);
    renderer.setRenderTarget(target, 0, 1);
    renderer.render(mipScene, camera);
    renderer.setRenderTarget(nullptr);
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 45, 24, red, "Automatic regeneration replaced the written mip");
    expectPixel(renderer.vulkanBackend().readPixels(), 9, 2, red, "Regeneration filled the whole mip from level zero");
}

void runRenderTargetDepthTexture(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    auto depthTexture = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    depthTexture.set("compareFunction", LessEqualCompare);
    auto options = JSValue::object();
    options.set("depthTexture", depthTexture);
    auto target = nativeRenderTargetConstructor().construct({16, 12, options});

    const auto vec4 = nativeTSLBase().get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({.9, 1.8});
    const auto fragment = vec4.call({}, {1, 1, 1, 1});
    const auto left = quad(geometry, fragment, -.4, 2, 0);
    const auto right = quad(geometry, fragment, .6, 0, 1);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {left, right});

    const auto writeDepth = [&] {
        renderer.setRenderTarget(target);
        renderer.render(scene, camera);
        renderer.setRenderTarget(nullptr);
    };
    writeDepth();

    const auto texture = nativeTextureNodeBinding("texture");
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", vec4.call({}, {texture.call({}, {depthTexture}), 0, 0, 1}));
    renderer.render(textureScene(material), camera);
    auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 24, {64, 0, 0}, "Direct depth sample at .25", 1);
    expectPixel(pixels, 36, 24, {191, 0, 0}, "Direct depth sample at .75", 1);

    auto reference = nativeUniformFactory().call({}, {.5, "float"});
    const auto comparison = call(texture.call({}, {depthTexture}), "compare", {reference});
    auto compareMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    compareMaterial.set("fragmentNode", vec4.call({}, {0, comparison, 0, 1}));
    const auto compareScene = textureScene(compareMaterial);
    renderer.render(compareScene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, black, "LessEqualCompare fails when the reference is farther away");
    expectPixel(pixels, 36, green, "LessEqualCompare passes when the reference is closer");

    call(target, "setSize", {10, 8});
    left.get("position").set("z", 2.5);
    right.get("position").set("z", 2);
    writeDepth();
    reference.set("value", .25);
    renderer.render(compareScene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, black, "LessEqualCompare sampled the new depth after resize");
    expectPixel(pixels, 36, green, "LessEqualCompare passes at equal depth after resize");

    const auto replacement = nativeDepthTextureConstructor().construct({10, 8, FloatType});
    target.set("depthTexture", replacement);
    renderer.object().set("autoClear", false);
    renderer.setRenderTarget(target);
    renderer.render(nativeSceneConstructor().construct(), camera);
    renderer.setRenderTarget(nullptr);
    renderer.object().set("autoClear", true);
    const auto preserved = await(renderer.readRenderTargetPixelsAsync(target, 2, 4, 1, 1));
    require(preserved.get("0").strictEquals(255), "Replacing the depth attachment lost rendered color");
}

void runRenderTargetDepthTextureMip(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto depth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    auto options = JSValue::object();
    options.set("depthTexture", depth);
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, 1.8});
    const auto mesh = quad(geometry, vec4.call({}, {1, 0, 0, 1}), -.4, 2, 0);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});

    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto left = load.call({}, {depth, tsl.get("ivec2").call({}, {2, 2})});
    const auto right = load.call({}, {depth, tsl.get("ivec2").call({}, {6, 2})});
    material.set("fragmentNode", vec4.call({}, {left, right, 0, 1}));
    const auto sampleScene = textureScene(material);
    const auto verifyDepth = [&](std::uint32_t height, RGB expected, double version) {
        const auto image = depth.get("image");
        require(image.get("width").strictEquals(8) && image.get("height").strictEquals(height),
                "Explicit depth dimensions must match the selected color mip");
        require(depth.get("version").strictEquals(version), "Depth texture version differs from three.js");
        renderer.setRenderTarget(nullptr);
        renderer.render(sampleScene, camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, expected, "Explicit depth texture at color mip", 1);
    };

    const auto initialVersion = depth.get("version").toNumber();
    renderer.setRenderTarget(target, 0, 1);
    renderer.render(scene, camera);
    verifyDepth(6, {64, 255, 0}, initialVersion + 2);

    renderer.setRenderTarget(target);
    bool rejected = false;
    try {
        renderer.render(scene, camera);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "Switching mip must reject incompatible explicit depth dimensions");
    require(depth.get("image").get("height").strictEquals(6), "Changing mip resized existing depth");

    call(target, "setSize", {32, 20});
    require(target.get("depthTexture").strictEquals(depth), "Resize replaced the explicit depth object");
    require(depth.get("image").get("height").strictEquals(6), "Resize allocated depth before rendering");
    const auto resizeVersion = depth.get("version").toNumber();
    mesh.get("position").set("z", 1);
    renderer.setRenderTarget(target, 0, 2);
    renderer.render(scene, camera);
    verifyDepth(5, {128, 255, 0}, resizeVersion + 2);
}

void runImplicitDepthTextureSampling(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    auto options = JSValue::object();
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto other = nativeRenderTargetConstructor().construct({16, 12, options});

    const auto vec4 = nativeTSLBaseBinding("vec4");
    const auto mesh = quad(nativePlaneGeometryConstructor().construct({2, 2}), vec4.call({}, {1}), .1, 0, 0);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    const auto depth = [&](const JSValue& owner, unsigned mip) {
        return VulkanNodeRender::getTargetDepthTexture(renderer.vulkanBackend(), owner, mip);
    };
    const auto write = [&](const JSValue& owner, unsigned mip, double z) {
        mesh.get("position").set("z", z);
        renderer.setRenderTarget(owner, 0, mip);
        renderer.render(scene, camera);
        renderer.setRenderTarget(nullptr);
        return depth(owner, mip);
    };
    const auto texel = nativeTSLBaseBinding("ivec2").call({}, {2, 2});
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto sample = [&](const JSValue& base, const JSValue& mip, const JSValue& second, RGB expected, const char* label) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {
            load.call({}, {base, texel}), load.call({}, {mip, texel}), load.call({}, {second, texel}), 1}));
        renderer.render(textureScene(material), camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, expected, label, 1);
    };

    const auto base = write(target, 0, 2);
    const auto otherBase = write(other, 0, 0);
    const auto mip = write(target, 1, 1);
    require(base.isObject() && mip.isObject() && otherBase.isObject() &&
            !base.strictEquals(mip) && !base.strictEquals(otherBase), "Implicit depth textures must belong to each target and mip");
    require(mip.get("image").get("width").strictEquals(8) && mip.get("image").get("height").strictEquals(6),
            "Implicit depth texture must use the selected mip dimensions");
    sample(base, mip, otherBase, {64, 128, 191}, "Independent GPU depth samples from two targets and two mips");

    require(write(target, 0, 2.5).strictEquals(base) && depth(target, 1).strictEquals(mip),
            "Selecting the base mip again must reuse both depth textures");
    sample(base, mip, otherBase, {32, 128, 191}, "Base mip update preserves the other mip and target");

    call(target, "setSize", {20, 16});
    require(depth(target, 0).isNull() && depth(target, 1).isNull(), "Resize must invalidate this target's implicit mip cache");
    const auto resizedMip = write(target, 1, -.5);
    const auto resizedBase = write(target, 0, 1);
    require(!resizedMip.strictEquals(mip) && !resizedBase.strictEquals(base) && depth(other, 0).strictEquals(otherBase),
            "Resize must replace only the resized target's depth textures");
    require(resizedMip.get("image").get("width").strictEquals(10) && resizedMip.get("image").get("height").strictEquals(8),
            "Resized implicit depth texture must reflect the mip dimensions");
    sample(resizedBase, resizedMip, otherBase, {128, 223, 191}, "Reallocated depth mips and unchanged second target");
}

void runMultisampledRenderTargetDepthTexture(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto depthTexture = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    auto options = JSValue::object();
    options.set("depthTexture", depthTexture);
    options.set("samples", 4);
    options.set("resolveColorBuffer", false);
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});

    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, 1.8});
    call(scene, "add", {quad(geometry, vec4.call({}, {1, 1, 1, 1}), -.4, 2, 0)});
    renderer.setRenderTarget(target);
    renderer.render(scene, camera);
    renderer.setRenderTarget(nullptr);

    // The ordinary depth read uses sample 0 as well as the explicit integer texel load.
    const auto sample = nativeTextureNodeBinding("texture").call({}, {depthTexture});
    const auto coords = tsl.get("ivec2").call({}, {3, 5});
    const auto load = nativeTextureNodeBinding("textureLoad").call({}, {depthTexture, coords});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", vec4.call({}, {sample, load, 0, 1}));
    renderer.render(textureScene(material), camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 24, {64, 64, 0}, "MSAA sample 0 from a written depth texel", 1);
    expectPixel(pixels, 36, 24, {255, 64, 0}, "MSAA sample 0 from cleared depth and a fixed written texel", 1);
}

void runManualClear(WebGPURenderer& renderer) {
    auto runtime = renderer.object();
    const auto previousTarget = renderer.getRenderTarget();
    const auto previousFace = renderer.getActiveCubeFace();
    const auto previousMip = renderer.getActiveMipmapLevel();
    const auto previousAutoClear = runtime.get("autoClear");
    const auto previousColor = call(runtime, "getClearColor", {nativeColorConstructor().construct()});
    const auto previousAlpha = call(runtime, "getClearAlpha");
    const auto previousDepth = call(runtime, "getClearDepth");
    runtime.set("autoClear", false);

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto nearScene = nativeSceneConstructor().construct();
    const auto farScene = nativeSceneConstructor().construct();
    call(nearScene, "add", {quad(geometry, vec4.call({}, {1, 0, 0, 1}), .1, 2, 0)});
    call(farScene, "add", {quad(geometry, vec4.call({}, {0, 0, 1, 1}), .1, 1, 0)});

    const auto expectTarget = [&](const JSValue& target, std::uint32_t layer, RGB expected,
                                  int alpha, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 8, 6, 1, 1, 0, layer));
        require(bytes.get("length").strictEquals(4), "Unexpected manual clear readback length");
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
            require(std::abs(bytes.get(JSValue(channel)).toNumber() - expected[channel]) <= 1, message);
        require(std::abs(bytes.get("3").toNumber() - alpha) <= 1, message);
    };

    auto options = JSValue::object();
    options.set("depthTexture", nativeDepthTextureConstructor().construct({16, 12, FloatType}));
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto retainedDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    const auto clearedDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    renderer.setRenderTarget(target);
    call(runtime, "setClearColor", {0x00ff00, 1});
    call(runtime, "setClearDepth", {.625});
    require(call(runtime, "getClearDepth").strictEquals(.625), "Clear depth getter lost the configured depth");
    const auto previousReversedDepth = runtime.get("reversedDepthBuffer");
    runtime.set("reversedDepthBuffer", true);
    require(renderer.getClearDepth() == .375, "Reversed depth must return one minus the configured clear depth");
    runtime.set("reversedDepthBuffer", previousReversedDepth);
    call(runtime, "clear");
    expectTarget(target, 0, green, 255, "Manual clear initializes a target without autoClear");

    renderer.render(nearScene, camera);
    expectTarget(target, 0, red, 255, "Near draw passes the manually cleared depth");
    call(runtime, "setClearAlpha", {.5});
    require(call(runtime, "getClearAlpha").strictEquals(.5), "Clear alpha getter lost the configured alpha");
    call(runtime, "clearColor");
    renderer.render(farScene, camera);
    expectTarget(target, 0, green, 128, "Color-only clear changes RGBA and preserves depth");
    renderer.copyFramebufferToTexture(retainedDepth);

    call(runtime, "clearDepth");
    expectTarget(target, 0, green, 128, "Depth-only clear preserves RGBA");
    renderer.copyFramebufferToTexture(clearedDepth);
    renderer.render(farScene, camera);
    expectTarget(target, 0, blue, 255, "Far draw passes after depth-only clear");

    renderer.setRenderTarget(nullptr);
    const auto defaultDepth = nativeDepthTextureConstructor().construct({size, size});
    call(runtime, "clearDepth");
    renderer.copyFramebufferToTexture(defaultDepth);
    call(runtime, "setClearAlpha", {1});
    call(runtime, "clearColor");
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, green, "Manual color clear reaches the default framebuffer");
    const auto texel = tsl.get("ivec2").call({}, {8, 6});
    const auto screenTexel = tsl.get("ivec2").call({}, {size / 2, size / 2});
    const auto textureLoad = nativeTextureNodeBinding("textureLoad");
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("depthTest", false);
    material.set("fragmentNode", vec4.call({}, {textureLoad.call({}, {retainedDepth, texel}),
        textureLoad.call({}, {clearedDepth, texel}), textureLoad.call({}, {defaultDepth, screenTexel}), 1}));
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), size / 2, size / 2, {64, 159, 159},
        "GPU samples retained depth and manually cleared target and default depth", 1);

    auto arrayOptions = JSValue::object();
    arrayOptions.set("depth", 3);
    arrayOptions.set("samples", 4);
    arrayOptions.set("depthBuffer", false);
    const auto array = nativeRenderTargetConstructor().construct({16, 12, arrayOptions});
    renderer.setRenderTarget(array, 0);
    renderer.render(nearScene, camera);
    renderer.setRenderTarget(array, 2);
    renderer.render(farScene, camera);
    call(runtime, "clearColor");
    expectTarget(array, 2, green, 255, "Manual clear resolves MSAA color to the selected layer");
    expectTarget(array, 0, red, 255, "Manual MSAA clear preserves the other array layer");

    call(runtime, "setClearColor", {previousColor, previousAlpha});
    call(runtime, "setClearDepth", {previousDepth});
    runtime.set("autoClear", previousAutoClear);
    renderer.setRenderTarget(previousTarget, previousFace, previousMip);
}

void runFirstRenderTargetDepthInitialization(WebGPURenderer& renderer) {
    auto runtime = renderer.object();
    const auto previousTarget = renderer.getRenderTarget();
    const auto previousFace = renderer.getActiveCubeFace();
    const auto previousMip = renderer.getActiveMipmapLevel();
    const auto autoClear = runtime.get("autoClear");
    const auto autoClearColor = runtime.get("autoClearColor");
    const auto autoClearDepth = runtime.get("autoClearDepth");
    const auto previousDepth = renderer.getClearDepth();
    const auto previousAlpha = renderer.getClearAlpha();
    Color previousColor;
    renderer.getClearColor(previousColor);
    runtime.set("autoClearColor", false);
    renderer.setClearColor(Color(0, 1, 0));
    renderer.setClearDepth(.625);

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto half = nativePlaneGeometryConstructor().construct({1, 2});
    const auto full = nativePlaneGeometryConstructor().construct({2, 2});
    const auto splitScene = nativeSceneConstructor().construct();
    // Depths .25 and .75 on the left and right straddle the clear depth of .625.
    call(splitScene, "add", {quad(half, vec4.call({}, {1, 0, 0, 1}), -.4, 2, 0),
                             quad(half, vec4.call({}, {0, 0, 1, 1}), .6, 0, 1)});
    const auto middleScene = nativeSceneConstructor().construct();
    call(middleScene, "add", {quad(full, vec4.call({}, {0, 1, 0, 1}), .1, 1, 0)});

    const auto expectHalves = [&](const JSValue& target, RGB left, RGB right, const char* message) {
        const auto width = static_cast<std::uint32_t>(target.get("width").toNumber());
        const auto height = static_cast<std::uint32_t>(target.get("height").toNumber());
        const auto expect = [&](std::uint32_t x, RGB expected) {
            const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, x, height / 2, 1, 1));
            require(bytes.get("length").strictEquals(4), "Unexpected first depth readback length");
            for (std::size_t channel = 0; channel < expected.size(); ++channel)
                require(bytes.get(JSValue(channel)).strictEquals(expected[channel]), message);
        };
        expect(width / 4, left);
        expect(width * 3 / 4, right);
    };

    for (const auto globalAutoClear : {false, true}) {
        runtime.set("autoClear", globalAutoClear);
        runtime.set("autoClearDepth", !globalAutoClear);
        const auto target = nativeRenderTargetConstructor().construct({16, 12});
        renderer.setRenderTarget(target);
        renderer.render(splitScene, camera);
        expectHalves(target, red, black, globalAutoClear ? "Disabled autoClearDepth must initialize fresh target depth"
                                                         : "Disabled autoClear must initialize fresh target depth");
        renderer.render(middleScene, camera);
        expectHalves(target, red, green, "Subsequent draws must preserve the first render's depth");

        if (globalAutoClear) {
            call(target, "setSize", {24, 16});
            renderer.render(splitScene, camera);
            expectHalves(target, red, black, "Resize must reinitialize depth for the next draw");
        } else {
            call(target, "dispose");
            renderer.render(splitScene, camera);
            expectHalves(target, red, black, "Dispose must reinitialize depth for the next draw");
        }
    }

    runtime.set("autoClear", false);
    const auto colorCleared = nativeRenderTargetConstructor().construct({16, 12});
    renderer.setRenderTarget(colorCleared);
    renderer.clearColor();
    renderer.render(splitScene, camera);
    expectHalves(colorCleared, green, green, "Manual color clear skips automatic first depth initialization");
    renderer.clearDepth();
    renderer.render(splitScene, camera);
    expectHalves(colorCleared, red, green, "Manual depth clear initializes the requested depth after a color-only clear");

    renderer.setClearColor(previousColor, previousAlpha);
    renderer.setClearDepth(previousDepth);
    runtime.set("autoClear", autoClear);
    runtime.set("autoClearColor", autoClearColor);
    runtime.set("autoClearDepth", autoClearDepth);
    renderer.setRenderTarget(previousTarget, previousFace, previousMip);
}

void expectFramebufferCopyFormatMismatch(WebGPURenderer& renderer, const JSValue& destination, const char* message) {
    const auto previousConsole = ThreeUtils::getConsoleFunction();
    const auto diagnostic = JSValue::object();
    ThreeUtils::setConsoleFunction(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        if (args.size() >= 2 && args[0].strictEquals("error") && args[1].toString().find("format") != std::string::npos) {
            auto state = captures[0];
            state.set("formatMismatch", true);
        }
        return {};
    }, {diagnostic}));
    try {
        renderer.copyFramebufferToTexture(destination);
    } catch (...) {
        ThreeUtils::setConsoleFunction(previousConsole);
        throw;
    }
    ThreeUtils::setConsoleFunction(previousConsole);
    require(diagnostic.get("formatMismatch").strictEquals(true), message);
}

void runSharedTextureVersionUpdate(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto target = nativeRenderTargetConstructor().construct({32, 16});
    renderer.setRenderTarget(target);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
    setTexel(bytes, 0, red);
    auto map = nativeDataTextureConstructor().construct({bytes, 1, 1});
    map.set("needsUpdate", true);
    const auto source = nativeTextureNodeBinding("texture").call({}, {map});
    auto left = quad(nativePlaneGeometryConstructor().construct({.82, 1.6}), source, -.5, 0, 1);
    auto right = quad(nativePlaneGeometryConstructor().construct({.82, 1.6}), source, .5, 0, 2);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {right, left});

    const auto expect = [&](std::uint32_t x, RGB color, const char* message) {
        const auto pixels = await(renderer.readRenderTargetPixelsAsync(target, x, 8, 1, 1));
        require(pixels.get("length").strictEquals(4), "Unexpected shared texture readback length");
        for (std::size_t channel = 0; channel < color.size(); ++channel)
            require(pixels.get(JSValue(channel)).strictEquals(color[channel]), message);
        require(pixels.get(3).strictEquals(255), message);
    };
    renderer.render(scene, camera);
    expect(8, red, "The left draw starts with the red texture");
    expect(24, red, "The right draw starts with the red texture");

    auto state = JSValue::object();
    left.set("onAfterRender", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("drewLeft", true);
        return {};
    }, {state}));
    right.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        require(captures[0].get("drewLeft").strictEquals(true), "The texture changes after the left draw");
        auto map = captures[1];
        setTexel(map.get("image").get("data"), 0, green);
        map.set("needsUpdate", true);
        return {};
    }, {state, map}));
    renderer.render(scene, camera);
    expect(24, green, "The right draw samples the updated shared texture");
    expect(8, green, "The already prepared left draw samples the updated shared texture");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runInitializedDepthTexture(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    const auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    auto outputOptions = JSValue::object();
    outputOptions.set("depthBuffer", false);
    const auto output = nativeRenderTargetConstructor().construct({16, 12, outputOptions});
    const auto tsl = nativeTSLBase();
    auto solidMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    solidMaterial.set("depthTest", false);
    solidMaterial.set("depthWrite", false);
    solidMaterial.set("fragmentNode", tsl.get("vec4").call({}, {1, 0, 1, 1}));
    auto solid = textureScene(solidMaterial);
    auto state = JSValue::object();
    state.set("submissions", 0);
    state.set("afterRender", 0);
    state.set("updates", 0);
    const auto increment = +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto count = captures[0];
        const auto key = captures[1];
        count.set(key, count.get(key).toNumber() + 1);
        return {};
    };
    solid.set("onAfterRender", JSValue::function(increment, {state, "afterRender"}));
    const auto makeDepthScene = [&](const JSValue& depth) {
        const auto sample = nativeTextureNodeBinding("texture").call({}, {depth, tsl.get("vec2").call({}, {.5})});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", tsl.get("vec4").call({}, {tsl.get("vec3").call({}, {sample}), 1}));
        return textureScene(material);
    };
    const auto expectPixel = [&](const JSValue& target, RGB expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 1, 1, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected initialized depth readback length");
        const auto r = bytes.get("0").toNumber();
        const auto g = bytes.get("1").toNumber();
        const auto b = bytes.get("2").toNumber();
        if (std::abs(r - expected[0]) > 1 || std::abs(g - expected[1]) > 1 ||
            std::abs(b - expected[2]) > 1 || !bytes.get("3").strictEquals(255))
            throw std::runtime_error(std::string(message) + ": got RGB " + std::to_string(r) + "," +
                                     std::to_string(g) + "," + std::to_string(b));
    };
    const auto expectDepth = [&](const JSValue& scene, std::uint8_t value, const char* message) {
        renderer.setRenderTarget(output);
        renderer.render(scene, camera);
        expectPixel(output, {value, value, value}, message);
    };
    const auto clearOwner = [&](const JSValue& target, double value, int color) {
        renderer.setRenderTarget(target);
        renderer.setClearDepth(value);
        call(renderer.object(), "setClearColor", {color, 1});
        renderer.clear();
    };
    const auto renderOwner = [&](const JSValue& target, double value) {
        renderer.setRenderTarget(target);
        renderer.setClearDepth(value);
        renderer.render(solid, camera);
    };

    const auto previousConsole = ThreeUtils::getConsoleFunction();
    ThreeUtils::setConsoleFunction(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        if (args.size() >= 2 && args[0].strictEquals("error") &&
            args[1].toString().find("Destroyed depth texture used in a render target submission") != std::string::npos) {
            auto counts = captures[0];
            counts.set("submissions", counts.get("submissions").toNumber() + 1);
        }
        return {};
    }, {state}));
    try {
        enum class UpdatedBy { Sample, Clear, Render };
        for (const auto updatedBy : {UpdatedBy::Sample, UpdatedBy::Clear, UpdatedBy::Render}) {
            auto depth = nativeDepthTextureConstructor().construct({5, 6, FloatType});
            auto options = JSValue::object();
            options.set("depthTexture", depth);
            const auto target = nativeRenderTargetConstructor().construct({5, 6, options});
            const auto scene = makeDepthScene(depth);
            call(depth, "addUpdateRange", {0, 1});
            const auto ranges = depth.get("updateRanges");
            depth.set("onUpdate", JSValue::function(increment, {state, "updates"}));
            const auto baseline = state.get("submissions").toNumber();
            const bool clearedFirst = updatedBy == UpdatedBy::Sample;
            if (clearedFirst) clearOwner(target, .75, 0xff0000);
            else renderOwner(target, .75);
            const RGB previousColor = clearedFirst ? RGB{255, 0, 0} : RGB{255, 0, 255};
            expectPixel(target, previousColor, "First pass wrote the owner's color");
            expectDepth(scene, 191, "The initial attachment and sampled depth share their contents");
            depth.set("needsUpdate", true);
            if (updatedBy == UpdatedBy::Clear) clearOwner(target, .25, 0x00ff00);
            if (updatedBy == UpdatedBy::Render) renderOwner(target, .25);
            expectDepth(scene, 0, "The updated depth texture samples a new zero-initialized image");
            require(state.get("submissions").strictEquals(baseline + (clearedFirst ? 0 : 1)),
                    "Only a target submission using the old view is rejected");
            clearOwner(target, .5, 0x00ff00);
            const auto afterRender = state.get("afterRender").toNumber();
            renderOwner(target, .625);
            require(state.get("afterRender").strictEquals(afterRender + 1),
                    "A rejected GPU submission still runs the render callbacks");
            require(state.get("submissions").strictEquals(baseline + (clearedFirst ? 2 : 3)),
                    "Clear and render both reject the destroyed cached attachment view");
            expectPixel(target, previousColor, "Rejected submissions preserve the previous target color");
            expectDepth(scene, 0, "Reusing a stale attachment cannot write to the replacement depth image");
            require(state.get("updates").strictEquals(0) && depth.get("updateRanges").strictEquals(ranges) &&
                    ranges.get("length").strictEquals(1), "Depth reallocation leaves texel upload callbacks and ranges alone");
            const auto rejected = state.get("submissions").toNumber();
            if (clearedFirst) call(target, "dispose");
            else call(target, "setSize", {9, 7});
            clearOwner(target, .875, 0x0000ff);
            expectPixel(target, {0, 0, 255}, "A recreated target writes its color again");
            expectDepth(scene, 223, "The recreated target writes the current depth image");
            require(state.get("submissions").strictEquals(rejected), "Target recreation clears the stale attachment view");
        }

        auto depth = nativeDepthTextureConstructor().construct({5, 6, FloatType});
        auto options = JSValue::object();
        options.set("depthTexture", depth);
        const auto target = nativeRenderTargetConstructor().construct({5, 6, options});
        const auto scene = makeDepthScene(depth);
        const auto baseline = state.get("submissions").toNumber();
        renderer.initRenderTarget(target);
        expectDepth(scene, 0, "Target allocation alone provides a zero-initialized depth image");
        depth.set("needsUpdate", true);
        clearOwner(target, .25, 0x00ff00);
        expectPixel(target, {0, 255, 0}, "The first submitted pass after init uses the current attachments");
        expectDepth(scene, 64, "An update before the first pass does not leave a stale view");
        require(state.get("submissions").strictEquals(baseline), "initRenderTarget does not cache a depth attachment view");

        for (const auto samples : {0, 1}) {
            auto depth = nativeDepthTextureConstructor().construct({5, 6, FloatType});
            auto options = JSValue::object();
            options.set("depthTexture", depth);
            options.set("samples", samples);
            auto target = nativeRenderTargetConstructor().construct({5, 6, options});
            const auto scene = makeDepthScene(depth);
            clearOwner(target, .75, 0xff0000);
            depth.set("needsUpdate", true);
            expectDepth(scene, 0, "Depth version update creates a new image before the sample count change");
            clearOwner(target, .25, 0x00ff00);
            expectPixel(target, {255, 0, 0}, "The old depth descriptor rejects clears at the original sample count");
            const auto rejected = state.get("submissions");
            const auto colorVersion = target.get("texture").get("version");
            const auto depthVersion = depth.get("version");
            target.set("samples", 1 - samples);
            clearOwner(target, .5, 0x0000ff);
            expectPixel(target, {0, 0, 255}, "Changing the requested samples takes a fresh depth view");
            expectDepth(scene, 128, "The refreshed descriptor clears the current depth image");
            require(state.get("submissions").strictEquals(rejected), "The refreshed descriptor is valid");
            require(target.get("texture").get("version").strictEquals(colorVersion) && depth.get("version").strictEquals(depthVersion),
                    "Changing between zero and one requested samples keeps the effective texture sample count");
        }
    } catch (...) {
        ThreeUtils::setConsoleFunction(previousConsole);
        throw;
    }
    ThreeUtils::setConsoleFunction(previousConsole);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runColdDepthTexture(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    const auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    auto outputOptions = JSValue::object();
    outputOptions.set("depthBuffer", false);
    const auto output = nativeRenderTargetConstructor().construct({16, 12, outputOptions});
    const auto tsl = nativeTSLBase();
    const auto sceneFor = [&](const JSValue& depth, bool comparison = false) {
        const auto sample = nativeTextureNodeBinding("texture").call({}, {depth, tsl.get("vec2").call({}, {.5})});
        const auto extent = nativeTextureSizeNodeBinding("textureSize").call({}, {sample});
        const auto normalize = [&](const char* axis) {
            return call(tsl.get("float").call({}, {extent.get(axis)}), "div", {255});
        };
        const auto value = comparison ? call(sample, "compare", {.25}) : sample;
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", tsl.get("vec4").call({}, {value, normalize("x"), normalize("y"), 1}));
        return textureScene(material);
    };
    const auto expect = [&](const JSValue& scene, RGB expected, const char* message) {
        renderer.setRenderTarget(output);
        renderer.render(scene, camera);
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(output, 7, 5, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected depth sampling readback length");
        const auto depth = bytes.get("0").toNumber();
        const auto width = bytes.get("1").toNumber();
        const auto height = bytes.get("2").toNumber();
        if (std::abs(depth - expected[0]) > 1 || width != expected[1] || height != expected[2] ||
            !bytes.get("3").strictEquals(255))
            throw std::runtime_error(std::string(message) + ": got depth/width/height " +
                                     std::to_string(depth) + "/" + std::to_string(width) + "/" + std::to_string(height));
    };
    auto standalone = nativeDepthTextureConstructor().construct({5, 7, FloatType});
    auto standaloneImage = standalone.get("image");
    auto updates = JSValue::object();
    updates.set("value", 0);
    standalone.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto count = captures[0];
        count.set("value", count.get("value").toNumber() + 1);
        return {};
    }, {updates}));
    call(standalone, "addUpdateRange", {0, 1});
    const auto ranges = standalone.get("updateRanges");
    const auto standaloneScene = sceneFor(standalone);
    expect(standaloneScene, {0, 5, 7}, "A standalone depth texture starts at zero depth");
    standaloneImage.set("width", 6);
    expect(standaloneScene, {0, 5, 7}, "The same version reuses the original depth dimensions");
    standalone.set("needsUpdate", true);
    expect(standaloneScene, {0, 6, 7}, "A pending version recreates the standalone depth image");
    standaloneImage.set("width", 8);
    call(standalone, "dispose");
    expect(standaloneScene, {0, 8, 7}, "Disposal recreates standalone depth at the same version");
    require(updates.get("value").strictEquals(0) && standalone.get("updateRanges").strictEquals(ranges) &&
            ranges.get("length").strictEquals(1), "Depth allocation does not upload texels or clear update ranges");

    for (bool comparison : {false, true}) {
        auto depth = nativeDepthTextureConstructor().construct({3, 4, FloatType});
        if (comparison) depth.set("compareFunction", GreaterCompare);
        auto options = JSValue::object();
        options.set("depthTexture", depth);
        const auto target = nativeRenderTargetConstructor().construct({5, 6, options});
        const auto scene = sceneFor(depth, comparison);
        const auto initialVersion = depth.get("version").toNumber();
        const auto cold = comparison ? std::uint8_t(255) : std::uint8_t(0);
        const auto written = comparison ? std::uint8_t(0) : std::uint8_t(191);
        expect(scene, {cold, 3, 4}, "A cold owned depth texture uses its own initial dimensions and zero depth");
        depth.get("image").set("width", 4);
        call(target, "dispose");
        expect(scene, {cold, 3, 4}, "Disposing a still cold target retains the texture's allocation");
        require(depth.get("version").strictEquals(initialVersion), "Cold sampling leaves the public version unchanged");
        auto depthDisposals = JSValue::object();
        depthDisposals.set("value", 0);
        call(depth, "addEventListener", {"dispose", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                auto count = captures[0];
                count.set("value", count.get("value").toNumber() + 1);
                return {};
            }, {depthDisposals})});
        renderer.setRenderTarget(target);
        renderer.setClearDepth(.75);
        renderer.clearDepth();
        require(depth.get("version").strictEquals(initialVersion + 2),
                "First target use still updates the owned depth texture for size and samples");
        expect(scene, {written, 5, 6}, "Sampling sees depth written into the first bound attachment");
        expect(scene, {written, 5, 6}, "Repeated sampling keeps the initialized attachment's depth");
        call(target, "dispose");
        expect(scene, {cold, 5, 6}, "Disposing an initialized target releases the depth image and restores zero");
        require(depthDisposals.get("value").strictEquals(0), "Target disposal does not dispatch the depth texture's event");
    }

    auto getterDepth = nativeDepthTextureConstructor().construct({3, 4, FloatType});
    auto getterState = JSValue::object();
    getterState.set("width", 3);
    getterState.set("first", true);
    JSPropertyDescriptor width;
    width.getter = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures[0];
        if (state.get("first").strictEquals(true)) {
            state.set("first", false);
            call(captures[1], "dispose");
        }
        return state.get("width");
    }, {getterState, getterDepth});
    getterDepth.get("image").defineProperty("width", width);
    const auto getterScene = sceneFor(getterDepth);
    expect(getterScene, {0, 3, 4}, "Disposal in the first size getter precedes GPU texture tracking");
    getterState.set("width", 7);
    expect(getterScene, {0, 3, 4}, "First live allocation remains cached after getter disposal");
    call(getterDepth, "dispose");
    expect(getterScene, {0, 7, 4}, "Direct disposal after initialization retires that allocation");

    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runColdRenderTargetTexture(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto sceneFor = [&](const JSValue& fragment) {
        auto scene = nativeSceneConstructor().construct();
        call(scene, "add", {quad(geometry, fragment, 0, 0, 0)});
        return scene;
    };
    auto options = JSValue::object();
    options.set("depthBuffer", false);
    const auto output = nativeRenderTargetConstructor().construct({16, 12, options});
    renderer.setClearColor(JSValue(0x0000ff));
    const auto expect = [&](const JSValue& scene, RGB color, const char* message) {
        renderer.setRenderTarget(output);
        renderer.render(scene, camera);
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(output, 7, 5, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected render target readback length");
        for (std::size_t channel = 0; channel < color.size(); ++channel)
            require(bytes.get(JSValue(channel)).strictEquals(color[channel]), message);
        require(bytes.get("3").strictEquals(255), message);
    };
    const auto sample = [&](const JSValue& map) {
        return nativeTextureNodeBinding("texture").call({}, {map, tsl.get("vec2").call({}, {.5})});
    };
    const auto sampleColor = [&](const JSValue& map) {
        const auto value = sample(map);
        return sceneFor(vec4.call({}, {value.get("a"), value.get("g"), value.get("b"), 1}));
    };
    const auto tint = sceneFor(vec4.call({}, {0, 1, 0, 1}));
    const auto target = nativeRenderTargetConstructor().construct({7, 5, options});
    auto map = target.get("texture");
    auto state = JSValue::object();
    state.set("updates", 0);
    map.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("updates", state.get("updates").toNumber() + 1);
        return {};
    }, {state}));
    const auto version = map.get("version").toNumber();
    const auto scene = sampleColor(map);
    expect(scene, black, "First sampling must read zero color and alpha from the untouched render target");
    expect(scene, black, "Repeated sampling must retain the untouched color image");
    require(map.get("version").strictEquals(version), "Cold sampling must leave attachment version unchanged");
    renderer.setRenderTarget(target);
    renderer.render(tint, camera);
    require(map.get("version").strictEquals(version + 1), "First bind for drawing must update the attachment version");
    const RGB written{255, 255, 0};
    expect(scene, written, "Sampling must see the first draw into the same logical render target texture");
    call(map, "dispose");
    expect(scene, written, "The color attachment is owned by the target and survives a texture dispose event");
    call(target, "setSize", {11, 3});
    expect(scene, black, "Target resize must retire previously written attachment storage");
    require(map.get("version").strictEquals(version + 1), "Sampling after a target resize must preserve version");
    require(state.get("updates").strictEquals(0), "Render target texture allocation does not call onUpdate");

    const auto cold = nativeRenderTargetConstructor().construct({7, 5, options});
    auto coldMap = cold.get("texture");
    const auto coldSample = sample(coldMap);
    const auto extent = nativeTextureSizeNodeBinding("textureSize").call({}, {coldSample});
    const auto normalizedExtent = [&](const char* axis) {
        return call(tsl.get("float").call({}, {extent.get(axis)}), "div", {255});
    };
    const auto dimensions = sceneFor(vec4.call({}, {coldSample.get("a"), normalizedExtent("x"), normalizedExtent("y"), 1}));
    expect(dimensions, {0, 7, 5}, "Cold texture allocation must use the public image's explicit dimensions");
    call(cold, "setSize", {11, 3});
    expect(dimensions, {0, 7, 5}, "Before the first draw, a resize alone keeps the current attachment version");
    coldMap.set("needsUpdate", true);
    expect(dimensions, {0, 11, 3}, "An updated cold attachment must allocate its current image dimensions");

    const auto markedTarget = nativeRenderTargetConstructor().construct({7, 5, options});
    const auto markedMap = markedTarget.get("texture");
    const auto markedScene = sampleColor(markedMap);
    auto markedImage = markedMap.get("image");
    auto sizeReads = JSValue::object();
    sizeReads.set("count", 0);
    JSPropertyDescriptor widthMarksUpdate;
    widthMarksUpdate.getter = JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto texture = captures[0];
            auto reads = captures[1];
            const auto count = reads.get("count").toNumber();
            reads.set("count", count + 1);
            if (count == 0) texture.set("needsUpdate", true);
            return 7;
        }, {markedMap, sizeReads});
    markedImage.defineProperty("width", widthMarksUpdate);
    const auto markedVersion = markedMap.get("version").toNumber();
    expect(markedScene, black, "A cold texture size getter may mark the texture for update");
    const auto firstReads = sizeReads.get("count");
    require(firstReads.strictEquals(1) && markedMap.get("version").strictEquals(markedVersion + 1),
            "The first sampling measures the cold image and observes the updated version");
    expect(markedScene, black, "The updated version set by the size getter must remain cached");
    require(sizeReads.get("count").strictEquals(firstReads), "The cached version skips a second size read");

    const auto reentrantTarget = nativeRenderTargetConstructor().construct({7, 5, options});
    const auto reentrantMap = reentrantTarget.get("texture");
    const auto reentrantScene = sampleColor(reentrantMap);
    auto reentrantImage = reentrantMap.get("image");
    auto reentry = JSValue::object();
    reentry.set("started", false);
    JSPropertyDescriptor widthInitializesTarget;
    widthInitializesTarget.getter = JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto reentry = captures[0];
            if (reentry.get("started").strictEquals(false)) {
                reentry.set("started", true);
                call(captures[1], "initRenderTarget", {captures[2]});
            }
            return 7;
        }, {reentry, renderer.object(), reentrantTarget});
    reentrantImage.defineProperty("width", widthInitializesTarget);
    const auto reentrantVersion = reentrantMap.get("version").toNumber();
    bool duplicateRejected = false;
    try {
        expect(reentrantScene, black, "The outer sample must not replace the image initialized by the getter");
    } catch (const std::runtime_error& error) {
        duplicateRejected = std::string_view(error.what()) == "THREE.WebGPUTextureUtils: Texture already initialized.";
        if (!duplicateRejected) throw;
    }
    require(duplicateRejected && reentrantMap.get("version").strictEquals(reentrantVersion + 1),
            "The inner allocation is committed before rejecting the outer initialization");
    expect(reentrantScene, black, "Retrying the sample must reuse the inner allocation");
    renderer.setRenderTarget(reentrantTarget);
    renderer.render(tint, camera);
    expect(reentrantScene, written, "Sampling must still read the attachment after drawing to the reentrant target");

    const auto tinyTarget = nativeRenderTargetConstructor().construct({1, 1, options});
    auto tinyMap = tinyTarget.get("texture");
    auto excessLevels = JSValue::array();
    excessLevels.set("length", 2);
    tinyMap.set("mipmaps", excessLevels);
    const auto tinyScene = sampleColor(tinyMap);
    bool invalidMipCountRejected = false;
    try {
        expect(tinyScene, black, "A cold 1x1 texture cannot have two mip levels");
    } catch (const std::out_of_range& error) {
        invalidMipCountRejected = std::string_view(error.what()) ==
            "Vulkan node render target mip level exceeds the allocated texture chain";
        if (!invalidMipCountRejected) throw;
    }
    require(invalidMipCountRejected, "Cold sampling must reject excessive mip levels before allocating an image");
    tinyMap.set("mipmaps", JSValue::array());
    expect(tinyScene, black, "Correcting an invalid mip count must allow retrying the cold allocation");

    options.set("count", 2);
    const auto multi = nativeRenderTargetConstructor().construct({9, 5, options});
    multi.get("texture").set("name", "output");
    auto auxiliary = multi.get("textures").get("1");
    auxiliary.set("name", "second");
    const auto fromAuxiliary = sampleColor(auxiliary);
    expect(fromAuxiliary, black, "Cold sampling can independently allocate the second color attachment");
    auto outputs = JSValue::object();
    outputs.set("output", nativePropertyNodeBinding("output"));
    outputs.set("second", vec4.call({}, {0, 0, 1, 1}));
    auto mrtMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
    mrtMaterial.set("colorNode", tsl.get("vec3").call({}, {0, 1, 0}));
    const auto mrtScene = nativeSceneConstructor().construct();
    call(mrtScene, "add", {nativeMeshConstructor().construct({geometry, mrtMaterial})});
    renderer.setMRT(nativeMRTNodeBinding("mrt").call({}, {outputs})).setRenderTarget(multi);
    renderer.render(mrtScene, camera);
    renderer.setMRT(nullptr);
    expect(fromAuxiliary, {255, 0, 255}, "Sampling must see the corresponding output after the first MRT draw");

    options.set("count", 1);
    options.set("samples", 4);
    options.set("generateMipmaps", true);
    const auto multisampled = nativeRenderTargetConstructor().construct({8, 4, options});
    const auto sampledMSAA = sampleColor(multisampled.get("texture"));
    expect(sampledMSAA, black, "Cold sampling must expose a single sample color image for a multisampled target");
    renderer.setRenderTarget(multisampled);
    renderer.render(tint, camera);
    expect(sampledMSAA, written, "The first multisample draw must resolve to the color texture used by sampling");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runTextureUpdateReentry(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    auto runtime = renderer.object();
    runtime.set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    auto options = JSValue::object();
    options.set("depthBuffer", false);
    const auto outerTarget = nativeRenderTargetConstructor().construct({24, 16, options});
    const auto innerTarget = nativeRenderTargetConstructor().construct({40, 22, options});
    // Each target has separate points inside both draw rectangles and inside only one.
    call(outerTarget.get("viewport"), "set", {2, 2, 12, 12});
    call(outerTarget.get("scissor"), "set", {5, 3, 13, 10});
    call(innerTarget.get("viewport"), "set", {17, 3, 16, 16});
    call(innerTarget.get("scissor"), "set", {20, 2, 15, 18});
    call(runtime, "setScissorTest", {true});
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});

    const auto makeMap = [](RGB color) {
        auto pixels = nativeGlobalBinding("Uint8Array").construct({4});
        setTexel(pixels, 0, color);
        auto parsed = JSValue::object();
        parsed.set("data", pixels);
        parsed.set("width", 1);
        parsed.set("height", 1);
        DataTextureLoader loader;
        loader.object().set("parse", JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {parsed}));
        return loader.createDataTexture(pixels.get("buffer"));
    };
    const auto makeOuterScene = [](const JSValue& map) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("map", map);
        auto scene = textureScene(material);
        scene.set("background", nativeColorConstructor().construct({0xff00ff}));
        return scene;
    };
    const auto seedTargets = [&] {
        renderer.setRenderTarget(outerTarget);
        renderer.setClearColor(Color(1, 0, 0));
        renderer.clearColor();
        renderer.setRenderTarget(innerTarget);
        renderer.setClearColor(Color(0, 0, 1));
        renderer.clearColor();
        renderer.setRenderTarget(outerTarget);
    };
    const auto expectTargetPixel = [&](const JSValue& target, std::uint32_t x, std::uint32_t y,
                                       RGB expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, x, y, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected texture reentry readback length");
        for (std::size_t i = 0; i < expected.size(); ++i)
            require(std::abs(bytes.get(JSValue(i)).toNumber() - expected[i]) <= 1, message);
        require(bytes.get("3").strictEquals(255), "Texture reentry produced an unexpected alpha value");
    };
    const auto expectOuterDraw = [&](RGB color) {
        expectTargetPixel(outerTarget, 10, 8, color, "The outer draw samples its uploaded texture inside its rectangles");
        expectTargetPixel(outerTarget, 3, 8, magenta, "The outer draw keeps its scissor after texture reentry");
        expectTargetPixel(outerTarget, 16, 8, magenta, "The outer draw keeps its viewport after texture reentry");
    };

    {
        seedTargets();
        auto map = makeMap(green);
        const auto scene = makeOuterScene(map);
        map.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto& nativeRenderer = captures[0];
            call(nativeRenderer, "setRenderTarget", {captures[1]});
            call(nativeRenderer, "setClearColor", {0xffff00, 1});
            call(nativeRenderer, "clearColor");
            return {};
        }, {runtime, innerTarget}));
        renderer.render(scene, camera);
        require(renderer.getRenderTarget().strictEquals(innerTarget), "The nested clear leaves the public target set to B");
        expectOuterDraw(green);
        expectTargetPixel(innerTarget, 25, 11, yellow, "The nested clear writes to B");
        expectTargetPixel(innerTarget, 1, 1, yellow, "The nested clear covers the whole attachment");
    }

    {
        seedTargets();
        auto map = makeMap(green);
        const auto scene = makeOuterScene(map);
        auto innerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        innerMaterial.set("color", nativeColorConstructor().construct({0x00ffff}));
        auto innerScene = textureScene(innerMaterial);
        innerScene.set("background", nativeColorConstructor().construct({0xffff00}));
        map.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto& nativeRenderer = captures[0];
            call(nativeRenderer, "setRenderTarget", {captures[1]});
            call(nativeRenderer, "render", {captures[2], captures[3]});
            return {};
        }, {runtime, innerTarget, innerScene, camera}));
        renderer.render(scene, camera);
        require(renderer.getRenderTarget().strictEquals(innerTarget), "The nested render leaves the public target set to B");
        expectOuterDraw(green);
        expectTargetPixel(innerTarget, 25, 11, {0, 255, 255}, "The nested draw uses B's viewport and scissor");
        expectTargetPixel(innerTarget, 18, 11, yellow, "The nested draw obeys B's scissor");
        expectTargetPixel(innerTarget, 34, 11, yellow, "The nested draw obeys B's viewport");
    }

    {
        seedTargets();
        auto map = makeMap(red);
        const auto scene = makeOuterScene(map);
        renderer.render(scene, camera);
        seedTargets();
        const auto pixels = map.get("image").get("data");
        setTexel(pixels, 0, blue);
        map.set("needsUpdate", true);
        const auto version = map.get("version");
        const auto beforeUpload = backend.getInfo().textureUploads;
        const auto error = JSValue::object();
        auto state = JSValue::object();
        state.set("calls", 0);
        map.set("onUpdate", JSValue::function(+[](const JSValue& texture, const Args& args, const Args& captures) -> JSValue {
            require(args.size() == 1 && args[0].strictEquals(texture), "onUpdate receives the uploaded texture as this and its argument");
            const auto& nativeRenderer = captures[0];
            auto callbackState = captures[3];
            const auto calls = callbackState.get("calls").toNumber() + 1;
            callbackState.set("calls", calls);
            call(nativeRenderer, "setRenderTarget", {captures[1]});
            call(nativeRenderer, "setClearColor", {0xffff00, 1});
            call(nativeRenderer, "clearColor");
            call(nativeRenderer, "setRenderTarget", {captures[2]});
            if (calls == 1) throw JSThrownValue(captures[4]);
            return {};
        }, {runtime, innerTarget, outerTarget, state, error}));
        bool caught = false;
        try {
            renderer.render(scene, camera);
        } catch (const JSThrownValue& thrown) {
            require(thrown.value.sameValue(error), "Texture reentry propagates the original onUpdate exception");
            caught = true;
        }
        require(caught && state.get("calls").strictEquals(1) && backend.getInfo().textureUploads == beforeUpload + 1,
                "The first upload enters onUpdate once and throws after its nested clear");
        require(renderer.getRenderTarget().strictEquals(outerTarget), "A target restored by onUpdate remains selected after failure");
        expectTargetPixel(outerTarget, 10, 8, red, "The failed outer draw preserves A's previous pixels");
        expectTargetPixel(outerTarget, 3, 8, red, "The failed outer draw does not submit A's auto-clear");
        expectTargetPixel(innerTarget, 25, 11, yellow, "The nested clear survives the outer exception");

        setTexel(pixels, 0, green);
        renderer.render(scene, camera);
        expectOuterDraw(green);
        expectTargetPixel(innerTarget, 25, 11, yellow, "The retried outer draw preserves the nested clear");
        require(map.get("version").sameValue(version) && state.get("calls").strictEquals(2) &&
                    backend.getInfo().textureUploads == beforeUpload + 2,
                "Retrying uploads the current image and calls onUpdate at the same version");
        renderer.render(scene, camera);
        require(state.get("calls").strictEquals(2) && backend.getInfo().textureUploads == beforeUpload + 2,
                "The next draw reuses the retried texture without entering onUpdate");
    }

    {
        // A later object uploads a texture after the first draw has been encoded.
        // Throwing from the upload callback discards that outer pass, but B submits independently.
        call(runtime, "setScissorTest", {false});
        const auto targetA = nativeRenderTargetConstructor().construct({24, 16, options});
        const auto targetB = nativeRenderTargetConstructor().construct({40, 22, options});
        auto map = makeMap(red);
        renderer.setRenderTarget(targetA);
        renderer.render(makeOuterScene(map), camera);
        renderer.setClearColor(Color(0, 0, 1));
        renderer.clearColor();
        renderer.setRenderTarget(targetB);
        renderer.setClearColor(Color(1, 0, 1));
        renderer.clearColor();
        renderer.setRenderTarget(targetA);

        auto leftMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        leftMaterial.set("color", nativeColorConstructor().construct({0xff0000}));
        auto rightMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        rightMaterial.set("map", map);
        const auto makeHalf = [](const JSValue& material, double x, int order) {
            const auto geometry = nativePlaneGeometryConstructor().construct({1, 2});
            call(geometry, "translate", {x, 0, 0});
            auto mesh = nativeMeshConstructor().construct({geometry, material});
            mesh.set("renderOrder", order);
            return mesh;
        };
        auto left = makeHalf(leftMaterial, -.5, 0);
        const auto right = makeHalf(rightMaterial, .5, 1);
        const auto outerScene = nativeSceneConstructor().construct();
        call(outerScene, "add", {left, right});
        auto innerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        innerMaterial.set("color", nativeColorConstructor().construct({0xffff00}));
        const auto innerScene = textureScene(innerMaterial);

        auto state = JSValue::object();
        state.set("leftDraws", 0);
        state.set("calls", 0);
        left.set("onAfterRender", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto callbackState = captures[0];
            callbackState.set("leftDraws", callbackState.get("leftDraws").toNumber() + 1);
            return {};
        }, {state}));
        const auto pixels = map.get("image").get("data");
        setTexel(pixels, 0, blue);
        map.set("needsUpdate", true);
        const auto version = map.get("version");
        const auto error = JSValue::object();
        map.set("onUpdate", JSValue::function(+[](const JSValue& texture, const Args& args, const Args& captures) -> JSValue {
            require(args.size() == 1 && args[0].strictEquals(texture), "onUpdate receives the uploaded texture as this and its argument");
            auto callbackState = captures[1];
            const auto calls = callbackState.get("calls").toNumber() + 1;
            callbackState.set("calls", calls);
            require(callbackState.get("leftDraws").strictEquals(calls), "The left object draws before the right object's texture upload");
            if (calls == 1) {
                const auto& nativeRenderer = captures[0];
                call(nativeRenderer, "setRenderTarget", {captures[2]});
                call(nativeRenderer, "render", {captures[3], captures[4]});
                call(nativeRenderer, "setRenderTarget", {captures[5]});
                throw JSThrownValue(captures[6]);
            }
            return {};
        }, {runtime, state, targetB, innerScene, camera, targetA, error}));

        bool caught = false;
        try {
            renderer.render(outerScene, camera);
        } catch (const JSThrownValue& thrown) {
            require(thrown.value.sameValue(error), "The late callback propagates the original onUpdate exception");
            caught = true;
        }
        require(caught && state.get("calls").strictEquals(1), "The late callback runs once before throwing");
        require(renderer.getRenderTarget().strictEquals(targetA), "The late callback leaves the restored public target selected");
        expectTargetPixel(targetA, 6, 8, blue, "The failed outer pass discards its earlier left draw");
        expectTargetPixel(targetA, 18, 8, blue, "The failed outer pass preserves A's right side");
        expectTargetPixel(targetB, 10, 11, yellow, "The nested draw remains visible on B's left side");
        expectTargetPixel(targetB, 30, 11, yellow, "The nested draw remains visible on B's right side");

        setTexel(pixels, 0, green);
        renderer.render(outerScene, camera);
        require(map.get("version").sameValue(version) && state.get("calls").strictEquals(2),
                "The right object retries its upload and calls onUpdate at the same texture version");
        expectTargetPixel(targetA, 6, 8, red, "The retry submits the left draw to A");
        expectTargetPixel(targetA, 18, 8, green, "The retry samples the current texture bytes on A's right side");
        expectTargetPixel(targetB, 10, 11, yellow, "The retry preserves B's nested draw on the left");
        expectTargetPixel(targetB, 30, 11, yellow, "The retry preserves B's nested draw on the right");
    }
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runInitialTextureBindingOrder(bool validation) {
    enum class Scenario { Cold, Warm, Retry };
    for (const auto scenario : {Scenario::Cold, Scenario::Warm, Scenario::Retry}) {
        WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
        auto runtime = renderer.object();
        runtime.set("outputColorSpace", LinearSRGBColorSpace);
        await(renderer.init());
        auto& backend = renderer.vulkanBackend();
        require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

        const auto targetA = nativeRenderTargetConstructor().construct({24, 16});
        const auto targetB = nativeRenderTargetConstructor().construct({24, 16});
        const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
        call(camera.get("position"), "set", {0, 0, 3});
        auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
        setTexel(bytes, 0, red);
        auto map = nativeDataTextureConstructor().construct({bytes, 1, 1});
        map.set("needsUpdate", true);
        auto outerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        outerMaterial.set("map", map);
        const auto outerScene = textureScene(outerMaterial);
        auto innerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        innerMaterial.set("color", nativeColorConstructor().construct({0x00ff00}));
        const auto innerScene = textureScene(innerMaterial);

        const auto expectCenter = [&](const JSValue& target, RGB color, const char* message) {
            const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, 12, 8, 1, 1));
            require(pixel.get("length").strictEquals(4), "Unexpected texture binding order readback length");
            for (std::size_t channel = 0; channel < color.size(); ++channel)
                require(pixel.get(JSValue(channel)).strictEquals(color[channel]), message);
            require(pixel.get(3).strictEquals(255), message);
        };
        // Allocate both targets and keep the clear distinct from both possible results.
        renderer.setClearColor(Color(0, 0, 1));
        renderer.setRenderTarget(targetB);
        renderer.clearColor();
        renderer.setRenderTarget(targetA);
        renderer.clearColor();
        if (scenario == Scenario::Warm) {
            renderer.render(outerScene, camera);
            expectCenter(targetA, red, "The first draw initializes the bindings and samples red");
            map.set("needsUpdate", true);
        }

        auto state = JSValue::object();
        state.set("calls", 0);
        const auto error = JSValue::object();
        const auto version = map.get("version");
        map.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto& renderer = captures[0];
            auto state = captures[1];
            const auto calls = state.get("calls").toNumber() + 1;
            state.set("calls", calls);
            call(renderer, "setRenderTarget", {captures[2]});
            call(renderer, "render", {captures[3], captures[4]});
            call(renderer, "setRenderTarget", {captures[5]});
            if (captures[6].toBoolean() && calls == 1) throw JSThrownValue(captures[7]);
            return {};
        }, {runtime, state, targetB, innerScene, camera, targetA, scenario == Scenario::Retry, error}));

        if (scenario == Scenario::Retry) {
            bool caught = false;
            try {
                renderer.render(outerScene, camera);
            } catch (const JSThrownValue& thrown) {
                require(thrown.value.sameValue(error), "The first binding propagates the original callback error");
                caught = true;
            }
            require(caught && state.get("calls").strictEquals(1), "The first upload throws once");
            expectCenter(targetA, blue, "The failed outer draw preserves the seeded target");
            expectCenter(targetB, green, "The nested draw completes before the first binding fails");
        }

        renderer.render(outerScene, camera);
        require(state.get("calls").strictEquals(scenario == Scenario::Retry ? 2 : 1) &&
                map.get("version").sameValue(version), "The callback count matches the number of upload attempts at the same texture version");
        expectCenter(targetB, green, "The upload callback renders the green material to the second target");
        if (scenario == Scenario::Warm) {
            expectCenter(targetA, red, "Existing bindings read white before the upload callback changes the shared color");
        } else {
            expectCenter(targetA, black, "Initial bindings read green after the callback and multiply it by the red texture");
        }
        for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
    }
}

void runInitialTextureUniformGetter(bool validation) {
    enum class Scenario { SwitchTarget, NestedRender, Throw, ThrowWithNewVersion };
    for (const auto scenario : {Scenario::SwitchTarget, Scenario::NestedRender, Scenario::Throw,
                               Scenario::ThrowWithNewVersion}) {
        WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
        auto runtime = renderer.object();
        runtime.set("outputColorSpace", LinearSRGBColorSpace);
        await(renderer.init());
        const auto& backend = renderer.vulkanBackend();
        require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

        const auto targetA = nativeRenderTargetConstructor().construct({24, 16});
        const auto targetB = nativeRenderTargetConstructor().construct({24, 16});
        const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
        call(camera.get("position"), "set", {0, 0, 3});
        const auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
        setTexel(bytes, 0, red);
        auto map = nativeDataTextureConstructor().construct({bytes, 1, 1});
        map.set("needsUpdate", true);
        auto gain = nativeUniformFactory().call({}, {1, "float"});
        const auto sampled = nativeTextureNodeBinding("texture").call({}, {map});
        auto outerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        outerMaterial.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {call(sampled.get("rgb"), "mul", {gain}), 1}));
        const auto outer = textureScene(outerMaterial);
        auto innerMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        innerMaterial.set("color", nativeColorConstructor().construct({0x00ff00}));
        const auto inner = textureScene(innerMaterial);

        renderer.setClearColor(Color(1, 0, 1));
        renderer.setRenderTarget(targetB);
        renderer.clearColor();
        renderer.setClearColor(Color(0, 0, 1));
        renderer.setRenderTarget(targetA);
        renderer.clearColor();
        const auto expectCenter = [&](const JSValue& target, RGB color, const char* message) {
            const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, 12, 8, 1, 1));
            require(pixel.get("length").strictEquals(4), "Unexpected uniform getter readback length");
            for (std::size_t channel = 0; channel < color.size(); ++channel)
                require(pixel.get(JSValue(channel)).strictEquals(color[channel]), message);
            require(pixel.get(3).strictEquals(255), message);
        };

        const bool shouldRender = scenario != Scenario::SwitchTarget;
        const bool shouldThrow = scenario == Scenario::Throw || scenario == Scenario::ThrowWithNewVersion;
        const auto failure = JSValue::object();
        auto state = JSValue::object();
        state.set("uploads", 0);
        map.set("onUpdate", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("uploads", state.get("uploads").toNumber() + 1);
            return {};
        }, {state}));
        JSPropertyDescriptor getter;
        getter.getter = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto state = captures[0];
            const auto uploads = state.get("uploads").toNumber();
            if (uploads > 0 && !state.get("entered").toBoolean()) {
                state.set("entered", true);
                const auto& runtime = captures[1];
                require(call(runtime, "getRenderTarget").strictEquals(captures[2]), "The initial uniform getter starts in A");
                call(runtime, "setRenderTarget", {captures[3]});
                if (captures[6].toBoolean()) call(runtime, "render", {captures[4], captures[5]});
                if (captures[7].toBoolean()) throw JSThrownValue(captures[8]);
            }
            return uploads > 1 ? 0 : 1;
        }, {state, runtime, targetA, targetB, inner, camera, shouldRender, shouldThrow, failure});
        gain.defineProperty("value", getter);

        bool caught = false;
        try {
            renderer.render(outer, camera);
        } catch (const JSThrownValue& thrown) {
            require(thrown.value.sameValue(failure), "The initial uniform getter retains its thrown value");
            caught = true;
        }
        require(caught == shouldThrow && state.get("entered").toBoolean() && state.get("uploads").strictEquals(1),
            "The initial uniform getter runs after the first upload");
        require(call(runtime, "getRenderTarget").strictEquals(targetB), "The getter leaves B as the public target");
        expectCenter(targetA, shouldThrow ? blue : red, "The outer target retains the seed on error or gets the red draw");
        expectCenter(targetB, shouldRender ? green : RGB{255, 0, 255}, "B contains only its seed or its nested green draw");

        if (shouldThrow) {
            const bool uploadAgain = scenario == Scenario::ThrowWithNewVersion;
            renderer.setRenderTarget(targetA);
            if (uploadAgain) map.set("needsUpdate", true);
            renderer.render(outer, camera);
            require(state.get("uploads").strictEquals(uploadAgain ? 2 : 1), "Retry uploads only when the texture version changes");
            expectCenter(targetA, uploadAgain ? black : red, "Retry reads the uniform after any initial texture upload");
            expectCenter(targetB, green, "Retry preserves the green draw in B");
        }
        for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
    }
}
void runDeferredAutoClear(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    const auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, .8});
    const auto vec4 = nativeTSLBase().get("vec4");
    auto mesh = quad(geometry, vec4.call({}, {0, 0, 1, 1}), -.5, 0, 0);
    call(scene, "add", {mesh});

    auto options = JSValue::object();
    options.set("depthTexture", nativeDepthTextureConstructor().construct({16, 12, FloatType}));
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    renderer.setRenderTarget(target);
    const auto expectTargetPixel = [&](std::uint32_t x, RGB expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, x, 6, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected auto-clear readback length");
        for (std::size_t i = 0; i < expected.size(); ++i)
            require(std::abs(bytes.get(JSValue(i)).toNumber() - expected[i]) <= 1, message);
    };

    call(renderer.object(), "setClearColor", {0xff0000, 1});
    mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
        call(args[0], "setClearColor", {0x00ff00, 1});
        call(args[0], "clearColor");
        return {};
    }));
    renderer.render(scene, camera);
    Color clearColor;
    require(renderer.getClearColor(clearColor).g == 1, "The first object ran its explicit clear callback");
    expectTargetPixel(2, blue, "The object draws after the clear in its onBeforeRender callback");
    expectTargetPixel(12, red, "The outer auto-clear follows the explicit clear in onBeforeRender");

    // Copying Depth32Float into a different depth format must leave the outer pass unsubmitted.
    const auto wrongFormat = nativeDepthTextureConstructor().construct({16, 12, UnsignedIntType});
    mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        call(args[0], "copyFramebufferToTexture", {captures[0]});
        throw JSTypeError("Fail after rejected framebuffer copy");
    }, {wrongFormat}));
    call(renderer.object(), "setClearColor", {0xff00ff, 1});
    const auto previousConsole = ThreeUtils::getConsoleFunction();
    const auto diagnostic = JSValue::object();
    ThreeUtils::setConsoleFunction(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        if (args.size() >= 2 && args[0].strictEquals("error") &&
            args[1].toString().find("framebuffer copy requires matching source and destination formats") != std::string::npos) {
            auto state = captures[0];
            state.set("formatMismatch", true);
        }
        return {};
    }, {diagnostic}));
    bool callbackThrew = false;
    try {
        renderer.render(scene, camera);
    } catch (const JSTypeError& error) {
        callbackThrew = std::string_view(error.what()) == "Fail after rejected framebuffer copy";
    } catch (...) {
        ThreeUtils::setConsoleFunction(previousConsole);
        throw;
    }
    ThreeUtils::setConsoleFunction(previousConsole);
    require(callbackThrew && diagnostic.get("formatMismatch").strictEquals(true),
            "The callback throws after the framebuffer copy is rejected for a format mismatch");
    expectTargetPixel(2, blue, "A rejected copy before a failed draw preserves the previous object pixels");
    expectTargetPixel(12, red, "A rejected copy before a failed draw preserves the previous background");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runDefaultFramebufferStencil(bool validation) {
    VulkanRendererParameters parameters{size, size, validation};
    parameters.stencil = true;
    WebGPURenderer renderer(parameters);
    // Exercise the physical screen attachment directly.
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    auto runtime = renderer.object();
    runtime.set("autoClear", false);
    renderer.setClearDepth(.625);
    renderer.setClearStencil(0xa0);
    require(renderer.getClearStencil() == 0xa0, "Clear stencil getter lost its reference value");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto half = nativePlaneGeometryConstructor().construct({1, 2});
    const auto full = nativePlaneGeometryConstructor().construct({2, 2});
    const auto writer = quad(half, vec4.call({}, {1, 1, 1, 1}), -.4, 2, 0);
    auto writerMaterial = writer.get("material");
    writerMaterial.set("colorWrite", false);
    writerMaterial.set("stencilWrite", true);
    writerMaterial.set("stencilFunc", AlwaysStencilFunc);
    writerMaterial.set("stencilRef", 0x05);
    writerMaterial.set("stencilWriteMask", 0x0f);
    writerMaterial.set("stencilZPass", ReplaceStencilOp);
    const auto writerScene = nativeSceneConstructor().construct();
    call(writerScene, "add", {writer});

    const auto expectScreen = [&](RGB left, RGB right, const char* message) {
        const auto pixels = backend.readPixels();
        expectPixel(pixels, size / 4, left, message);
        expectPixel(pixels, size * 3 / 4, right, message);
    };

    const auto probe = [&](Args color, int reference, int compareMask, bool depthTest, double z, int order) {
        const auto mesh = quad(full, vec4.call({}, color), .1, z, order);
        auto material = mesh.get("material");
        material.set("depthTest", depthTest);
        material.set("depthWrite", false);
        material.set("stencilWrite", true);
        material.set("stencilFunc", EqualStencilFunc);
        material.set("stencilRef", reference);
        material.set("stencilFuncMask", compareMask);
        material.set("stencilWriteMask", 0);
        return mesh;
    };
    const auto maskScene = nativeSceneConstructor().construct();
    // The writer preserves the high bits of 0xa0, leaving 0xa5 on the left and 0xa0 on the right.
    call(maskScene, "add", {probe({1, 0, 0, 1}, 0xa5, 0xff, false, 0, 0),
                            probe({0, 0, 1, 1}, 0xb0, 0x0f, false, 0, 1)});

    const auto depthProbe = nativeSceneConstructor().construct();
    call(depthProbe, "add", {quad(full, vec4.call({}, {0, 1, 0, 1}), .1, 1, 0)});

    auto packed = nativeDepthTextureConstructor().construct({size, size, UnsignedInt248Type});
    packed.set("format", DepthStencilFormat);
    auto targetOptions = JSValue::object();
    targetOptions.set("depthTexture", packed);
    targetOptions.set("stencilBuffer", true);
    const auto copyTarget = nativeRenderTargetConstructor().construct({size, size, targetOptions});
    const auto expectCopyTarget = [&](RGB left, RGB right, const char* message) {
        const auto width = static_cast<unsigned>(copyTarget.get("width").toNumber());
        const auto height = static_cast<unsigned>(copyTarget.get("height").toNumber());
        const auto expect = [&](unsigned x, RGB expected) {
            const auto bytes = await(renderer.readRenderTargetPixelsAsync(copyTarget, x, height / 2, 1, 1));
            require(bytes.get("length").strictEquals(4), "Unexpected packed depth-stencil copy readback length");
            for (std::size_t channel = 0; channel < expected.size(); ++channel)
                require(bytes.get(JSValue(channel)).strictEquals(expected[channel]), message);
        };
        expect(width / 4, left);
        expect(width * 3 / 4, right);
    };
    const auto zeroScene = nativeSceneConstructor().construct();
    const auto zeroDepth = quad(half, vec4.call({}, {0, 1, 0, 1}), .6, 3, 1);
    zeroDepth.get("material").set("depthFunc", EqualDepth);
    // Red on the left requires stencil zero. Green on the right requires depth exactly zero.
    call(zeroScene, "add", {probe({1, 0, 0, 1}, 0, 0xff, false, 0, 0), zeroDepth});
    const auto expectColdCopy = [&](const char* message) {
        runtime.set("autoClear", false);
        renderer.setRenderTarget(copyTarget);
        renderer.clear();
        renderer.setRenderTarget(nullptr);
        renderer.copyFramebufferToTexture(packed);
        renderer.setRenderTarget(copyTarget);
        renderer.render(zeroScene, camera);
        expectCopyTarget(red, green, message);
        renderer.setRenderTarget(nullptr);
    };
    expectColdCopy("Cold default framebuffer copy overwrites nonzero depth and stencil with zeros");

    renderer.clear();
    renderer.render(writerScene, camera);
    expectScreen(black, black, "Stencil writer must obey the color write mask");
    renderer.render(maskScene, camera);
    expectScreen(red, blue, "Default stencil reference, read mask and write mask");

    renderer.setRenderTarget(copyTarget);
    renderer.clear();
    renderer.setRenderTarget(nullptr);
    renderer.copyFramebufferToTexture(packed);
    const auto gl = call(backend.object(), "getContext");
    if (call(gl, "getParameter", {gl.get("DEPTH_BITS")}).strictEquals(32)) {
        // depth24plus-stencil8 and depth32float-stencil8 share D32S8 storage on this device.
        auto floatPacked = nativeDepthTextureConstructor().construct({size, size, FloatType});
        floatPacked.set("format", DepthStencilFormat);
        auto floatOptions = JSValue::object();
        floatOptions.set("depthTexture", floatPacked);
        floatOptions.set("stencilBuffer", true);
        renderer.setRenderTarget(nativeRenderTargetConstructor().construct({size, size, floatOptions}));
        renderer.clear();
        expectFramebufferCopyFormatMismatch(renderer, packed, "Packed D32S8 copies must compare logical depth types");
    }
    renderer.setRenderTarget(copyTarget);
    renderer.render(maskScene, camera);
    expectCopyTarget(red, blue, "Packed framebuffer copy transfers the stencil values");
    renderer.render(depthProbe, camera);
    expectCopyTarget(red, green, "Packed framebuffer copy transfers the depth values");

    renderer.setRenderTarget(nullptr);
    renderer.setClearStencil(0x32);
    renderer.clearStencil();
    expectScreen(red, blue, "Manual stencil clear preserves the default color");
    renderer.render(depthProbe, camera);
    expectScreen(red, green, "Manual stencil clear preserves the default depth");

    runtime.set("autoClear", true);
    runtime.set("autoClearColor", false);
    runtime.set("autoClearDepth", false);
    runtime.set("autoClearStencil", false);
    renderer.setClearStencil(0x76);
    const auto keepScene = nativeSceneConstructor().construct();
    call(keepScene, "add", {probe({1, 1, 0, 1}, 0x32, 0xff, false, 0, 0)});
    renderer.render(keepScene, camera);
    expectScreen(yellow, yellow, "Disabled automatic stencil clear retains the manually cleared stencil");

    runtime.set("autoClearStencil", true);
    const auto clearScene = nativeSceneConstructor().construct();
    call(clearScene, "add", {probe({0, 1, 0, 1}, 0x76, 0xff, true, 1.5, 0)});
    renderer.render(clearScene, camera);
    expectScreen(yellow, green, "Automatic stencil-only clear preserves default color and depth");

    constexpr unsigned resizedWidth = 32, resizedHeight = 24;
    renderer.setSize(resizedWidth, resizedHeight);
    require(backend.getWidth() == resizedWidth && backend.getHeight() == resizedHeight,
            "The default framebuffer must change size before testing the replacement attachment");
    call(copyTarget, "setSize", {resizedWidth, resizedHeight});
    expectColdCopy("Resized default framebuffer copy overwrites nonzero depth and stencil with zeros");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runReversedDepthComparisons(WebGPURenderer& renderer) {
    auto subCamera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    subCamera.set("viewport", nativeVector4Constructor().construct({0, 0, size, size}));
    call(subCamera.get("position"), "set", {.1, 0, 4});
    call(subCamera, "updateMatrixWorld");
    auto cameras = JSValue::array();
    call(cameras, "push", {subCamera});
    const auto arrayCamera = nativeArrayCameraConstructor().construct({cameras});

    const auto vec4 = nativeTSLBase().get("vec4");
    const auto scene = nativeSceneConstructor().construct();
    const auto strip = nativePlaneGeometryConstructor().construct({2.0 / 3, 2});
    const auto blueNode = vec4.call({}, {0, 0, 1, 1});
    for (int column = 0; column < 3; ++column)
        call(scene, "add", {quad(strip, blueNode, .1 + (column - 1) * 2.0 / 3, 2 - column, column)});

    // At incoming depth .5 the three stored depths are .75, .5 and .25.
    struct Row { int func; std::array<RGB, 3> expected; const char* name; };
    const std::array rows{
        Row{NeverDepth, {green, green, green}, "Reversed NeverDepth"},
        Row{AlwaysDepth, {blue, blue, blue}, "Reversed AlwaysDepth"},
        Row{LessDepth, {blue, blue, green}, "Reversed LessDepth"},
        Row{LessEqualDepth, {blue, green, green}, "Reversed LessEqualDepth"},
        Row{EqualDepth, {green, blue, green}, "Reversed EqualDepth"},
        Row{NotEqualDepth, {blue, green, blue}, "Reversed NotEqualDepth"},
        Row{GreaterDepth, {green, blue, blue}, "Reversed GreaterDepth"},
        Row{GreaterEqualDepth, {green, green, blue}, "Reversed GreaterEqualDepth"}
    };
    const auto band = nativePlaneGeometryConstructor().construct({2, 2.0 / rows.size()});
    const auto greenNode = vec4.call({}, {0, 1, 0, 1});
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto mesh = quad(band, greenNode, .1, 1, 3 + static_cast<int>(i));
        mesh.get("position").set("y", 1 - (2.0 * i + 1) / rows.size());
        mesh.get("material").set("depthFunc", rows[i].func);
        mesh.get("material").set("depthWrite", false);
        call(scene, "add", {mesh});
    }

    renderer.render(scene, arrayCamera);
    require(arrayCamera.get("reversedDepth").strictEquals(true) && subCamera.get("reversedDepth").strictEquals(true),
            "Reversed renderer must update both the array camera and its subcamera");
    require(subCamera.get("projectionMatrix").get("elements").get("10").strictEquals(.25),
            "Array subcamera must rebuild its reversed projection");
    const auto pixels = renderer.vulkanBackend().readPixels();
    for (std::size_t i = 0; i < rows.size(); ++i)
        for (unsigned column = 0; column < 3; ++column)
            expectPixel(pixels, (2 * column + 1) * size / 6, (2 * i + 1) * size / (2 * rows.size()),
                        rows[i].expected[column], rows[i].name);

    const auto writes = nativeSceneConstructor().construct();
    const auto full = nativePlaneGeometryConstructor().construct({2, 2});
    const auto half = nativePlaneGeometryConstructor().construct({1, 2});
    const auto base = quad(full, blueNode, .1, 1, 0);
    const auto writeWithoutTest = quad(half, blueNode, -.4, 0, 1);
    auto writeMaterial = writeWithoutTest.get("material");
    writeMaterial.set("depthTest", false);
    writeMaterial.set("depthWrite", true);
    writeMaterial.set("depthFunc", AlwaysDepth);
    writeMaterial.set("colorWrite", false);
    // .375 is closer than the unconditional writer's .25, but behind the base quad's .5.
    const auto checkWrite = quad(full, greenNode, .1, .5, 2);
    call(writes, "add", {base, writeWithoutTest, checkWrite});

    const auto coplanar = nativePlaneGeometryConstructor().construct({1, 1});
    const auto redNode = vec4.call({}, {1, 0, 0, 1});
    for (const int units : {-16, 16}) {
        const auto mesh = quad(coplanar, redNode, .6, 1, 3);
        mesh.get("position").set("y", units < 0 ? .5 : -.5);
        auto material = mesh.get("material");
        material.set("depthFunc", LessDepth);
        material.set("polygonOffset", true);
        material.set("polygonOffsetUnits", units);
        call(writes, "add", {mesh});
    }

    renderer.render(writes, arrayCamera);
    const auto writePixels = renderer.vulkanBackend().readPixels();
    expectPixel(writePixels, size / 4, green, "Disabling the depth test still permits an unconditional depth write");
    expectPixel(writePixels, size * 3 / 4, size / 4, red, "Negative polygon offset brings a coplanar surface forward");
    expectPixel(writePixels, size * 3 / 4, size * 3 / 4, blue, "Positive polygon offset pushes a coplanar surface back");
}

void runDepthModeChange(WebGPURenderer& renderer, const JSValue& camera, bool stencil) {
    const int forwardType = stencil ? UnsignedInt248Type : UnsignedIntType;
    const auto depthCopy = [&](int extent, int type) {
        auto image = nativeDepthTextureConstructor().construct({extent, extent, type});
        if (stencil) image.set("format", DepthStencilFormat);
        return image;
    };
    auto options = JSValue::object();
    options.set("stencilBuffer", stencil);
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    const auto target = nativeRenderTargetConstructor().construct({16, 16, options});
    renderer.setRenderTarget(target);
    renderer.setClearDepth(.75);
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto strip = nativePlaneGeometryConstructor().construct({.5, 2});
    const auto comparisonScene = nativeSceneConstructor().construct();
    auto cached = quad(strip, vec4.call({}, {1, 0, 0, 1}), -.65, 2, 0);
    cached.get("material").set("depthFunc", LessDepth);
    cached.get("material").set("depthWrite", false);
    call(comparisonScene, "add", {cached});
    renderer.render(comparisonScene, camera); // Warm the pipeline and leave the attachment at .25.

    renderer.object().set("reversedDepthBuffer", false);
    require(renderer.getClearDepth() == .75, "Changing depth mode must update the clear value immediately");
    renderer.setRenderTarget(nullptr);
    expectFramebufferCopyFormatMismatch(renderer, depthCopy(size, FloatType),
        "The default depth copy must select the current format after a mode change");

    const auto fresh = nativeRenderTargetConstructor().construct({16, 16, options});
    const auto freshCopy = depthCopy(16, forwardType);
    renderer.setRenderTarget(fresh);
    renderer.setClearDepth(.875);
    renderer.clear();
    renderer.copyFramebufferToTexture(freshCopy);
    renderer.setRenderTarget(target);
    expectFramebufferCopyFormatMismatch(renderer, freshCopy, "The existing base mip must retain its float depth format");

    const auto mipCopy = depthCopy(8, forwardType);
    auto mesh = quad(nativePlaneGeometryConstructor().construct({2, 2}), vec4.call({}, {1, 1, 1, 1}), .1, 0, 0);
    mesh.get("material").set("depthWrite", false);
    mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        call(args[0], "copyFramebufferToTexture", {captures[0]});
        return {};
    }, {mipCopy}));
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    renderer.setClearDepth(.5);
    renderer.setRenderTarget(target, 0, 1);
    renderer.render(scene, camera);
    // Outside the draw, common/Renderer updates the target at mip zero even with mip one selected.
    const auto baseCopy = depthCopy(16, FloatType);
    renderer.copyFramebufferToTexture(baseCopy);

    auto sampleOptions = JSValue::object();
    sampleOptions.set("depthBuffer", false);
    const auto sampleTarget = nativeRenderTargetConstructor().construct({4, 4, sampleOptions});
    const auto texel = nativeTSLBase().get("ivec2").call({}, {1, 1});
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto expectCopies = [&](const JSValue& a, const JSValue& b, const JSValue& c, RGB expected, const char* message) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("depthTest", false);
        material.set("depthWrite", false);
        material.set("fragmentNode", vec4.call({}, {load.call({}, {a, texel}), load.call({}, {b, texel}),
                                                    load.call({}, {c, texel}), 1}));
        renderer.setRenderTarget(sampleTarget);
        renderer.render(textureScene(material), camera);
        const auto pixel = await(renderer.readRenderTargetPixelsAsync(sampleTarget, 2, 2, 1, 1));
        require(pixel.get("length").strictEquals(4), "Unexpected depth mode readback length");
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
            require(std::abs(pixel.get(JSValue(channel)).toNumber() - expected[channel]) <= 1, message);
    };
    expectCopies(baseCopy, mipCopy, freshCopy, {64, 128, 223},
        "Copies must retain the old base depth, read the new mip inside its draw, and preserve a rejected destination");

    // WebGPUPipelineUtils uses the backend constructor parameter for both comparison and bias.
    renderer.setRenderTarget(target);
    renderer.setClearDepth(.5);
    auto farStrip = quad(strip, vec4.call({}, {0, 1, 0, 1}), -.15, 0, 1);
    farStrip.get("material").set("depthFunc", GreaterDepth);
    call(comparisonScene, "add", {farStrip});
    for (const int units : {-47, 47}) {
        auto coplanar = quad(strip, vec4.call({}, {0, 0, 1, 1}), units < 0 ? .35 : .85, 1, 2);
        auto material = coplanar.get("material");
        material.set("depthFunc", LessDepth);
        material.set("polygonOffset", true);
        material.set("polygonOffsetUnits", units);
        call(comparisonScene, "add", {coplanar});
    }
    renderer.render(comparisonScene, camera);
    // The old and new comparisons pass at .75 and .25. The coplanar pair starts at the clear depth .5.
    const auto row = await(renderer.readRenderTargetPixelsAsync(target, 0, 8, 16, 1));
    require(row.get("length").strictEquals(16 * 4), "Unexpected depth comparison readback width");
    const std::array expected{red, green, blue, black};
    const std::array messages{"Cached comparison after depth mode change", "New comparison after depth mode change",
                              "New negative depth bias after depth mode change", "New positive depth bias after depth mode change"};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto offset = (4 * i + 2) * 4;
        for (std::size_t c = 0; c < expected[i].size(); ++c)
            require(row.get(JSValue(offset + c)).strictEquals(expected[i][c]), messages[i]);
    }

    call(target, "setSize", {12, 12});
    renderer.setRenderTarget(target);
    renderer.setClearDepth(.375);
    renderer.clear();
    const auto resizedCopy = depthCopy(12, forwardType);
    renderer.copyFramebufferToTexture(resizedCopy);
    renderer.setRenderTarget(nullptr);
    renderer.setSize(24, 24);
    renderer.setClearDepth(.625);
    renderer.clear();
    const auto screenCopy = depthCopy(24, forwardType);
    renderer.copyFramebufferToTexture(screenCopy);
    expectCopies(resizedCopy, screenCopy, baseCopy, {96, 159, 64},
        "Resizing must allocate forward depth for both the default framebuffer and the old render target");
}

void runReversedDefaultDepth(bool validation, bool stencil) {
    VulkanRendererParameters parameters{size, size, validation};
    parameters.reversedDepthBuffer = true;
    parameters.stencil = stencil;
    WebGPURenderer renderer(parameters);
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    await(renderer.init());
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    camera.set("coordinateSystem", WebGPUCoordinateSystem);
    call(camera, "updateProjectionMatrix");
    call(camera.get("position"), "set", {.1, 0, 4});
    require(camera.get("projectionMatrix").get("elements").get("10").strictEquals(-.25),
            "The camera must start with a forward WebGPU projection");
    require(renderer.getClearDepth() == 0, "Default reversed clear depth must be zero");
    renderer.setClearDepth(.875);
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto scene = nativeSceneConstructor().construct();
    const auto nearMesh = quad(nativePlaneGeometryConstructor().construct({1, 1}), vec4.call({}, {1, 0, 0, 1}), -.4, 2, 0);
    const auto farMesh = quad(nativePlaneGeometryConstructor().construct({2, 1}), vec4.call({}, {0, 0, 1, 1}), .1, 0, 1);
    call(scene, "add", {nearMesh, farMesh});
    renderer.render(scene, camera);
    const auto elements = camera.get("projectionMatrix").get("elements");
    require(camera.get("reversedDepth").strictEquals(true) && elements.get("10").strictEquals(.25) &&
            elements.get("14").strictEquals(1.25),
            "Renderer must rebuild the camera's projection even when its coordinate system already matches");
    const auto pixels = backend.readPixels();
    expectPixel(pixels, size / 4, red, "Near geometry occludes a later far draw with reversed depth");
    expectPixel(pixels, size * 3 / 4, blue, "Far geometry passes the reversed clear depth");

    const auto depthCopy = [&](int type) {
        auto texture = nativeDepthTextureConstructor().construct({size, size, type});
        if (stencil) texture.set("format", DepthStencilFormat);
        return texture;
    };
    const auto screenDepth = depthCopy(FloatType);
    renderer.copyFramebufferToTexture(screenDepth);
    expectFramebufferCopyFormatMismatch(renderer, depthCopy(stencil ? UnsignedInt248Type : UnsignedIntType),
        "Reversed default depth must reject a forward integer depth format");

    auto options = JSValue::object();
    options.set("stencilBuffer", stencil);
    const auto implicit = nativeRenderTargetConstructor().construct({size, size, options});
    const auto targetDepth = depthCopy(FloatType);
    renderer.setRenderTarget(implicit);
    renderer.render(scene, camera);
    renderer.copyFramebufferToTexture(targetDepth);
    renderer.setRenderTarget(nullptr);

    const auto texture = nativeTextureNodeBinding("texture");
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("depthTest", false);
    material.set("depthWrite", false);
    material.set("fragmentNode", vec4.call({}, {texture.call({}, {screenDepth}), texture.call({}, {targetDepth}), 1, 1}));
    renderer.render(textureScene(material), camera);
    const auto sampled = backend.readPixels();
    expectPixel(sampled, size / 4, size / 2, {191, 191, 255}, "Copied near depth is .75 on screen and offscreen", 1);
    expectPixel(sampled, size * 3 / 4, size / 2, {64, 64, 255}, "Copied far depth is .25 on screen and offscreen", 1);
    expectPixel(sampled, size / 2, size / 8, {32, 32, 255}, "Copied unwritten depth is 1 minus .875", 1);

    if (!stencil) runReversedDepthComparisons(renderer);
    runDepthModeChange(renderer, camera, stencil);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runMultisampledRenderTargetStore(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto nearScene = nativeSceneConstructor().construct();
    const auto farScene = nativeSceneConstructor().construct();
    const auto emptyScene = nativeSceneConstructor().construct();
    call(nearScene, "add", {quad(geometry, vec4.call({}, {1, 0, 0, 1}), .1, 2, 0)});
    call(farScene, "add", {quad(geometry, vec4.call({}, {0, 0, 1, 1}), .1, 0, 0)});

    auto options = JSValue::object();
    options.set("samples", 4);
    options.set("stencilBuffer", true);
    auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto expectColor = [&](RGB expected, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 8, 6, 1, 1));
        require(bytes.get("length").strictEquals(4), "Unexpected MSAA store test readback length");
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
            require(bytes.get(JSValue(channel)).strictEquals(expected[channel]), message);
        require(bytes.get("3").strictEquals(255), "The MSAA resolve lost the alpha channel");
    };

    auto& backend = renderer.vulkanBackend();
    const auto clearColor = backend.getClearColor();
    const auto clearAlpha = backend.getClearAlpha();
    backend.setClearColor(Color(0.0, 1.0, 0.0), 1);
    renderer.setRenderTarget(target);
    renderer.render(nearScene, camera);
    renderer.object().set("autoClear", false);
    renderer.render(farScene, camera);
    expectColor(red, "Stored depth should occlude the next render");

    target.set("storeMultisampledDepthBuffer", false);
    renderer.render(farScene, camera);
    expectColor(blue, "Discarded depth should clear before the next render");

    target.set("storeMultisampledDepthBuffer", true);
    renderer.render(nearScene, camera);
    renderer.render(emptyScene, camera);
    expectColor(red, "Stored color should survive the next render");

    target.set("storeMultisampledColorBuffer", false);
    target.set("storeMultisampledStencilBuffer", false);
    backend.setClearColor(clearColor, clearAlpha);
    renderer.render(emptyScene, camera);
    expectColor(green, "Discarded color should use the previous render context clear color");
    renderer.render(nearScene, camera);
    expectColor(red, "Discarded color should resolve drawn pixels before discarding the attachment");

    target.set("samples", 0);
    target.set("storeMultisampledDepthBuffer", false);
    renderer.object().set("autoClear", true);
    renderer.setRenderTarget(target);
    renderer.render(nearScene, camera);
    renderer.object().set("autoClear", false);
    renderer.render(farScene, camera);
    expectColor(red, "Multisampled store flags should not affect a single-sample target");
    renderer.object().set("autoClear", true);
    renderer.setRenderTarget(nullptr);
}

void runLayeredRenderTargets(WebGPURenderer& renderer, const JSValue& camera, std::uint32_t samples) {
    const auto tsl = nativeTSLBase();
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto makeScene = [&](RGB color, double z = 0) {
        const auto scene = nativeSceneConstructor().construct();
        const auto fragment = tsl.get("vec4").call({}, {color[0] / 255.0, color[1] / 255.0, color[2] / 255.0, 1});
        call(scene, "add", {quad(geometry, fragment, .1, z, 0)});
        return scene;
    };
    const auto redScene = makeScene(red);
    const auto blueScene = makeScene(blue);
    const auto greenScene = makeScene(green);
    const auto draw = [&](const JSValue& target, std::uint32_t layer, std::uint32_t mip, const JSValue& scene) {
        renderer.setRenderTarget(target, layer, mip);
        renderer.render(scene, camera);
    };
    const auto expectLayer = [&](const JSValue& target, std::uint32_t layer, RGB color, const char* message) {
        const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, 4, 4, 1, 1, 0, layer));
        require(pixel.get("length").strictEquals(4), "Unexpected array or cube readback length");
        for (std::size_t channel = 0; channel < color.size(); ++channel)
            require(pixel.get(JSValue(channel)).strictEquals(color[channel]), message);
    };
    const auto expectSample = [&](JSValue sample, RGB color, const char* message) {
        renderer.setRenderTarget(nullptr);
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", sample);
        renderer.render(textureScene(material), camera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, color, message);
    };

    auto options = JSValue::object();
    options.set("depth", 3);
    options.set("samples", samples);
    options.set("generateMipmaps", samples == 0);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    options.set("magFilter", NearestFilter);
    auto array = nativeRenderTargetConstructor().construct({16, 12, options});
    draw(array, 0, 0, redScene);
    draw(array, 2, 0, blueScene);
    expectLayer(array, 0, red, "Array layer 0 was changed by another layer");
    const auto uv = tsl.get("vec2").call({}, {.5, .5});
    const auto level = nativeTextureNodeBinding("textureLevel");
    if (samples == 0) {
        draw(array, 2, 1, greenScene);
        expectLayer(array, 2, blue, "Array readback should still read mip 0");
        const auto arrayMip = call(level.call({}, {array.get("texture"), uv, 1}), "depth", {2});
        expectSample(arrayMip, green, "Sampling array layer 2 at mip 1");
    } else {
        expectLayer(array, 2, blue, "MSAA color resolve should select the active array layer");
        array.set("resolveColorBuffer", false);
        draw(array, 2, 0, greenScene);
        expectLayer(array, 2, blue, "Disabling MSAA resolve should preserve the color texture");
        array.set("resolveColorBuffer", true);
        renderer.object().set("autoClear", false);
        draw(array, 2, 0, nativeSceneConstructor().construct());
        renderer.object().set("autoClear", true);
        expectLayer(array, 2, green, "Enabling resolve should copy stored MSAA color from layer 2");
        expectLayer(array, 0, red, "Resolving another layer should preserve layer 0");
        expectSample(call(level.call({}, {array.get("texture"), uv, 0}), "depth", {2}), green,
                     "Sampling resolved MSAA array layer 2");
    }

    const auto nearScene = makeScene(red, .5);
    for (const bool perLayerDepth : {false, true}) {
        auto depthOptions = JSValue::object();
        depthOptions.set("depth", 3);
        depthOptions.set("samples", samples);
        depthOptions.set("useArrayDepthTexture", perLayerDepth);
        const auto layeredDepth = nativeRenderTargetConstructor().construct({16, 12, depthOptions});
        draw(layeredDepth, 2, 0, blueScene);
        draw(layeredDepth, 0, 0, nearScene);
        renderer.object().set("autoClear", false);
        draw(layeredDepth, 2, 0, greenScene);
        renderer.object().set("autoClear", true);
        expectLayer(layeredDepth, 2, perLayerDepth ? green : blue, "Array depth did not respect useArrayDepthTexture");
    }

    auto cubeOptions = JSValue::object();
    cubeOptions.set("samples", samples);
    cubeOptions.set("minFilter", NearestFilter);
    cubeOptions.set("magFilter", NearestFilter);
    const auto cube = nativeCubeRenderTargetConstructor().construct({16, cubeOptions});
    draw(cube, 0, 0, redScene);
    draw(cube, 5, 0, blueScene);
    expectLayer(cube, 0, red, "Cube face +X was changed by another face");
    expectLayer(cube, 5, blue, "Reading cube face -Z");
    const auto sampleCube = nativeCubeTextureNodeBinding("cubeTexture");
    const auto vec3 = tsl.get("vec3");
    // CubeTextureNode flips the X component for the WebGPU coordinate system.
    expectSample(sampleCube.call({}, {cube.get("texture"), vec3.call({}, {-1, 0, 0})}), red,
                 "WebGPU cube direction -X samples the rendered +X face");
    expectSample(sampleCube.call({}, {cube.get("texture"), vec3.call({}, {0, 0, -1})}), blue,
                 "Sampling the rendered -Z cube face");

    if (samples == 4) {
        auto arrayDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
        auto cubeDepth = nativeDepthTextureConstructor().construct({16, 16, FloatType});
        options.set("depthTexture", arrayDepth);
        cubeOptions.set("depthTexture", cubeDepth);
        const auto depthArray = nativeRenderTargetConstructor().construct({16, 12, options});
        const auto depthCube = nativeCubeRenderTargetConstructor().construct({16, cubeOptions});
        const auto emptyScene = nativeSceneConstructor().construct();
        const auto checkStoredColors = [&](JSValue target, JSValue depthTexture, std::uint32_t first, std::uint32_t second,
                                           const char* firstMessage, const char* secondMessage) {
            target.set("storeMultisampledColorBuffer", true);
            // Keep the colors only in the multisampled attachments until after the depth update.
            target.set("resolveColorBuffer", false);
            draw(target, first, 0, redScene);
            draw(target, second, 0, blueScene);

            depthTexture.set("needsUpdate", true);
            target.set("resolveColorBuffer", true);
            renderer.object().set("autoClear", false);
            draw(target, second, 0, emptyScene);
            draw(target, first, 0, emptyScene);
            renderer.object().set("autoClear", true);
            expectLayer(target, first, red, firstMessage);
            expectLayer(target, second, blue, secondMessage);
        };
        checkStoredColors(depthArray, arrayDepth, 1, 2,
                          "Depth update lost stored MSAA color in array layer 1",
                          "Depth update lost stored MSAA color in array layer 2");
        checkStoredColors(depthCube, cubeDepth, 3, 5,
                          "Depth update lost stored MSAA color in cube face 3",
                          "Depth update lost stored MSAA color in cube face 5");
        renderer.setRenderTarget(nullptr);
    }
}

void runTextureGather(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec2 = tsl.get("vec2");
    const auto center = vec2.call({}, {.5, .5});
    const auto texture = nativeTextureNodeBinding("texture");

    const auto expectGather = [&](const JSValue& node, const std::array<int, 4>& expected, const char* message) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", node);
        renderer.render(textureScene(material), camera);
        const auto pixels = renderer.vulkanBackend().readPixels();
        expectPixel(pixels, 24, 24, {std::uint8_t(expected[0]), std::uint8_t(expected[1]), std::uint8_t(expected[2])}, message, 1);
        const auto alpha = pixels[(24 * size + 24) * 4 + 3];
        if (std::abs(int(alpha) - expected[3]) > 1) {
            throw std::runtime_error(std::string(message) + " expected fourth component " +
                std::to_string(expected[3]) + ", got " + std::to_string(alpha));
        }
    };

    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 1});
    const auto fragment = tsl.get("vec4").call({}, {1, 1, 1, 1});
    // Depth rows are [.375, .875] and [.625, .125], starting at the top.
    const auto topLeft = quad(geometry, fragment, -.4, 1.5, 0);
    const auto topRight = quad(geometry, fragment, .6, -.5, 1);
    const auto bottomLeft = quad(geometry, fragment, -.4, .5, 2);
    const auto bottomRight = quad(geometry, fragment, .6, 2.5, 3);
    topLeft.get("position").set("y", .5);
    topRight.get("position").set("y", .5);
    bottomLeft.get("position").set("y", -.5);
    bottomRight.get("position").set("y", -.5);
    call(scene, "add", {topLeft, topRight, bottomLeft, bottomRight});

    for (const int samples : {0, 4}) {
        auto depthTexture = nativeDepthTextureConstructor().construct({2, 2, FloatType});
        if (samples == 0) depthTexture.set("compareFunction", LessEqualCompare);
        auto options = JSValue::object();
        options.set("samples", samples);
        options.set("depthTexture", depthTexture);
        const auto target = nativeRenderTargetConstructor().construct({2, 2, options});
        renderer.setRenderTarget(target);
        renderer.render(scene, camera);
        renderer.setRenderTarget(nullptr);

        const auto depth = texture.call({}, {depthTexture, center});
        const auto gather = call(depth, "gather");
        // The four components are bottom left, bottom right, top right, top left.
        expectGather(gather, {159, 32, 223, 96}, samples == 0 ? "Depth gather" : "MSAA depth gather from sample 0");
        if (samples == 0) {
            expectGather(call(gather, "compare", {.625}), {255, 0, 255, 0}, "LessEqualCompare depth gather");
        } else {
            const auto offset = tsl.get("ivec2").call({}, {-1, 0});
            expectGather(call(gather, "offset", {offset}), {159, 159, 96, 96}, "MSAA depth gather clamps the offset left edge");
            const auto outside = vec2.call({}, {1.25, .5});
            const auto right = call(texture.call({}, {depthTexture, outside}), "gather");
            expectGather(right, {32, 32, 223, 223}, "MSAA depth gather clamps the right edge");
        }
    }

    const auto bytes = nativeGlobalBinding("Uint8Array").construct({16});
    setTexel(bytes, 0, {32, 16, 224});
    setTexel(bytes, 1, {48, 80, 208});
    setTexel(bytes, 2, {64, 112, 192});
    setTexel(bytes, 3, {96, 176, 160});
    auto color = nativeDataTextureConstructor().construct({bytes, 2, 2});
    color.set("minFilter", LinearFilter);
    color.set("magFilter", LinearFilter);
    color.set("needsUpdate", true);
    expectGather(call(texture.call({}, {color, center}), "gather", {1}), {112, 176, 80, 16}, "RGBA8 green channel gather");
}

void runDataArrayTexture(WebGPURenderer& renderer, const JSValue& camera) {
    const auto target = nativeRenderTargetConstructor().construct({8, 8});
    renderer.setRenderTarget(target);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("blending", NoBlending);
    const auto scene = textureScene(material);
    const auto ivec2 = nativeTSLBaseBinding("ivec2");
    const auto vec2 = nativeTSLBaseBinding("vec2");
    const auto integer = nativeTSLBaseBinding("int");
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto sample = nativeTextureNodeBinding("texture");
    using RGBA = std::array<int, 4>;
    const auto expect = [&](const JSValue& array, int layer, const RGBA& expected, const char* message,
                            int x = 0, int y = 0, int mip = 0, bool filter = false) {
        const auto node = filter ? sample.call({}, {array, vec2.call({}, {.5})}) :
            load.call({}, {array, ivec2.call({}, {x, y}), integer.call({}, {mip})});
        material.set("fragmentNode", call(node, "depth", {integer.call({}, {layer})}));
        call(material, "dispose");
        renderer.render(scene, camera);
        const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, 4, 4, 1, 1));
        require(pixel.get("length").strictEquals(4), "Array texture pixel readback is not RGBA");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            const auto actual = int(pixel.get(JSValue(channel)).toNumber());
            if (std::abs(actual - expected[channel]) > (filter || mip > 0 ? 1 : 0))
                throw std::runtime_error(std::string(message) + " channel " + std::to_string(channel) +
                    " expected " + std::to_string(expected[channel]) + ", got " + std::to_string(actual));
        }
    };

    // Reference pixels from WebGPU with the pinned three.js revision 11738a9d55e50.
    const auto uint8 = nativeGlobalBinding("Uint8Array");
    const auto backing = uint8.construct({56});
    call(backing, "fill", {233});
    auto bytes = call(backing, "subarray", {4, 52});
    const auto write = [](JSValue data, std::size_t index, const RGBA& texel) {
        for (std::size_t channel = 0; channel < texel.size(); ++channel)
            data.set(JSValue(index * 4 + channel), texel[channel]);
    };
    for (int z = 0; z < 3; ++z) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 2; ++x) {
                write(bytes, x + 2 * (y + 2 * z), {12 + x * 40 + y * 16 + z * 8, 24 + x * 12 + y * 48 + z * 4,
                    36 + x * 8 + y * 4 + z * 56, 48 + x * 4 + y * 8 + z * 20});
            }
        }
    }
    const auto image = [](const JSValue& data, int size) {
        auto result = JSValue::object();
        result.set("data", data);
        result.set("width", size);
        result.set("height", size);
        result.set("depth", 3);
        return result;
    };
    const auto constructor = nativeDataArrayTextureConstructor();
    auto array = constructor.construct({bytes, 2, 2, 3});
    const auto observed = JSValue::array();
    array.set("onUpdate", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        require(receiver.strictEquals(captures[0]) && args.size() == 1 && args[0].strictEquals(receiver),
            "DataArrayTexture.onUpdate receives the original texture as its receiver and argument");
        const auto layers = receiver.get("layerUpdates");
        auto state = JSValue::array();
        call(state, "push", {layers.get("size"), receiver.get("updateRanges").get("length"), call(layers, "has", {1})});
        call(captures[1], "push", {state});
        return {};
    }, {array, observed}));
    const auto assertUpdate = [&](std::size_t count, bool pending) {
        require(observed.length() == count, "Unexpected DataArrayTexture onUpdate count");
        const int size = pending ? 1 : 0;
        require(array.get("layerUpdates").get("size").strictEquals(size) &&
            array.get("updateRanges").get("length").strictEquals(size), "Unexpected pending DataArrayTexture updates");
        if (!count) return;
        const auto state = observed.get(JSValue(count - 1));
        require(state.get(JSValue(0)).strictEquals(size) && state.get(JSValue(1)).strictEquals(size) &&
            state.get(JSValue(2)).strictEquals(pending), "DataArrayTexture ranges have the wrong state in onUpdate");
    };
    expect(array, 0, {0, 0, 0, 0}, "Version-zero array has a transparent one-layer image");
    assertUpdate(0, false);
    call(array, "addLayerUpdate", {2});
    call(array, "addLayerUpdate", {2});
    call(array, "addUpdateRange", {0, 4});
    array.set("needsUpdate", true);
    expect(array, 2, {84, 92, 160, 100}, "Sparse upload reads the entire selected layer from the offset view", 1, 1);
    expect(array, 0, {0, 0, 0, 0}, "Untouched layer after first sparse upload");
    assertUpdate(1, false);
    write(bytes, 4, {9, 88, 129, 32});
    write(bytes, 11, {17, 19, 21, 23});
    call(array, "addLayerUpdate", {1});
    call(array, "addUpdateRange", {0, 4});
    auto source = array.get("source");
    source.set("dataReady", false);
    array.set("needsUpdate", true);
    expect(array, 1, {0, 0, 0, 0}, "Unready source skips the selected layer upload");
    assertUpdate(2, true);
    source.set("dataReady", true);
    expect(array, 1, {0, 0, 0, 0}, "Data readiness does not invalidate the current version");
    assertUpdate(2, true);
    array.set("needsUpdate", true);
    expect(array, 1, {9, 88, 129, 32}, "A later version uploads the retained selection");
    expect(array, 2, {84, 92, 160, 100}, "Sparse upload keeps other layers", 1, 1);
    assertUpdate(3, false);
    call(array, "dispose");
    expect(array, 2, {17, 19, 21, 23}, "Dispose triggers an upload at the existing version", 1, 1);
    expect(array, 0, {12, 24, 36, 48}, "Cleared selection uploads all layers after disposal");
    assertUpdate(4, false);
    array.set("magFilter", LinearFilter);
    array.set("minFilter", LinearFilter);
    expect(array, 0, {40, 54, 42, 54}, "Linear filtering stays within the chosen layer", 0, 0, 0, true);
    assertUpdate(4, false);

    auto flipped = constructor.construct({bytes, 2, 2, 3});
    flipped.set("flipY", true);
    flipped.set("needsUpdate", true);
    expect(flipped, 0, {28, 72, 40, 56}, "A full array upload flips each layer");
    const auto positions = uint8.construct({12});
    write(positions, 0, {71, 83, 95, 107});
    write(positions, 1, {102, 91, 80, 69});
    write(positions, 2, {61, 72, 83, 94});
    flipped.set("image", image(positions, 1));
    call(flipped, "addLayerUpdate", {1});
    flipped.set("needsUpdate", true);
    expect(flipped, 1, {102, 91, 80, 69}, "A partial layer write flips to the bottom of the allocated layer", 0, 1);
    expect(flipped, 1, {9, 88, 129, 32}, "A partial flip reverses the retained rows in the selected layer");
    expect(flipped, 0, {28, 72, 40, 56}, "A partial flip preserves unselected layers");
    call(flipped, "addLayerUpdate", {2});
    call(flipped, "addLayerUpdate", {0});
    flipped.set("needsUpdate", true);
    expect(flipped, 0, {71, 83, 95, 107}, "A partial flip of multiple layers writes layer zero", 0, 1);
    expect(flipped, 2, {61, 72, 83, 94}, "A partial flip of multiple layers writes layer two", 0, 1);
    expect(flipped, 1, {9, 88, 129, 32}, "A partial flip of multiple layers preserves the gap");

    auto manual = constructor.construct({bytes, 2, 2, 3});
    auto mipmaps = JSValue::array();
    for (const int size : {2, 1}) {
        const auto data = uint8.construct({size * size * 12});
        call(data, "fill", {size == 2 ? 33 : 255});
        call(mipmaps, "push", {image(data, size)});
    }
    manual.set("mipmaps", mipmaps);
    manual.set("minFilter", NearestMipmapNearestFilter);
    manual.set("needsUpdate", true);
    expect(manual, 2, {28, 32, 148, 88}, "Manual mips do not replace the array's base image");
    expect(manual, 2, {0, 0, 0, 0}, "Manual mips allocate levels without writing their texels", 0, 0, 1);

    auto generated = constructor.construct({bytes, 2, 2, 3});
    generated.set("generateMipmaps", true);
    generated.set("minFilter", NearestMipmapNearestFilter);
    generated.set("needsUpdate", true);
    expect(generated, 0, {40, 54, 42, 54}, "Generate array mipmaps for layer zero", 0, 0, 1);
    expect(generated, 2, {39, 44, 119, 75}, "Generate array mipmaps independently for layer two", 0, 0, 1);

    const auto replacement = uint8.construct({48});
    for (int texel = 0; texel < 4; ++texel) write(replacement, texel, {201, 113, 71, 239});
    generated.set("image", image(replacement, 2));
    generated.set("clearLayerUpdates", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        captures[0].call(self);
        auto texture = self;
        texture.set("mipmapsAutoUpdate", false);
        return {};
    }, {generated.get("clearLayerUpdates")}));
    call(generated, "addLayerUpdate", {0});
    generated.set("needsUpdate", true);
    expect(generated, 0, {201, 113, 71, 239}, "Layer cleanup follows the base upload");
    expect(generated, 0, {40, 54, 42, 54}, "Layer cleanup can suppress mipmap regeneration", 0, 0, 1);
    generated.set("clearUpdateRanges", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        captures[0].call(self);
        auto texture = self;
        texture.set("mipmapsAutoUpdate", true);
        return {};
    }, {generated.get("clearUpdateRanges")}));
    call(generated, "addLayerUpdate", {0});
    generated.set("needsUpdate", true);
    expect(generated, 0, {201, 113, 71, 239}, "Range cleanup can re-enable mipmap regeneration", 0, 0, 1);
    expect(generated, 2, {39, 44, 119, 75}, "Regenerated array mipmaps preserve unmodified layers", 0, 0, 1);

    auto single = constructor.construct({call(bytes, "subarray", {0, 16}), 2, 2, 1});
    single.set("needsUpdate", true);
    expect(single, 0, {52, 36, 44, 52}, "A one-layer texture keeps its array view", 1);
    renderer.setRenderTarget(nullptr);
}

void runData3DTexture(WebGPURenderer& renderer, const JSValue& camera) {
    const auto target = nativeRenderTargetConstructor().construct({8, 8});
    renderer.setRenderTarget(target);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("blending", NoBlending);
    const auto scene = textureScene(material);
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto sample = nativeTexture3DNodeBinding("texture3D");
    const auto sampleLevel = nativeTexture3DNodeBinding("texture3DLevel");
    using RGBA = std::array<int, 4>;
    const auto expect = [&](const JSValue& fragment, const RGBA& expected, const char* message, int tolerance = 0) {
        material.set("fragmentNode", fragment);
        call(material, "dispose");
        renderer.render(scene, camera);
        const auto pixel = await(renderer.readRenderTargetPixelsAsync(target, 4, 4, 1, 1));
        require(pixel.get("length").strictEquals(4), "Volume texture pixel readback is not RGBA");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            const auto actual = int(pixel.get(JSValue(channel)).toNumber());
            if (std::abs(actual - expected[channel]) > tolerance)
                throw std::runtime_error(std::string(message) + " channel " + std::to_string(channel) +
                    " expected " + std::to_string(expected[channel]) + ", got " + std::to_string(actual));
        }
    };

    // Fixed upstream WebGPU fixture. Prefix and suffix bytes remain outside the texture view.
    const auto uint8 = nativeGlobalBinding("Uint8Array");
    const auto backing = uint8.construct({56});
    call(backing, "fill", {233});
    auto bytes = call(backing, "subarray", {4, 52});
    const auto write = [&](std::size_t index, const RGBA& texel) {
        for (std::size_t channel = 0; channel < texel.size(); ++channel)
            bytes.set(JSValue(index * 4 + channel), texel[channel]);
    };
    for (int z = 0; z < 2; ++z) {
        for (int y = 0; y < 2; ++y) {
            for (int x = 0; x < 3; ++x) {
                write(x + 3 * (y + 2 * z), {17 + 41 * x + 3 * y + 6 * z, 23 + 7 * x + 53 * y + 14 * z,
                    31 + 11 * x + 13 * y + 67 * z, 59 + 5 * x + 9 * y + 17 * z});
            }
        }
    }
    const auto constructor = nativeData3DTextureConstructor();
    auto volume = constructor.construct({bytes, 3, 2, 2});
    const auto uv0 = vec3.call({}, {1. / 6, .25, .25});
    const auto uv1 = vec3.call({}, {5. / 6, .75, .75});
    const auto center = vec3.call({}, {.5});
    const auto first = sample.call({}, {volume, uv0});
    const auto last = sample.call({}, {volume, uv1});
    auto observed = JSValue::array();
    volume.set("onUpdate", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        require(receiver.strictEquals(captures[0]) && args.size() == 1 && args[0].strictEquals(receiver),
            "Data3DTexture.onUpdate receives the original texture as its receiver and argument");
        call(captures[1], "push", {receiver.get("updateRanges").get("length")});
        return {};
    }, {volume, observed}));
    volume.set("needsUpdate", true);
    expect(first, {17, 23, 31, 59}, "First voxel of the native ArrayBufferView");
    expect(last, {108, 104, 133, 95}, "Last voxel of the native ArrayBufferView");
    volume.set("magFilter", LinearFilter);
    volume.set("minFilter", LinearFilter);
    expect(sample.call({}, {volume, center}), {62, 63, 82, 77}, "Linearly filtered volume center", 1);
    require(observed.length() == 1 && observed.get(JSValue(0)).strictEquals(0), "Sampler changes preserve the Data3DTexture version");

    call(volume, "addUpdateRange", {0, 4});
    write(11, {108, 49, 201, 73});
    auto textureSource = volume.get("source");
    textureSource.set("dataReady", false);
    volume.set("needsUpdate", true);
    expect(last, {108, 104, 133, 95}, "An unready source preserves the existing volume pixels");
    require(observed.length() == 2 && observed.get(JSValue(1)).strictEquals(1), "An unready source calls onUpdate before clearing any ranges");
    textureSource.set("dataReady", true);
    expect(last, {108, 104, 133, 95}, "Data readiness alone does not invalidate the volume version");
    require(observed.length() == 2, "An unchanged volume version skips onUpdate");
    volume.set("needsUpdate", true);
    expect(last, {108, 49, 201, 73}, "Data3DTexture upload includes voxels outside updateRanges");
    require(observed.length() == 3 && observed.get(JSValue(2)).strictEquals(0), "Volume upload clears ranges before onUpdate");
    call(volume, "dispose");
    write(11, {28, 177, 132, 124});
    expect(last, {28, 177, 132, 124}, "Disposed Data3DTexture uploads at its existing version");
    require(observed.length() == 4 && observed.get(JSValue(3)).strictEquals(0), "A reuploaded volume fires onUpdate again");
    volume.set("onUpdate", nullptr);

    auto floatBacking = nativeGlobalBinding("Float32Array").construct({6});
    const std::array floatTexels{55., -.25, .375, 1.25, .625, 33.};
    for (std::size_t i = 0; i < floatTexels.size(); ++i) floatBacking.set(JSValue(i), floatTexels[i]);
    auto floatVolume = constructor.construct({call(floatBacking, "subarray", {1, 5}), 1, 1, 1});
    floatVolume.set("type", FloatType);
    floatVolume.set("needsUpdate", true);
    const auto floatSample = sampleLevel.call({}, {floatVolume, center, 0});
    expect(call(call(floatSample, "mul", {.5}), "add", {.25}), {32, 112, 223, 143}, "RGBA32F volume preserves all four components");

    // Fixed WebGPU rejects its 2D default view when the shader expects a 3D image.
    auto coldVolume = constructor.construct({bytes, 3, 2, 2});
    const auto coldSample = sample.call({}, {coldVolume, uv0});
    bool rejectedDefault = false;
    try {
        expect(coldSample, {17, 23, 31, 59}, "A version-zero Data3DTexture should be rejected");
    } catch (const std::invalid_argument& error) {
        rejectedDefault = std::string_view(error.what()) == "A WebGPU Data3DTexture requires needsUpdate before sampling";
    }
    require(rejectedDefault, "Vulkan must reject the 2D placeholder before binding it as a 3D texture");
    coldVolume.set("needsUpdate", true);
    expect(coldSample, {17, 23, 31, 59}, "Data3DTexture can upload after rejecting its 2D placeholder");

    auto manual = constructor.construct({bytes, 3, 2, 2});
    auto mipmaps = JSValue::array();
    for (const int count : {48, 4}) {
        auto mip = JSValue::object();
        const auto data = uint8.construct({count});
        call(data, "fill", {255});
        mip.set("data", data);
        mip.set("width", count == 48 ? 3 : 1);
        mip.set("height", count == 48 ? 2 : 1);
        mip.set("depth", count == 48 ? 2 : 1);
        call(mipmaps, "push", {mip});
    }
    manual.set("mipmaps", mipmaps);
    manual.set("minFilter", NearestMipmapNearestFilter);
    manual.set("needsUpdate", true);
    expect(sampleLevel.call({}, {manual, uv0, 0}), {17, 23, 31, 59}, "Manual mip levels do not replace Data3DTexture.image");
    expect(sampleLevel.call({}, {manual, uv0, 1}), {0, 0, 0, 0}, "Higher Data3DTexture mip levels remain zero");

    renderer.setRenderTarget(nullptr);
}

void runVolumeRenderTargets(WebGPURenderer& renderer, const JSValue& camera) {
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto scene = nativeSceneConstructor().construct();
    const auto mesh = quad(geometry, vec4.call({}, {1, 0, 0, 1}), .1, 0, 0);
    call(scene, "add", {mesh});

    auto options = JSValue::object();
    options.set("generateMipmaps", true);
    options.set("mipmapsAutoUpdate", false);
    options.set("minFilter", NearestMipmapNearestFilter);
    options.set("magFilter", NearestFilter);
    const auto volume = nativeRenderTarget3DConstructor().construct({16, 12, 5, options});
    const auto texture = volume.get("texture");
    require(volume.get("isRenderTarget3D").strictEquals(true) && texture.get("isData3DTexture").strictEquals(true) &&
            texture.get("renderTarget").strictEquals(volume), "RenderTarget3D texture shape or ownership differs from three.js");

    const auto draw = [&](std::uint32_t slice, std::uint32_t mip, RGB color) {
        mesh.get("material").set("fragmentNode", vec4.call({}, {color[0] / 255., color[1] / 255., color[2] / 255., 1}));
        renderer.setRenderTarget(volume, slice, mip);
        renderer.render(scene, camera);
    };
    draw(1, 0, red);
    draw(4, 0, blue);
    draw(1, 1, green);
    const auto expectSlice = [&](const JSValue& target, std::uint32_t slice, std::uint32_t attachment,
                                 RGB color, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 4, 4, 1, 1, attachment, slice));
        require(bytes.get("length").strictEquals(4), "Unexpected volume readback size");
        for (std::size_t channel = 0; channel < color.size(); ++channel)
            require(bytes.get(JSValue(channel)).strictEquals(color[channel]), message);
    };
    expectSlice(volume, 1, 0, red, "Volume readback uses mip 0 and the requested slice");
    expectSlice(volume, 4, 0, blue, "Drawing a mip did not alter a different base slice");

    renderer.setRenderTarget(nullptr);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto sample = nativeTexture3DNodeBinding("texture3DLevel");
    const auto uvw = tsl.get("vec3").call({}, {.5, .5, .75});
    material.set("fragmentNode", sample.call({}, {texture, uvw, 1}));
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, green, "WGSL samples a rendered nonzero 3D mip and slice");

    bool rejected = false;
    try {
        draw(2, 1, red);
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "A 3D slice must be in range for the selected mip");

    mesh.get("position").set("z", 1);
    draw(1, 0, red);
    auto rendererObject = renderer.object();
    rendererObject.set("autoClear", false);
    mesh.get("position").set("z", 0);
    draw(4, 0, green);
    rendererObject.set("autoClear", true);
    expectSlice(volume, 4, 0, blue, "Volume slices at the same mip share default depth");

    call(volume, "setSize", {10, 8, 7});
    draw(6, 0, magenta);
    expectSlice(volume, 6, 0, magenta, "Resizing a 3D target retained its volume texture type");

    auto mrtOptions = JSValue::object();
    mrtOptions.set("count", 2);
    const auto mrtTarget = nativeRenderTarget3DConstructor().construct({16, 12, 3, mrtOptions});
    mrtTarget.get("textures").get("0").set("name", "output");
    mrtTarget.get("textures").get("1").set("name", "auxColor");
    auto outputs = JSValue::object();
    outputs.set("output", nativePropertyNodeBinding("output"));
    outputs.set("auxColor", vec4.call({}, {0, 1, 0, 1}));
    auto mrtMaterial = mesh.get("material");
    mrtMaterial.set("fragmentNode", nullptr);
    mrtMaterial.set("colorNode", tsl.get("vec3").call({}, {1, 0, 0}));
    renderer.setMRT(nativeMRTNodeBinding("mrt").call({}, {outputs})).setRenderTarget(mrtTarget, 2);
    renderer.render(scene, camera);
    renderer.setMRT(nullptr).setRenderTarget(nullptr);
    expectSlice(mrtTarget, 2, 0, red, "MRT writes its primary volume slice");
    expectSlice(mrtTarget, 2, 1, green, "MRT writes its auxiliary volume slice");
}

void runArrayCameraDepthLayers(WebGPURenderer& renderer, const JSValue& singleCamera, std::uint32_t samples,
                               bool explicitDepth) {
    auto cameras = JSValue::array();
    for (std::uint32_t layer = 0; layer < 2; ++layer) {
        auto view = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
        view.get("position").set("z", 4);
        // Per-layer passes use the target viewport, even when subcamera viewports are present.
        view.set("viewport", nativeVector4Constructor().construct({0, 0, 2, 2}));
        call(view.get("layers"), "set", {layer});
        call(view, "updateMatrixWorld");
        call(cameras, "push", {view});
    }
    const auto camera = nativeArrayCameraConstructor().construct({cameras});
    call(camera.get("layers"), "enable", {1});

    auto options = JSValue::object();
    options.set("depth", 3);
    options.set("samples", samples);
    JSValue depth;
    if (samples == 0 && !explicitDepth) {
        options.set("generateMipmaps", true);
        options.set("minFilter", NearestMipmapNearestFilter);
    }
    if (explicitDepth) {
        depth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
        depth.get("image").set("depth", 3);
        if (samples == 0) depth.set("compareFunction", LessEqualCompare);
        options.set("depthTexture", depth);
    } else {
        options.set("useArrayDepthTexture", true);
    }
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 1.5});
    const auto scene = nativeSceneConstructor().construct();
    const auto index = tsl.get("float").call({}, {nativeCameraBinding("cameraIndex")});
    const auto color = vec4.call({}, {call(index, "oneMinus"), 0, index, 1});
    const auto near = quad(geometry, color, 0, 2, 0);
    const auto far = quad(geometry, color, 0, 0, 0);
    call(far.get("layers"), "set", {1});
    call(scene, "add", {near, far});
    const auto expectLayer = [&](std::uint32_t layer, RGB expected, const char* message,
                                 std::uint32_t x = 8, std::uint32_t y = 6) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, x, y, 1, 1, 0, layer));
        for (std::size_t channel = 0; channel < expected.size(); ++channel)
            require(bytes.get(JSValue(channel)).strictEquals(expected[channel]), message);
    };

    const auto sentinel = nativeSceneConstructor().construct();
    call(sentinel, "add", {quad(geometry, vec4.call({}, {1, 0, 1, 1}), .1, 0, 0)});
    renderer.setRenderTarget(target, 2);
    renderer.render(sentinel, singleCamera);
    renderer.render(scene, camera);
    require(renderer.getRenderTarget().strictEquals(target) && renderer.getActiveCubeFace() == 2,
            "Layer replay changed the public render target selection");
    expectLayer(0, red, "ArrayCamera layer zero uses its corresponding color and depth view");
    expectLayer(1, blue, "ArrayCamera layer one uses its corresponding color and depth view");
    expectLayer(2, magenta, "ArrayCamera leaves unaddressed layers intact");

    const auto overlap = nativeSceneConstructor().construct();
    const auto greenNode = vec4.call({}, {0, 1, 0, 1});
    const auto middle = quad(geometry, greenNode, 0, 1, 0);
    call(middle.get("layers"), "enable", {1});
    call(overlap, "add", {middle});
    auto rendererObject = renderer.object();
    rendererObject.set("autoClear", false);
    renderer.render(overlap, camera);
    rendererObject.set("autoClear", true);
    expectLayer(0, red, "Layer zero retained the closer depth with autoClear disabled");
    expectLayer(1, green, "Layer one used its own farther depth with autoClear disabled");

    if (samples == 0 && !explicitDepth) {
        const auto level = nativeTextureNodeBinding("textureLevel");
        const auto uv = tsl.get("vec2").call({}, {.5, .5});
        const auto first = call(level.call({}, {target.get("texture"), uv, 1}), "depth", {0});
        const auto second = call(level.call({}, {target.get("texture"), uv, 1}), "depth", {1});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {first.get("r"), second.get("g"), 0, 1}));
        renderer.setRenderTarget(nullptr);
        renderer.render(textureScene(material), singleCamera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, yellow, "Mipmaps contain both replayed color layers");
    }

    if (explicitDepth && samples == 0) {
        require(depth.get("isArrayTexture").strictEquals(true) && depth.get("image").get("depth").strictEquals(3),
                "Explicit array depth texture shape differs from three.js");
        const auto load = nativeTextureNodeBinding("textureLoad");
        const auto coord = tsl.get("ivec2").call({}, {8, 6});
        const auto first = call(load.call({}, {depth, coord}), "depth", {0});
        const auto second = call(load.call({}, {depth, coord}), "depth", {1});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {first, second, 0, 1}));
        renderer.setRenderTarget(nullptr);
        renderer.render(textureScene(material), singleCamera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {64, 128, 0}, "Depth array sampling selects independent layers", 1);

        const auto texture = nativeTextureNodeBinding("texture");
        const auto uv = tsl.get("vec2").call({}, {.5, .5});
        const auto compare = [&](int layer) {
            return call(call(texture.call({}, {depth, uv}), "depth", {layer}), "compare", {.4});
        };
        auto comparisonMaterial = nativeMeshBasicNodeMaterialConstructor().construct();
        comparisonMaterial.set("fragmentNode", vec4.call({}, {compare(0), compare(1), 0, 1}));
        renderer.render(textureScene(comparisonMaterial), singleCamera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, green, "Depth array comparison uses the selected layer");
    }

    if (explicitDepth && samples == 4) {
        const auto copiedDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
        const auto deferredDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
        auto copyOptions = JSValue::object();
        copyOptions.set("depthTexture", copiedDepth);
        const auto copyTarget = nativeRenderTargetConstructor().construct({16, 12, copyOptions});
        renderer.setRenderTarget(copyTarget);
        const auto layerZeroCamera = cameras.get("0");
        renderer.render(sentinel, layerZeroCamera);
        // The sentinel writes depth .75. A copy into the array writes primary layer zero.
        renderer.copyFramebufferToTexture(depth);
        renderer.copyFramebufferToTexture(deferredDepth);
        renderer.render(nativeSceneConstructor().construct(), layerZeroCamera);

        renderer.setRenderTarget(target, 2);
        const auto multisampledCopy = nativeDepthTextureConstructor().construct({16, 12, FloatType});
        bool mismatchedSamplesRejected = false;
        try {
            renderer.copyFramebufferToTexture(multisampledCopy);
        } catch (const std::invalid_argument& error) {
            mismatchedSamplesRejected = std::string_view(error.what()).find("sample count") != std::string_view::npos;
        }
        require(mismatchedSamplesRejected, "The primary depth array cannot be copied to a four-sample destination");
        renderer.copyFramebufferToTexture(copiedDepth);

        auto copyMesh = middle;
        copyMesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            call(args[0], "copyFramebufferToTexture", {captures[0]});
            return {};
        }, {deferredDepth}));
        rendererObject.set("autoClear", false);
        renderer.render(overlap, camera);
        rendererObject.set("autoClear", true);
        expectLayer(0, red, "A write to the primary depth array must leave the multisampled attachment intact");

        const auto load = nativeTextureNodeBinding("textureLoad");
        const auto coord = tsl.get("ivec2").call({}, {8, 6});
        const auto first = call(load.call({}, {depth, coord}), "depth", {0});
        const auto second = call(load.call({}, {depth, coord}), "depth", {1});
        const auto copied = load.call({}, {copiedDepth, coord});
        const auto deferred = load.call({}, {deferredDepth, coord});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        // The direct copy selects primary layer zero and ArrayCamera ends with layer one.
        const auto untouched = call(call(deferred, "oneMinus"), "mul", {call(second, "oneMinus")});
        material.set("fragmentNode", vec4.call({}, {first, copied, untouched, 1}));
        renderer.setRenderTarget(nullptr);
        renderer.render(textureScene(material), singleCamera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {191, 191, 255},
                    "A direct depth copy selects primary layer zero and ArrayCamera ends with layer one", 1);
    }

    if (!explicitDepth && samples == 4) {
        const auto copiedDepth = nativeDepthTextureConstructor().construct({16, 12});
        renderer.setRenderTarget(nativeRenderTargetConstructor().construct({16, 12}));
        renderer.render(sentinel, cameras.get("0"));
        renderer.copyFramebufferToTexture(copiedDepth);
        renderer.setRenderTarget(target, 2);
        renderer.copyFramebufferToTexture(copiedDepth);

        const auto coord = tsl.get("ivec2").call({}, {8, 6});
        const auto copied = nativeTextureNodeBinding("textureLoad").call({}, {copiedDepth, coord});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {copied, call(copied, "oneMinus"), 0, 1}));
        renderer.setRenderTarget(nullptr);
        renderer.render(textureScene(material), singleCamera);
        expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, green,
                    "An implicit MSAA depth array copies its untouched primary layer in the default depth format", 1);
    }

    // A view with no draws still clears its attachment at the start of its pass.
    call(scene, "remove", {far});
    renderer.setRenderTarget(target, 2);
    renderer.render(scene, camera);
    expectLayer(0, red, "Nonempty ArrayCamera layer rendered after clear");
    expectLayer(1, black, "Empty ArrayCamera layer was cleared");
    expectLayer(2, magenta, "Clearing views left unrelated array layers intact");
    renderer.setRenderTarget(nullptr);
}

void runFramebufferCopies(WebGPURenderer& renderer, const JSValue& camera) {
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto source = nativeRenderTargetConstructor().construct({16, 12});
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 2});
    call(scene, "add", {quad(geometry, vec4.call({}, {1, 0, 0, 1}), -.4, 0, 0),
                        quad(geometry, vec4.call({}, {0, 1, 0, 1}), .6, 0, 1)});
    renderer.setRenderTarget(source);
    renderer.render(scene, camera);

    const auto framebuffer = nativeFramebufferTextureConstructor().construct({4, 4});
    renderer.copyFramebufferToTexture(framebuffer, nativeVector2Constructor().construct({10.8, 4.9}));
    const auto sample = [&](const JSValue& node) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", node);
        renderer.setRenderTarget(nullptr);
        renderer.render(textureScene(material), camera);
        return renderer.vulkanBackend().readPixels();
    };
    const auto uv = tsl.get("vec2").call({}, {.5, .5});
    const auto texture = nativeTextureNodeBinding("texture");
    expectPixel(sample(texture.call({}, {framebuffer, uv})), 24, 24, green,
                "Vector2 selects the copied origin and uses the destination size");

    renderer.setRenderTarget(source);
    renderer.copyFramebufferToTexture(framebuffer, nativeVector4Constructor().construct({2.2, 4.8, 4.7, 4.7}));
    expectPixel(sample(texture.call({}, {framebuffer, uv})), 24, 24, red,
                "Vector4 selects and floors the source rectangle");

    const auto depth = nativeDepthTextureConstructor().construct({16, 12});
    renderer.setRenderTarget(source);
    renderer.copyFramebufferToTexture(depth);
    const auto depthSample = texture.call({}, {depth, uv});
    expectPixel(sample(vec4.call({}, {depthSample, 0, 0, 1})), 24, 24, {76, 0, 0},
                "Framebuffer depth copy can be sampled without reading color", 1);
}

void runColdDefaultFramebufferDepthCopy(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    for (const auto clear : {&WebGPURenderer::clearColorAsync, &WebGPURenderer::clearDepthAsync,
                             &WebGPURenderer::clearStencilAsync}) {
        const auto promise = (renderer.*clear)();
        bool rejectedBeforeInit = false;
        try {
            await(promise);
        } catch (const std::runtime_error& error) {
            rejectedBeforeInit = std::string_view(error.what()).starts_with(
                "Promise rejected: THREE.Renderer: .clear() called before the backend is initialized.");
        }
        require(rejectedBeforeInit, "Convenience async clear must reject before init");
    }
    const auto asyncTarget = nativeRenderTargetConstructor().construct({4, 4});
    const auto previousAlpha = renderer.getClearAlpha();
    renderer.setClearColor(Color(0, 1, 0));
    renderer.setRenderTarget(asyncTarget);
    require(await(renderer.clearAsync(true, false, false)).isUndefined(), "clearAsync should resolve to undefined");
    const auto clearedPixel = await(renderer.readRenderTargetPixelsAsync(asyncTarget, 2, 2, 1, 1));
    require(clearedPixel.get("length").strictEquals(4) && clearedPixel.get("0").strictEquals(0) &&
            clearedPixel.get("1").strictEquals(255) && clearedPixel.get("2").strictEquals(0) &&
            clearedPixel.get("3").strictEquals(255), "clearAsync must initialize and clear the selected target");
    renderer.setRenderTarget(nullptr);
    renderer.setClearColor(Color(0, 0, 0), previousAlpha);
    require(await(renderer.init()).strictEquals(renderer.object()), "init() did not resolve to the renderer");
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    const auto color = nativeFramebufferTextureConstructor().construct({size, size});
    const auto firstDepth = nativeDepthTextureConstructor().construct({size, size});
    const auto secondDepth = nativeDepthTextureConstructor().construct({size, size});
    renderer.copyFramebufferToTexture(color);
    renderer.copyFramebufferToTexture(firstDepth);
    renderer.copyFramebufferToTexture(secondDepth);

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    call(scene, "add", {quad(geometry, vec4.call({}, {1, 0, 0, 1}), .1, 2, 0)});

    renderer.object().set("autoClear", false);
    renderer.render(scene, camera);
    expectPixel(backend.readPixels(), size / 2, black, "Zero depth from the cold copy occludes the first draw");
    renderer.object().set("autoClear", true);
    renderer.render(scene, camera);
    expectPixel(backend.readPixels(), size / 2, red, "Clearing default depth makes the draw visible");

    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto coord = tsl.get("ivec2").call({}, {size / 2, size / 2});
    const auto textureLoad = nativeTextureNodeBinding("textureLoad");
    material.set("fragmentNode", vec4.call({}, {
        textureLoad.call({}, {firstDepth, coord}), textureLoad.call({}, {secondDepth, coord}), 1, 1}));
    renderer.render(textureScene(material), camera);
    expectPixel(backend.readPixels(), size / 2, blue, "First and repeated cold depth copies both sample zero");

    material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", textureLoad.call({}, {color, coord}));
    renderer.render(textureScene(material), camera);
    expectPixel(backend.readPixels(), size / 2, black, "Cold default color copy samples black");
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}

void runDefaultDepthFramebufferCopies(WebGPURenderer& renderer) {
    const auto previousTarget = renderer.getRenderTarget();
    const auto previousFace = renderer.getActiveCubeFace();
    const auto previousMip = renderer.getActiveMipmapLevel();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto scene = nativeSceneConstructor().construct();
    const auto mesh = quad(geometry, vec4.call({}, {1, 1, 1, 1}), .1, 0, 0);
    call(scene, "add", {mesh});

    const auto implicit = nativeRenderTargetConstructor().construct({size, size});
    auto options = JSValue::object();
    options.set("depthTexture", nativeDepthTextureConstructor().construct({size, size}));
    const auto explicitDepth = nativeRenderTargetConstructor().construct({size, size, options});
    options.set("depthTexture", nativeDepthTextureConstructor().construct({size, size, FloatType}));
    const auto floatDepth = nativeRenderTargetConstructor().construct({size, size, options});
    const auto coord = tsl.get("ivec2").call({}, {size / 2, size / 2});
    const auto textureLoad = nativeTextureNodeBinding("textureLoad");
    struct CopySource {
        JSValue target;
        double z;
        RGB expected;
        const char* message;
    };
    const std::array sources{
        CopySource{nullptr, 2, {64, 0, 0}, "Copy from default framebuffer depth"},
        CopySource{implicit, 1, {128, 0, 0}, "Copy from implicit render target depth"},
        CopySource{explicitDepth, 0, {191, 0, 0}, "Copy from explicit default render target depth"}
    };
    const auto exercise = [&](const std::array<unsigned, 3>& order) {
        const auto copy = nativeDepthTextureConstructor().construct({size, size});
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", vec4.call({}, {textureLoad.call({}, {copy, coord}), 0, 0, 1}));
        const auto sampleScene = textureScene(material);
        const auto expectCopy = [&](RGB expected, const char* message) {
            renderer.setRenderTarget(nullptr);
            renderer.render(sampleScene, camera);
            expectPixel(renderer.vulkanBackend().readPixels(), size / 2, size / 2, expected, message, 1);
        };
        for (const auto index : order) {
            const auto& source = sources[index];
            mesh.get("position").set("z", source.z);
            renderer.setRenderTarget(source.target);
            renderer.render(scene, camera);
            renderer.copyFramebufferToTexture(copy);
            expectCopy(source.expected, source.message);
        }

        mesh.get("position").set("z", 2.5);
        renderer.setRenderTarget(floatDepth);
        renderer.render(scene, camera);
        expectFramebufferCopyFormatMismatch(renderer, copy, "Copying depth32float to depth24plus must report a format mismatch");
        expectCopy(sources[order.back()].expected, "Incompatible float depth must preserve the cached default depth");
    };
    exercise({0, 1, 2});
    exercise({2, 0, 1});
    renderer.setRenderTarget(previousTarget, previousFace, previousMip);
}

void runMultisampledFramebufferDepthCopy(WebGPURenderer& renderer) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, 1.8});
    const auto mesh = quad(geometry, vec4.call({}, {1, 1, 1, 1}), -.4, 1, 0);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});

    const auto makeDepth = [] { return nativeDepthTextureConstructor().construct({16, 12, FloatType}); };
    const auto makeTarget = [&](unsigned samples) {
        auto options = JSValue::object();
        options.set("depthTexture", makeDepth());
        options.set("samples", samples);
        return nativeRenderTargetConstructor().construct({16, 12, options});
    };
    const auto singleCopy = makeDepth();
    renderer.setRenderTarget(makeTarget(0));
    renderer.render(scene, camera);
    renderer.copyFramebufferToTexture(singleCopy);

    const auto multisampledTarget = makeTarget(4);
    const auto multisampledCopy = makeDepth();
    mesh.get("position").set("z", 2);
    renderer.setRenderTarget(multisampledTarget);
    renderer.render(scene, camera);

    bool mismatchedSamplesRejected = false;
    try {
        renderer.copyFramebufferToTexture(singleCopy);
    } catch (const std::invalid_argument& error) {
        mismatchedSamplesRejected = std::string_view(error.what()).find("sample count") != std::string_view::npos;
    }
    require(mismatchedSamplesRejected, "Copy must reject a standalone depth texture already allocated with one sample");

    bool partialCopyRejected = false;
    try {
        renderer.copyFramebufferToTexture(multisampledCopy, nativeVector4Constructor().construct({0, 0, 15, 12}));
    } catch (const std::invalid_argument& error) {
        partialCopyRejected = std::string_view(error.what()).find("full source and destination") != std::string_view::npos;
    }
    require(partialCopyRejected, "A four-sample depth copy must cover both full extents");
    renderer.copyFramebufferToTexture(multisampledCopy);

    // Both standalone textures are used after switching to the single-sampled output target.
    const auto coords = tsl.get("ivec2").call({}, {3, 5});
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto sample = nativeTextureNodeBinding("texture").call({}, {multisampledCopy});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", vec4.call({}, {sample, load.call({}, {multisampledCopy, coords}),
        load.call({}, {singleCopy, coords}), 1}));
    renderer.setRenderTarget(nullptr);
    renderer.render(textureScene(material), camera);
    const auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, 24, {64, 64, 128}, "MSAA depth copy preserved written depth and prior 1x copy", 1);
    expectPixel(pixels, 36, 24, {255, 64, 128}, "MSAA depth copy preserved cleared depth", 1);
}

void runFramebufferCopyToDepthAttachment(WebGPURenderer& renderer, unsigned samples) {
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {.1, 0, 4});
    const auto tsl = nativeTSLBase();
    const auto vec4 = tsl.get("vec4");
    const auto half = nativePlaneGeometryConstructor().construct({1, 2});
    const auto full = nativePlaneGeometryConstructor().construct({2, 2});
    const auto sourceScene = nativeSceneConstructor().construct();
    const auto initialDestination = nativeSceneConstructor().construct();
    const auto nextDestination = nativeSceneConstructor().construct();
    call(sourceScene, "add", {quad(half, vec4.call({}, {0, 0, 1, 1}), -.4, 2, 0)});
    call(initialDestination, "add", {quad(full, vec4.call({}, {1, 0, 0, 1}), .1, 2.5, 0)});
    call(nextDestination, "add", {quad(full, vec4.call({}, {0, 1, 0, 1}), .1, 1, 0)});

    const auto makeTarget = [&](const JSValue& depth) {
        auto options = JSValue::object();
        options.set("depthTexture", depth);
        options.set("samples", samples);
        return nativeRenderTargetConstructor().construct({16, 12, options});
    };
    const auto sourceDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    auto destinationDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    const auto source = makeTarget(sourceDepth);
    const auto destination = makeTarget(destinationDepth);
    renderer.setRenderTarget(destination);
    renderer.render(initialDestination, camera);
    renderer.setRenderTarget(source);
    renderer.render(sourceScene, camera);

    bool aliasRejected = false;
    try {
        renderer.copyFramebufferToTexture(sourceDepth);
    } catch (const std::invalid_argument& error) {
        aliasRejected = std::string_view(error.what()).find("itself") != std::string_view::npos;
    }
    require(aliasRejected, "Copying a depth attachment to its own image must fail");
    renderer.copyFramebufferToTexture(destinationDepth);
    if (samples >= 4) {
        // A new texture generation must become the owner's next attachment.
        destinationDepth.set("needsUpdate", true);
        renderer.copyFramebufferToTexture(destinationDepth);
    }
    const auto coldDepth = nativeDepthTextureConstructor().construct({16, 12, FloatType});
    const auto coldOwner = makeTarget(coldDepth);
    renderer.copyFramebufferToTexture(coldDepth);

    renderer.setRenderTarget(destination);
    renderer.object().set("autoClear", false);
    renderer.render(nextDestination, camera);
    renderer.object().set("autoClear", true);
    const auto expectColor = [&](unsigned x, RGB rgb, const char* message) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(destination, x, 6, 1, 1));
        for (std::size_t channel = 0; channel < rgb.size(); ++channel)
            require(bytes.get(JSValue(channel)).strictEquals(rgb[channel]), message);
    };
    expectColor(3, red, "Copied written depth must occlude the next destination draw");
    expectColor(12, green, "Copied cleared depth must let the next destination draw through");

    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto depthAt = [&](unsigned x) {
        return load.call({}, {sourceDepth, tsl.get("ivec2").call({}, {x, 6})});
    };
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto coldSample = load.call({}, {coldDepth, tsl.get("ivec2").call({}, {3, 6})});
    material.set("fragmentNode", vec4.call({}, {depthAt(3), depthAt(12), coldSample, 1}));
    renderer.setRenderTarget(nullptr);
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {64, 255, 64},
                "Copying preserves the source depth and populates a depth texture before its owner's first render", 1);
    call(coldOwner, "dispose");
}

void runLayeredFramebufferCopy(WebGPURenderer& renderer, std::uint32_t samples) {
    auto cameras = JSValue::array();
    for (std::uint32_t layer = 0; layer < 2; ++layer) {
        auto view = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
        view.get("position").set("z", 4);
        call(view, "updateMatrixWorld");
        call(cameras, "push", {view});
    }
    const auto camera = nativeArrayCameraConstructor().construct({cameras});
    auto options = JSValue::object();
    options.set("depth", 2);
    options.set("useArrayDepthTexture", true);
    options.set("samples", samples);
    options.set("storeMultisampledColorBuffer", false);
    const auto target = nativeRenderTargetConstructor().construct({16, 12, options});
    auto framebuffer = nativeFramebufferTextureConstructor().construct({4, 4});
    framebuffer.set("minFilter", NearestMipmapNearestFilter);
    const auto tsl = nativeTSLBase();
    const auto index = tsl.get("float").call({}, {nativeCameraBinding("cameraIndex")});
    const auto vec4 = tsl.get("vec4");
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 2});
    const auto first = quad(geometry, vec4.call({}, {call(index, "oneMinus"), index, 0, 1}), -.5, 0, 0);
    const auto sample = nativeTextureNodeBinding("textureLevel").call({}, {
        framebuffer, tsl.get("vec2").call({}, {.5, .5}), 1});
    auto second = quad(geometry, sample, .5, 0, 1);
    const auto rectangle = nativeVector2Constructor().construct({2, 4});
    auto counter = JSValue::object();
    counter.set("copies", 0);
    second.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[2], texture = captures[0];
        state.set("copies", state.get("copies").toNumber() + 1);
        texture.set("generateMipmaps", true);
        call(args[0], "copyFramebufferToTexture", {texture, captures[1]});
        texture.set("generateMipmaps", false);
        return {};
    }, {framebuffer, rectangle, counter}));
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {first, second});
    renderer.setRenderTarget(target, 1);
    renderer.render(scene, camera);
    for (std::uint32_t layer = 0; layer < 2; ++layer) {
        const auto bytes = await(renderer.readRenderTargetPixelsAsync(target, 12, 6, 1, 1, 0, layer));
        require(bytes.get(JSValue(layer)).strictEquals(255) && bytes.get(JSValue(1 - layer)).strictEquals(0),
                "Each view samples its own preceding framebuffer copy, with mipmaps");
    }
    require(counter.get("copies").strictEquals(1), "A layered callback should record one framebuffer copy");
    renderer.setRenderTarget(nullptr);
}

void runSrgbTextureNode(WebGPURenderer& renderer, const JSValue& camera) {
    const auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
    setTexel(bytes, 0, {128, 64, 192});
    auto image = nativeDataTextureConstructor().construct({bytes, 1, 1});
    image.set("colorSpace", SRGBColorSpace);
    image.set("minFilter", LinearFilter);
    image.set("magFilter", LinearFilter);
    image.set("needsUpdate", true);
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", nativeTextureNodeBinding("texture").call({}, {image}));

    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    renderer.vulkanBackend().srgbOutput = false;
    renderer.render(textureScene(material), camera);
    expectPixel(renderer.vulkanBackend().readPixels(), 24, 24, {55, 13, 134}, "Linear sample of an sRGB texture", 1);
}

void run(bool validation, bool textureFilterChangeOnly = false) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    // These readbacks compare raw shader outputs and screen depth. Output
    // conversion and blending in the intermediate are covered by RendererOutputTargetTests.
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    require(await(renderer.init()).strictEquals(renderer.object()), "init() did not resolve to the renderer");
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    const auto scene = nativeSceneConstructor().construct();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {.1, 0, 3});

    runTextureFilterChange(renderer, camera);
    if (textureFilterChangeOnly) {
        for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
        return;
    }

    const auto geometry = nativePlaneGeometryConstructor().construct({.9, .8});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto first = quad(geometry, vec4.call({}, {1, 0, 0, 1}), -.35, .4, 0);
    const auto second = quad(geometry, vec4.call({}, {0, 1, 0, 1}), 0, -.4, 1);
    call(scene, "add", {first, second});

    renderer.render(scene, camera);
    auto pixels = backend.readPixels();
    expectPixel(pixels, 7, red, "First mesh only");
    expectPixel(pixels, 20, red, "Overlap with first mesh in front");
    expectPixel(pixels, 30, green, "Second mesh only");
    expectPixel(pixels, 45, black, "Clear color outside both meshes");

    // Draw order stays fixed while the first mesh moves behind the second.
    first.get("position").set("z", -1);
    renderer.render(scene, camera);
    pixels = backend.readPixels();
    expectPixel(pixels, 7, red, "Moved first mesh only");
    expectPixel(pixels, 20, green, "Overlap with second mesh in front");

    runBasicMaterial(renderer, camera);
    runCustomSort(renderer, camera);
    runPositionNode(renderer, camera);
    runVertexAttributeTypeChange(renderer, camera);
    runSharedVertexAttributes(renderer, camera);
    runArrayCamera(renderer, camera);
    runDecodedTextures(renderer, camera);
    runTextureMap(renderer, camera);
    runTextureLoad(renderer, camera);
    runSampledDataFormats(renderer, camera);
    runComputeTexture(renderer, camera);
    runComputeTextureMipmaps(renderer, camera);
    runExplicitStorageMipLevels(renderer, camera);
    runStorageTextureFormats(renderer, camera);
    runIntegerStorageTextureFormats(renderer);
    runLayeredStorageTextures(renderer, camera);
    runMultipleRenderTargets(renderer, camera);
    runMultipleRenderTargetBlending(renderer, camera);
    runMultipleRenderTargetBlendConstants(renderer, camera);
    runRenderTargetMipLevel(renderer, camera);
    runRenderTargetDepthTexture(renderer);
    runRenderTargetDepthTextureMip(renderer);
    runImplicitDepthTextureSampling(renderer);
    runMultisampledRenderTargetDepthTexture(renderer);
    runLayeredRenderTargets(renderer, camera, 0);
    runLayeredRenderTargets(renderer, camera, 4);
    runVolumeRenderTargets(renderer, camera);
    runData3DTexture(renderer, camera);
    runDataArrayTexture(renderer, camera);
    runFramebufferCopies(renderer, camera);
    runDefaultDepthFramebufferCopies(renderer);
    runColdDefaultFramebufferDepthCopy(validation);
    runDefaultFramebufferStencil(validation);
    runMultisampledFramebufferDepthCopy(renderer);
    for (const std::uint32_t samples : {0u, 4u}) {
        runFramebufferCopyToDepthAttachment(renderer, samples);
        runLayeredFramebufferCopy(renderer, samples);
        runArrayCameraDepthLayers(renderer, camera, samples, false);
        runArrayCameraDepthLayers(renderer, camera, samples, true);
    }
    runManualClear(renderer);
    runFirstRenderTargetDepthInitialization(renderer);
    runMultisampledRenderTargetStore(renderer);
    runTextureGather(renderer);
    runSrgbTextureNode(renderer, camera);
    runGraphicsStorageTextures(renderer, camera);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        bool validation = false;
        bool reversedDepth = false;
        bool renderObjectFunction = false;
        bool overrideMaterial = false;
        bool textureFilterChange = false;
        bool sharedLoaderTexture = false;
        bool textureImageReadiness = false;
        bool texturePartialMipFlipY = false;
        bool data3DTexture = false;
        bool dataArrayTexture = false;
        bool textureUpdateReentry = false;
        bool coldDepthTexture = false;
        bool initializedDepthTexture = false;
        bool coldRenderTargetTexture = false;
        bool sharedTextureVersionUpdate = false;
        bool deferredAutoClear = false;
        bool sharedVertexAttributes = false;
        bool nestedSharedVertexAttribute = false;
#ifdef THREECPP_TEST_DISPLAY_ADDONS
        bool displayAddons = false;
        bool clusteredLights = false;
        bool specularHelpers = false;
        bool depthAwareBlur = false;
#endif
        for (int i = 1; i < argc; ++i) {
            const auto option = std::string_view(argv[i]);
            if (option == "--validation") validation = true;
            else if (option == "--reversed-depth") reversedDepth = true;
            else if (option == "--render-object-function") renderObjectFunction = true;
            else if (option == "--override-material") overrideMaterial = true;
            else if (option == "--texture-filter-change") textureFilterChange = true;
            else if (option == "--shared-loader-texture") sharedLoaderTexture = true;
            else if (option == "--texture-image-readiness") textureImageReadiness = true;
            else if (option == "--texture-partial-mip-flip-y") texturePartialMipFlipY = true;
            else if (option == "--data-3d-texture") data3DTexture = true;
            else if (option == "--data-array-texture") dataArrayTexture = true;
            else if (option == "--texture-update-reentry") textureUpdateReentry = true;
            else if (option == "--cold-depth-texture") coldDepthTexture = true;
            else if (option == "--initialized-depth-texture") initializedDepthTexture = true;
            else if (option == "--cold-render-target-texture") coldRenderTargetTexture = true;
            else if (option == "--shared-texture-version-update") sharedTextureVersionUpdate = true;
            else if (option == "--deferred-auto-clear") deferredAutoClear = true;
            else if (option == "--shared-vertex-attributes") sharedVertexAttributes = true;
            else if (option == "--nested-shared-vertex-attribute") nestedSharedVertexAttribute = true;
#ifdef THREECPP_TEST_DISPLAY_ADDONS
            else if (option == "--display-addons") displayAddons = true;
            else if (option == "--clustered-lights") clusteredLights = true;
            else if (option == "--specular-helpers") specularHelpers = true;
            else if (option == "--depth-aware-blur") depthAwareBlur = true;
#endif
            else throw std::invalid_argument("Unknown node draw test option: " + std::string(option));
        }
#ifdef THREECPP_TEST_DISPLAY_ADDONS
        if (depthAwareBlur) {
            runDepthAwareBlur(validation);
            std::cout << "Depth-aware blur Vulkan pixels passed\n";
            return 0;
        }
        if (specularHelpers) {
            runSpecularHelpers(validation);
            std::cout << "Specular helper GPU pixels passed\n";
            return 0;
        }
        if (clusteredLights) {
            runClusteredLights(validation);
            std::cout << "Clustered lights GPU storage and pixels passed\n";
            return 0;
        }
        if (displayAddons) {
            runDisplayAddons(validation);
            std::cout << "Native TSL display addon pixels passed\n";
            return 0;
        }
#endif
        if (sharedLoaderTexture) {
            runSharedLoaderTexture(validation);
            std::cout << "Shared Vulkan backend loader texture pixels passed\n";
            return 0;
        }
        if (data3DTexture || dataArrayTexture) {
            WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
            renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
            await(renderer.init());
            auto& backend = renderer.vulkanBackend();
            require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");
            const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
            call(camera.get("position"), "set", {0, 0, 3});
            if (data3DTexture) runData3DTexture(renderer, camera);
            if (dataArrayTexture) runDataArrayTexture(renderer, camera);
            for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
            std::cout << "Vulkan data texture pixels and lifecycle passed\n";
            return 0;
        }
        if (texturePartialMipFlipY) {
            runTexturePartialMipFlipY(validation);
            std::cout << "Partial manual mip flipY Vulkan pixels passed\n";
            return 0;
        }
        if (textureImageReadiness) {
            runTextureImageReadiness(validation);
            std::cout << "Texture image readiness Vulkan pixels passed\n";
            return 0;
        }
        if (sharedTextureVersionUpdate) {
            runSharedTextureVersionUpdate(validation);
            std::cout << "Shared texture version update Vulkan pixels passed\n";
            return 0;
        }
        if (initializedDepthTexture) {
            runInitializedDepthTexture(validation);
            std::cout << "Initialized depth texture Vulkan pixels passed\n";
            return 0;
        }
        if (coldDepthTexture) {
            runColdDepthTexture(validation);
            std::cout << "Cold depth texture Vulkan pixels passed\n";
            return 0;
        }
        if (coldRenderTargetTexture) {
            runColdRenderTargetTexture(validation);
            std::cout << "Cold render target texture Vulkan pixels passed\n";
            return 0;
        }
        if (textureUpdateReentry) {
            runTextureUpdateReentry(validation);
            runInitialTextureBindingOrder(validation);
            runInitialTextureUniformGetter(validation);
            std::cout << "Texture onUpdate reentry Vulkan pixels passed\n";
            return 0;
        }
        if (nestedSharedVertexAttribute) {
            runNestedSharedVertexAttribute(validation);
            return 0;
        }
        if (sharedVertexAttributes) {
            WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
            renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
            await(renderer.init());
            auto& backend = renderer.vulkanBackend();
            require(!validation || backend.getInfo().validationEnabled, "Khronos validation is inactive");
            const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
            call(camera.get("position"), "set", {0, 0, 3});
            runSharedVertexAttributes(renderer, camera);
            for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
            std::cout << "Shared modern Vulkan vertex attribute scheduling passed\n";
            return 0;
        }
        if (deferredAutoClear) {
            runDeferredAutoClear(validation);
            std::cout << "Deferred auto-clear Vulkan pixels passed\n";
            return 0;
        }
        if (textureFilterChange) {
            run(validation, true);
            std::cout << "Texture filter changes Vulkan pixels passed\n";
            return 0;
        }
        if (overrideMaterial) {
            runOverrideMaterial(validation);
            std::cout << "Native scene override material callbacks and pixels passed\n";
            return 0;
        }
        if (renderObjectFunction) {
            runRenderObjectFunction(validation);
            std::cout << "Native renderObject callback and nested Vulkan draws passed\n";
            return 0;
        }
        if (reversedDepth) {
            for (const bool stencil : {false, true}) runReversedDefaultDepth(validation, stencil);
            std::cout << "Native TSL Vulkan reversed depth scenarios passed\n";
            return 0;
        }
        runRenderObjectFunction(validation);
        runOverrideMaterial(validation);
        runSharedLoaderTexture(validation);
        runTexturePartialMipFlipY(validation);
        runInitialTextureBindingOrder(validation);
        runInitialTextureUniformGetter(validation);
        runTextureImageReadiness(validation);
        runSharedTextureVersionUpdate(validation);
        runTextureUpdateReentry(validation);
        runColdDepthTexture(validation);
        runInitializedDepthTexture(validation);
        runColdRenderTargetTexture(validation);
        runDeferredAutoClear(validation);
        runNestedSharedVertexAttribute(validation);
        run(validation);
        std::cout << "Native TSL Vulkan draw scenarios passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Native TSL Vulkan draw failed: " << error.what() << '\n';
        return 1;
    }
}
