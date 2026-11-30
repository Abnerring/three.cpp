#include "cameras/OrthographicCamera.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/RawShaderMaterial.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include "textures/DepthTexture.h"

#include <array>
#include <cmath>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using Args = std::vector<JSValue>;
constexpr int screenSize = 64;
constexpr int targetSize = 32;
constexpr int sampleCount = 4;
constexpr unsigned framebuffer = 0x8d40;
constexpr unsigned depthAttachment = 0x8d00;
constexpr unsigned depthStencilAttachment = 0x821a;
constexpr unsigned objectType = 0x8cd0;
constexpr unsigned renderbuffer = 0x8d41;
constexpr unsigned texture = 0x1702;
constexpr unsigned readFramebuffer = 0x8ca8;
constexpr unsigned drawFramebuffer = 0x8ca9;
constexpr unsigned readBinding = 0x8caa;
constexpr unsigned drawBinding = 0x8ca6;
constexpr unsigned colorDepthMask = 0x4000 | 0x0100;
constexpr unsigned stencilBit = 0x0400;
constexpr unsigned nearest = 0x2600;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> values) {
    auto object = JSValue::object();
    for (const auto& [name, value] : values) object.set(name, value);
    return object;
}

void expectPixel(const std::vector<std::uint8_t>& pixels, int x, std::array<int, 4> expected) {
    const auto offset = (screenSize / 2 * screenSize + x) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        const int actual = pixels[offset + channel];
        require(std::abs(actual - expected[channel]) <= 2,
            "Pixel " + std::to_string(x) + ", channel " + std::to_string(channel) +
            ": expected " + std::to_string(expected[channel]) + ", obtained " + std::to_string(actual));
    }
}

void renderDepthAndColor(VulkanRenderer& renderer, const JSValue& depth, const JSValue& color, const JSValue& camera) {
    const auto sampler = nativeRawShaderMaterialConstructor().construct({fields({
        {"glslVersion", GLSL3},
        {"uniforms", fields({
            {"depthMap", fields({{"value", depth}})},
            {"colorMap", fields({{"value", color}})}
        })},
        {"vertexShader", R"glsl(
precision highp float;
in vec3 position;
in vec2 uv;
out vec2 vUv;
void main() {
    vUv = uv;
    gl_Position = vec4(position, 1.0);
}
)glsl"},
        {"fragmentShader", R"glsl(
precision highp float;
uniform highp sampler2D depthMap;
uniform highp sampler2D colorMap;
in vec2 vUv;
out vec4 color;
void main() {
    float depthValue = texture(depthMap, vUv).r;
    vec2 stripe = texture(colorMap, vUv).rg;
    color = vec4(depthValue, stripe, 1.0);
}
)glsl"}
    })});
    const auto sampleScene = nativeSceneConstructor().construct();
    auto quad = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), sampler});
    quad.set("frustumCulled", false);
    call(sampleScene, "add", {quad});
    renderer.render(sampleScene, camera);
}

void depthResolve(bool validation) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    auto gl = call(facade, "getContext");

    const auto depth = nativeDepthTextureConstructor().construct({targetSize, targetSize, FloatType});
    const auto target = nativeWebGLRenderTargetConstructor().construct({targetSize, targetSize,
        fields({{"samples", sampleCount}, {"depthTexture", depth}, {"stencilBuffer", false}})});
    require(target.get("resolveDepthBuffer").strictEquals(true) && target.get("depthTexture").sameValue(depth),
        "The canonical multisample target resolves into the caller's depth texture by default");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto scene = nativeSceneConstructor().construct();
    const auto stripeGeometry = nativePlaneGeometryConstructor().construct({.5, 2});
    const auto nearColor = nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0xff0000}})});
    const auto farColor = nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0x00ff00}})});
    const auto nearStripe = nativeMeshConstructor().construct({stripeGeometry, nearColor});
    const auto farStripe = nativeMeshConstructor().construct({stripeGeometry, farColor});
    // Orthographic depth is (distance - near) / (far - near). The two stripes write .25 and .75.
    call(nearStripe.get("position"), "set", {-.5, 0, .425});
    call(farStripe.get("position"), "set", {.5, 0, -4.525});
    call(scene, "add", {nearStripe, farStripe});

    const auto resolves = JSValue::array();
    const auto nativeBlit = gl.get("blitFramebuffer");
    gl.set("blitFramebuffer", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) {
        call(captures[0], "push", {fields({
            {"mask", args.at(8)}, {"filter", args.at(9)},
            {"read", call(receiver, "getParameter", {readBinding})},
            {"draw", call(receiver, "getParameter", {drawBinding})},
            {"readDepth", call(receiver, "getFramebufferAttachmentParameter",
                {readFramebuffer, depthAttachment, objectType})},
            {"drawDepth", call(receiver, "getFramebufferAttachmentParameter",
                {drawFramebuffer, depthAttachment, objectType})}
        })});
        return captures[1].call(receiver, args);
    }, {resolves, nativeBlit}));

    call(facade, "setRenderTarget", {target});
    require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(sampleCount),
        "The WebGL renderer actually draws into a four-sample framebuffer");
    renderer.render(scene, camera);
    gl.set("blitFramebuffer", nativeBlit);

    require(resolves.length() == 1, "The original renderer resolves this target once");
    const auto resolve = resolves.get(JSValue(0));
    const auto read = resolve.get("read"), draw = resolve.get("draw");
    require(read.isObject() && draw.isObject() && !read.sameValue(draw) &&
        resolve.get("mask").strictEquals(colorDepthMask) && resolve.get("filter").strictEquals(nearest) &&
        resolve.get("readDepth").strictEquals(renderbuffer) && resolve.get("drawDepth").strictEquals(texture),
        "The original pass resolves color and depth from the multisample FBO into the single-sample texture FBO");
    const auto resolveError = call(gl, "getError");
    require(resolveError.strictEquals(0), "Multisample depth resolve left GL error " + resolveError.toString());

    call(facade, "setRenderTarget", {nullptr});
    require(call(gl, "getParameter", {drawBinding}).isNull() && call(gl, "getParameter", {readBinding}).isNull(),
        "Switching to the screen restores both native framebuffer bindings");

    renderDepthAndColor(renderer, depth, target.get("texture"), camera);
    const auto pixels = renderer.readPixels();
    require(pixels.size() == screenSize * screenSize * 4, "The resolved texture sampler returned a complete GPU image");
    expectPixel(pixels, 16, {64, 255, 0, 255});
    expectPixel(pixels, 48, {191, 0, 255, 255});
    expectPixel(pixels, 32, {255, 0, 0, 255});

    call(target, "dispose");
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), "Sampling the resolved depth texture left GL error " + error.toString());
    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "Multisample depth resolve emitted Vulkan validation messages");
}

enum class StencilTarget { Renderbuffer, MultisampleRenderbuffer, MultisampleTexture };

void stencilMaskAndCompare(bool validation, StencilTarget attachment) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    auto gl = call(facade, "getContext");
    const bool multisampled = attachment != StencilTarget::Renderbuffer;
    const bool packedTexture = attachment == StencilTarget::MultisampleTexture;
    // Match the screen viewport when binding the resolved framebuffer through GL.
    const int size = multisampled ? screenSize : targetSize;
    auto options = fields({{"stencilBuffer", true}, {"samples", multisampled ? sampleCount : 0}});
    if (packedTexture) {
        options.set("depthTexture", nativeDepthTextureConstructor().construct({
            size, size, UnsignedInt248Type, UVMapping, ClampToEdgeWrapping, ClampToEdgeWrapping,
            NearestFilter, NearestFilter, 1, DepthStencilFormat
        }));
    }
    const auto target = nativeWebGLRenderTargetConstructor().construct({size, size, options});
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);

    call(facade, "setRenderTarget", {target});
    require(call(gl, "getParameter", {gl.get("STENCIL_BITS")}).strictEquals(8) &&
        call(gl, "getFramebufferAttachmentParameter",
            {framebuffer, depthStencilAttachment, objectType}).strictEquals(renderbuffer),
        "The original renderer allocates a packed depth/stencil renderbuffer");
    call(facade.get("state").get("buffers").get("stencil"), "setClear", {0xa0});

    // REPLACE changes only the low nibble, so the left half becomes 0xa5.
    // The packed texture case also writes .25 depth on the left and leaves 1.0 on the right.
    const auto writer = nativeMeshBasicMaterialConstructor().construct({fields({
        {"colorWrite", false}, {"depthWrite", packedTexture}, {"depthTest", packedTexture}, {"stencilWrite", true},
        {"stencilFunc", AlwaysStencilFunc}, {"stencilRef", 0x05}, {"stencilWriteMask", 0x0f},
        {"stencilZPass", ReplaceStencilOp}
    })});
    const auto mask = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({1, 2}), writer});
    call(mask.get("position"), "set", {-.5, 0, .425});

    const auto panel = nativePlaneGeometryConstructor().construct({2, 2});
    const auto filter = [&](unsigned color, unsigned reference, unsigned compareMask, int order) {
        const auto material = nativeMeshBasicMaterialConstructor().construct({fields({
            {"color", color}, {"depthWrite", false}, {"depthTest", false}, {"stencilWrite", true},
            {"stencilFunc", EqualStencilFunc}, {"stencilRef", reference}, {"stencilFuncMask", compareMask},
            {"stencilWriteMask", 0}
        })});
        auto mesh = nativeMeshConstructor().construct({panel, material});
        mesh.set("renderOrder", order);
        return mesh;
    };
    const auto scene = nativeSceneConstructor().construct();
    // The left draw checks all eight stencil bits. The right draw compares only the low nibble of 0xb0.
    const unsigned rightColor = packedTexture ? 0x00ff00 : 0x0000ff;
    call(scene, "add", {filter(0xff0000, 0xa5, 0xff, 1), filter(rightColor, 0xb0, 0x0f, 2)});
    if (multisampled) {
        require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(sampleCount),
            "The stencil writer is bound to an actual four-sample framebuffer");
        const auto writerScene = nativeSceneConstructor().construct();
        call(writerScene, "add", {mask});
        const auto resolves = JSValue::array();
        const auto nativeBlit = gl.get("blitFramebuffer");
        gl.set("blitFramebuffer", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) {
            call(captures[0], "push", {fields({
                {"mask", args.at(8)}, {"filter", args.at(9)},
                {"source", call(receiver, "getParameter", {readBinding})},
                {"destination", call(receiver, "getParameter", {drawBinding})},
                {"sourceType", call(receiver, "getFramebufferAttachmentParameter",
                    {readFramebuffer, depthStencilAttachment, objectType})},
                {"destinationType", call(receiver, "getFramebufferAttachmentParameter",
                    {drawFramebuffer, depthStencilAttachment, objectType})}
            })});
            return captures[1].call(receiver, args);
        }, {resolves, nativeBlit}));
        renderer.render(writerScene, camera);
        gl.set("blitFramebuffer", nativeBlit);
        require(resolves.length() == 1, "The original renderer resolves the stencil target once");
        const auto resolve = resolves.get(JSValue(0));
        const auto source = resolve.get("source");
        const auto destination = resolve.get("destination");
        require(source.isObject() && destination.isObject() && !source.sameValue(destination) &&
            resolve.get("mask").strictEquals(colorDepthMask | stencilBit) && resolve.get("filter").strictEquals(nearest) &&
            resolve.get("sourceType").strictEquals(renderbuffer) &&
            resolve.get("destinationType").strictEquals(packedTexture ? texture : renderbuffer),
            "The original renderer resolves color, depth and stencil between distinct packed framebuffers");
        const auto resolveError = call(gl, "getError");
        require(resolveError.strictEquals(0), "Multisample stencil resolve left GL error " + resolveError.toString());

        call(facade, "setRenderTarget", {nullptr});
        call(gl, "bindFramebuffer", {framebuffer, destination});
        require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(0),
            "The stencil comparisons draw into the single-sample resolve destination");
        facade.set("autoClearStencil", false);
        if (packedTexture) facade.set("autoClearDepth", false);
        renderer.render(scene, camera);
        call(gl, "bindFramebuffer", {framebuffer, nullptr});
        if (packedTexture) facade.set("autoClearDepth", true);
    } else {
        call(scene, "add", {mask});
        renderer.render(scene, camera);
        call(facade, "setRenderTarget", {nullptr});
    }
    if (packedTexture) {
        renderDepthAndColor(renderer, target.get("depthTexture"), target.get("texture"), camera);
    } else {
        const auto presentation = nativeSceneConstructor().construct();
        const auto sampled = nativeMeshBasicMaterialConstructor().construct({fields({{"map", target.get("texture")}})});
        call(presentation, "add", {nativeMeshConstructor().construct({panel, sampled})});
        renderer.render(presentation, camera);
    }

    const auto pixels = renderer.readPixels();
    require(pixels.size() == screenSize * screenSize * 4, "Stencil rendering returned a complete GPU image");
    expectPixel(pixels, 16, packedTexture ? std::array{64, 255, 0, 255} : std::array{255, 0, 0, 255});
    expectPixel(pixels, 48, packedTexture ? std::array{255, 0, 255, 255} : std::array{0, 0, 255, 255});
    call(target, "dispose");
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), "Packed stencil rendering left GL error " + error.toString());
    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "Packed stencil rendering emitted Vulkan validation messages");
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        std::string only;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--validation") validation = true;
            else if (argument.starts_with("--only=")) only = argument.substr(7);
            else throw std::invalid_argument("Unknown depth/stencil test option " + argument);
        }
        require(only.empty() || only == "depth" || only == "stencil" || only == "stencil-resolve" ||
            only == "packed-texture",
            "Unknown depth/stencil scenario");
        if (only.empty() || only == "depth") {
            depthResolve(validation);
            std::cout << "Verified multisample color and depth resolve using three GPU pixel samples\n";
        }
        if (only.empty() || only == "stencil") {
            stencilMaskAndCompare(validation, StencilTarget::Renderbuffer);
            std::cout << "Verified packed stencil clear, replacement mask and comparison using two GPU pixel samples\n";
        }
        if (only.empty() || only == "stencil-resolve") {
            stencilMaskAndCompare(validation, StencilTarget::MultisampleRenderbuffer);
            std::cout << "Verified multisample stencil resolve using two GPU pixel samples\n";
        }
        if (only.empty() || only == "packed-texture") {
            stencilMaskAndCompare(validation, StencilTarget::MultisampleTexture);
            std::cout << "Verified multisample packed depth texture resolve and stencil comparisons using two GPU pixel samples\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed depth/stencil failed: " << error.what() << '\n';
        return 1;
    }
}
