#include "cameras/OrthographicCamera.h"
#include "core/NativeArray.h"
#include "geometries/PlaneGeometry.h"
#include "materials/RawShaderMaterial.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using Args = std::vector<JSValue>;
using Pixel = std::array<int, 4>;

constexpr int size = 32;
constexpr unsigned framebuffer = 0x8d40;
constexpr unsigned readFramebuffer = 0x8ca8;
constexpr unsigned drawFramebuffer = 0x8ca9;
constexpr unsigned readBinding = 0x8caa;
constexpr unsigned drawBinding = 0x8ca6;
constexpr unsigned color0 = 0x8ce0;
constexpr unsigned drawBuffer0 = 0x8825;
constexpr unsigned readBuffer = 0x0c02;
constexpr unsigned objectType = 0x8cd0;
constexpr unsigned objectName = 0x8cd1;
constexpr unsigned texture = 0x1702;
constexpr unsigned renderbuffer = 0x8d41;
constexpr unsigned colorBufferBit = 0x4000;
constexpr unsigned nearest = 0x2600;
constexpr Pixel red{255, 0, 0, 255};
constexpr Pixel green{0, 255, 0, 255};
constexpr Pixel blue{0, 0, 255, 255};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> values) {
    auto result = JSValue::object();
    for (const auto& [key, value] : values) result.set(key, value);
    return result;
}

JSValue camera() {
    auto result = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    result.get("position").set("z", 3);
    return result;
}

JSValue shaderScene(const char* fragment, JSValue uniforms = JSValue::object()) {
    constexpr auto vertex = R"(
        precision highp float;
        in vec3 position;
        in vec2 uv;
        uniform mat4 projectionMatrix;
        uniform mat4 modelViewMatrix;
        out vec2 vUv;
        void main() {
            vUv = uv;
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.);
        }
    )";
    const auto material = nativeRawShaderMaterialConstructor().construct({fields({
        {"glslVersion", GLSL3}, {"vertexShader", vertex}, {"fragmentShader", fragment},
        {"uniforms", uniforms}, {"depthWrite", false}, {"depthTest", false}
    })});
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    const auto world = nativeSceneConstructor().construct();
    call(world, "add", {mesh});
    return world;
}

constexpr auto independentOutputs = R"(
    precision highp float;
    layout(location = 0) out vec4 output0;
    layout(location = 1) out vec4 output1;
    void main() {
        output0 = vec4(1., 0., 0., 1.);
        output1 = vec4(0., 1., 0., 1.);
    }
)";

constexpr auto changedOutputs = R"(
    precision highp float;
    layout(location = 0) out vec4 output0;
    layout(location = 1) out vec4 output1;
    void main() {
        output0 = vec4(1., 1., 0., 1.);
        output1 = vec4(0., 0., 1., 1.);
    }
)";

void expectPixel(const VulkanRenderer& renderer, int x, const Pixel& expected, const std::string& message) {
    const auto pixels = renderer.readPixels();
    require(pixels.size() == size * size * 4, "The screen readback has the expected dimensions");
    const auto offset = (size / 2 * size + x) * 4;
    const Pixel actual{pixels[offset], pixels[offset + 1], pixels[offset + 2], pixels[offset + 3]};
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        require(std::abs(actual[channel] - expected[channel]) <= 1, message + " channel " +
            std::to_string(channel) + " expected " + std::to_string(expected[channel]) +
            ", got " + std::to_string(actual[channel]));
    }
}

void noGlError(const JSValue& gl, const char* message) {
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), std::string(message) + " left GL error " + error.toString());
}

void present(VulkanRenderer& renderer, const JSValue& textures, const JSValue& view, const Pixel& second) {
    constexpr auto fragment = R"(
        precision highp float;
        uniform sampler2D firstTexture;
        uniform sampler2D secondTexture;
        in vec2 vUv;
        out vec4 color;
        void main() {
            color = vUv.x < .5 ? texture(firstTexture, vUv) : texture(secondTexture, vUv);
        }
    )";
    renderer.render(shaderScene(fragment, fields({
        {"firstTexture", fields({{"value", textures.get(JSValue(0))}})},
        {"secondTexture", fields({{"value", textures.get(JSValue(1))}})}
    })), view);
    expectPixel(renderer, size / 4, red, "Sampling renderTarget.textures[0] returns red");
    expectPixel(renderer, size * 3 / 4, second, "Sampling renderTarget.textures[1] returns its independent output");
}

void checkReadBuffer(const JSValue& gl, const JSValue& source) {
    call(gl, "bindFramebuffer", {readFramebuffer, source});
    require(call(gl, "getParameter", {drawBinding}).isNull(), "Binding READ_FRAMEBUFFER preserves the default draw target");
    for (unsigned index = 0; index < 2; ++index) {
        call(gl, "readBuffer", {color0 + index});
        require(call(gl, "getParameter", {readBuffer}).strictEquals(color0 + index),
            "READ_BUFFER follows the attachment selected on the read framebuffer");
        call(gl, "blitFramebuffer", {0, 0, size, size, 0, 0, size, size, colorBufferBit, nearest});
        noGlError(gl, "Blitting from the selected color attachment");
        call(gl, "bindFramebuffer", {readFramebuffer, nullptr});
        const auto screenPixel = NativeArray_detail::wrap(Uint8Array(4));
        call(gl, "readPixels", {size / 2, size / 2, 1, 1, 0x1908, 0x1401, screenPixel});
        noGlError(gl, "Reading the default framebuffer after the color blit");
        const auto expected = index == 0 ? red : green;
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            require(screenPixel.get(JSValue(channel)).strictEquals(expected[channel]),
                "Color blit reads the selected attachment");
        }
        call(gl, "bindFramebuffer", {readFramebuffer, source});
        const auto buffer = NativeArray_detail::wrap(Uint8Array{71, 72, 73, 74, 81, 82, 83, 84});
        call(gl, "readPixels", {size / 2, size / 2, 1, 1, 0x1908, 0x1401, buffer, 2});
        noGlError(gl, "Reading pixels from the selected color attachment");
        require(buffer.get(JSValue(0)).strictEquals(71) && buffer.get(JSValue(1)).strictEquals(72) &&
            buffer.get(JSValue(6)).strictEquals(83) && buffer.get(JSValue(7)).strictEquals(84),
            "Pixel readback preserves bytes outside the typed array destination offset");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            require(buffer.get(JSValue(channel + 2)).strictEquals(expected[channel]),
                "readPixels reads the selected color attachment");
        }
    }
    call(gl, "bindFramebuffer", {readFramebuffer, nullptr});
}

void renderTargets(bool validation, int samples) {
    VulkanRenderer renderer({size, size, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    auto gl = call(facade, "getContext");
    const auto view = camera();
    const auto target = nativeWebGLRenderTargetConstructor().construct({size, size, fields({
        {"count", 2}, {"samples", samples}, {"depthBuffer", false}, {"minFilter", NearestFilter},
        {"magFilter", NearestFilter}
    })});
    const auto textures = target.get("textures");
    require(textures.length() == 2 && target.get("texture").sameValue(textures.get(JSValue(0))) &&
        !textures.get(JSValue(0)).sameValue(textures.get(JSValue(1))), "The canonical MRT owns two distinct textures");
    call(facade, "setRenderTarget", {target});
    const auto active = call(gl, "getParameter", {drawBinding});
    require(active.isObject() && call(gl, "checkFramebufferStatus", {framebuffer}).strictEquals(0x8cd5),
        "The renderer binds a complete native MRT framebuffer");
    require(call(gl, "getParameter", {drawBuffer0}).strictEquals(color0) &&
        call(gl, "getParameter", {drawBuffer0 + 1}).strictEquals(color0 + 1),
        "The canonical renderer enables both color output locations");
    require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(samples),
        "The native draw framebuffer has the requested sample count");

    const auto resolves = JSValue::array();
    const auto originalBlit = gl.get("blitFramebuffer");
    if (samples) {
        gl.set("blitFramebuffer", JSValue::function(+[](const JSValue& context, const Args& args, const Args& captures) {
            call(captures[0], "push", {fields({
                {"source", call(context, "getParameter", {readBinding})},
                {"destination", call(context, "getParameter", {drawBinding})},
                {"srcColor", call(context, "getFramebufferAttachmentParameter", {readFramebuffer, color0, objectName})},
                {"dstColor", call(context, "getFramebufferAttachmentParameter", {drawFramebuffer, color0, objectName})},
                {"srcType", call(context, "getFramebufferAttachmentParameter", {readFramebuffer, color0, objectType})},
                {"dstType", call(context, "getFramebufferAttachmentParameter", {drawFramebuffer, color0, objectType})},
                {"mask", args.at(8)}, {"filter", args.at(9)}
            })});
            return captures[1].call(context, args);
        }, {resolves, originalBlit}));
    }
    renderer.render(shaderScene(independentOutputs), view);
    noGlError(gl, "Drawing independent MRT outputs");

    auto resolved = active;
    if (samples) {
        gl.set("blitFramebuffer", originalBlit);
        require(resolves.length() == 2, "The renderer resolves each MRT color attachment exactly once");
        const auto first = resolves.get(JSValue(0));
        const auto second = resolves.get(JSValue(1));
        resolved = first.get("destination");
        require(resolved.isObject() && !resolved.sameValue(active), "The resolve uses a separate framebuffer");
        require(first.get("srcColor").isObject() && second.get("srcColor").isObject() &&
            !first.get("srcColor").sameValue(second.get("srcColor")), "Each resolve reads its own renderbuffer");
        require(first.get("dstColor").isObject() && second.get("dstColor").isObject() &&
            !first.get("dstColor").sameValue(second.get("dstColor")), "Each resolve writes its own texture");
        for (unsigned index = 0; index < resolves.length(); ++index) {
            const auto event = resolves.get(JSValue(index));
            require(event.get("source").sameValue(active) && event.get("destination").sameValue(resolved) &&
                event.get("srcType").strictEquals(renderbuffer) && event.get("dstType").strictEquals(texture) &&
                event.get("mask").strictEquals(colorBufferBit) && event.get("filter").strictEquals(nearest),
                "An MRT resolve copies only color via NEAREST from a renderbuffer to a texture");
            require(call(gl, "getFramebufferAttachmentParameter", {drawFramebuffer, color0 + index, objectName})
                .sameValue(event.get("srcColor")), "The renderer restores multisample attachments at their original indices");
        }
    }

    call(facade, "setRenderTarget", {nullptr});
    call(gl, "bindFramebuffer", {readFramebuffer, resolved});
    if (samples) {
        for (unsigned index = 0; index < resolves.length(); ++index) {
            require(call(gl, "getFramebufferAttachmentParameter", {readFramebuffer, color0 + index, objectName})
                .sameValue(resolves.get(JSValue(index)).get("dstColor")),
                "The renderer restores each resolved texture at its original attachment index");
        }
    }
    checkReadBuffer(gl, resolved);
    for (unsigned index = 0; index < 2; ++index) {
        const auto buffer = NativeArray_detail::wrap(Uint8Array(4));
        call(facade, "readRenderTargetPixels", {target, size / 2, size / 2, 1, 1, buffer, JSValue{}, index});
        noGlError(gl, "Reading a canonical WebGLRenderTarget attachment");
        const auto expected = index == 0 ? red : green;
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            require(buffer.get(JSValue(channel)).strictEquals(expected[channel]),
                "The canonical renderer routes textureIndex to readPixels");
        }
        require(call(gl, "getParameter", {drawBinding}).isNull() &&
            call(gl, "getParameter", {readBinding}).isNull(),
            "Canonical readback restores the current framebuffer");
    }
    present(renderer, textures, view, green);

    if (!samples) {
        call(facade, "setRenderTarget", {target});
        auto outputs = JSValue::array();
        outputs.set(JSValue(0), JSValue(0));
        outputs.set(JSValue(1), JSValue(color0 + 1));
        call(gl, "drawBuffers", {outputs});
        require(call(gl, "getParameter", {drawBuffer0}).strictEquals(0) &&
            call(gl, "getParameter", {drawBuffer0 + 1}).strictEquals(color0 + 1),
            "drawBuffers accepts a disabled slot without shifting the second output");
        renderer.render(shaderScene(changedOutputs), view);
        call(facade, "setRenderTarget", {nullptr});
        present(renderer, textures, view, blue);

        const auto destination = nativeWebGLRenderTargetConstructor().construct({size, size, fields({
            {"count", 2}, {"depthBuffer", false}
        })});
        call(facade, "setRenderTarget", {destination});
        call(gl, "bindFramebuffer", {readFramebuffer, resolved});
        call(gl, "readBuffer", {color0 + 1});
        call(gl, "blitFramebuffer", {0, 0, size, size, 0, 0, size, size, colorBufferBit, nearest});
        noGlError(gl, "Blitting to two enabled color attachments");
        call(facade, "setRenderTarget", {nullptr});
        for (unsigned index = 0; index < 2; ++index) {
            const auto pixel = NativeArray_detail::wrap(Uint8Array(4));
            call(facade, "readRenderTargetPixels", {destination, size / 2, size / 2, 1, 1, pixel, JSValue{}, index});
            noGlError(gl, "Reading both color blit destinations");
            for (std::size_t channel = 0; channel < blue.size(); ++channel) {
                require(pixel.get(JSValue(channel)).strictEquals(blue[channel]),
                    "Color blit broadcasts the selected read buffer to every enabled draw buffer");
            }
        }
        call(destination, "dispose");
    }

    call(target, "dispose");
    noGlError(gl, "MRT drawing, sampling and cleanup");
    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "MRT operations produce no collected Vulkan validation messages");
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        std::string only;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--validation") validation = true;
            else if (arg.starts_with("--only=")) only = arg.substr(7);
            else throw std::runtime_error("Unknown option " + arg);
        }
        require(only.empty() || only == "single" || only == "msaa", "--only expects single or msaa");
        if (only.empty() || only == "single") renderTargets(validation, 0);
        if (only.empty() || only == "msaa") renderTargets(validation, 4);
        std::cout << "Managed Vulkan MRT passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed Vulkan MRT failed: " << error.what() << '\n';
        return 1;
    }
}
