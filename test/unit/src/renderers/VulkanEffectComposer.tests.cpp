#include "cameras/OrthographicCamera.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "objects/Mesh.h"
#include "postprocessing/ClearPass.h"
#include "postprocessing/DotScreenPass.h"
#include "postprocessing/EffectComposer.h"
#include "postprocessing/FXAAPass.h"
#include "postprocessing/FilmPass.h"
#include "postprocessing/MaskPass.h"
#include "postprocessing/OutputPass.h"
#include "postprocessing/RenderPass.h"
#include "postprocessing/SavePass.h"
#include "postprocessing/ShaderPass.h"
#include "postprocessing/TexturePass.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include "shaders/CopyShader.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using Pixel = std::array<int, 4>;
constexpr int size = 24;
constexpr Pixel blue{0, 0, 255, 255};
constexpr Pixel green{0, 255, 0, 255};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) result.set(name, value);
    return result;
}

JSValue call(const JSValue& object, const char* name, const std::vector<JSValue>& args = {}) {
    return object.get(name).call(object, args);
}

JSValue makePlane(int color, bool leftOnly = false) {
    const auto material = nativeMeshBasicMaterialConstructor().construct({fields({
        {"color", color}, {"depthTest", false}, {"depthWrite", false}, {"toneMapped", false}
    })});
    const auto mesh = nativeMeshConstructor().construct({
        nativePlaneGeometryConstructor().construct({leftOnly ? 1 : 2, 2}), material
    });
    if (leftOnly) mesh.get("position").set("x", -0.5);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    return scene;
}

JSValue colorPass() {
    return nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({{"tDiffuse", fields({{"value", nullptr}})}})},
        {"vertexShader", R"(
            varying vec2 vUv;
            void main() {
                vUv = uv;
                gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
            }
        )"},
        {"fragmentShader", R"(
            uniform sampler2D tDiffuse;
            varying vec2 vUv;
            void main() {
                vec4 color = texture2D(tDiffuse, vUv);
                gl_FragColor = color.rbga;
            }
        )"}
    })});
}

void expectPixel(const std::vector<std::uint8_t>& pixels, int x, const Pixel& expected) {
    require(pixels.size() == size * size * 4, "The composer draws a full default framebuffer");
    const auto offset = (size / 2 * size + x) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        const int actual = pixels[offset + channel];
        require(std::abs(actual - expected[channel]) <= 1,
            "Pixel at x=" + std::to_string(x) + ", channel " + std::to_string(channel) +
            " expected " + std::to_string(expected[channel]) + ", got " + std::to_string(actual));
    }
}

void renderComposer(bool validation, bool mask, bool inverse = false) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    renderer.set("autoClear", false);
    const auto gl = call(renderer, "getContext");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto previous = nativeWebGLRenderTargetConstructor().construct({size, size});
    call(renderer, "setRenderTarget", {previous});

    std::vector<JSValue> args{renderer};
    if (mask) {
        args.push_back(nativeWebGLRenderTargetConstructor().construct({size, size, fields({
            {"stencilBuffer", true}
        })}));
    }
    const auto composer = nativeEffectComposerConstructor().construct(args);
    const auto initialWrite = composer.get("writeBuffer");
    const auto initialRead = composer.get("readBuffer");
    const auto add = [&](const JSValue& pass) { call(composer, "addPass", {pass}); };
    const auto render = nativeRenderPassConstructor().construct({makePlane(0x0000ff), camera});
    add(render);
    if (mask) {
        auto maskPass = nativeMaskPassConstructor().construct({makePlane(0xffffff, true), camera});
        maskPass.set("inverse", inverse);
        add(maskPass);
    }
    const auto color = colorPass();
    add(color);
    if (mask) add(nativeClearMaskPassConstructor().construct());
    const auto copy = nativeShaderPassConstructor().construct({CopyShader::nativeCopyShader().get("CopyShader")});
    add(copy);
    auto disabled = nativeShaderPassConstructor().construct();
    disabled.set("enabled", false);
    add(disabled);

    call(composer, "render", {1.0 / 60});
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), "The compositor reported GL error " + error.toString());
    require(copy.get("renderToScreen").strictEquals(true) && color.get("renderToScreen").strictEquals(false),
        "Only the last enabled pass draws to the default framebuffer");
    require(composer.get("writeBuffer").strictEquals(initialWrite) && composer.get("readBuffer").strictEquals(initialRead),
        "Both shader passes swap the buffers");
    require(call(renderer, "getRenderTarget").strictEquals(previous), "The composer restores the caller's target");
    const auto pixels = gpu.readPixels();
    expectPixel(pixels, size / 4, mask && inverse ? blue : green);
    expectPixel(pixels, size * 3 / 4, mask && !inverse ? blue : green);

    call(composer, "dispose");
    call(color, "dispose");
    call(copy, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderOutput(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("toneMapping", LinearToneMapping);
    renderer.set("toneMappingExposure", 0.25);
    renderer.set("outputColorSpace", SRGBColorSpace);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto hdr = nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({})},
        {"vertexShader", "void main() { gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", "void main() { gl_FragColor = vec4(2.0, 0.125, 0.5, 1.0); }"}
    })});
    const auto output = nativeOutputPassConstructor().construct();
    call(composer, "addPass", {hdr});
    call(composer, "addPass", {output});
    const auto srgb8 = [](double linear) {
        return int(std::lround(255 * (1.055 * std::pow(linear, 1.0 / 2.4) - 0.055)));
    };
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {srgb8(0.5), srgb8(0.03125), srgb8(0.125), 255});
    renderer.set("toneMappingExposure", 0.5);
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {255, 16, 64, 255});
    call(output, "dispose");
    call(hdr, "dispose");
    call(composer, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderEffects(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto save = nativeSavePassConstructor().construct();
    const auto texture = nativeTexturePassConstructor().construct({save.get("renderTarget").get("texture"), 0.5});
    const auto film = nativeFilmPassConstructor().construct({JSValue(0), true});
    const auto fxaa = nativeFXAAPassConstructor().construct();
    for (const auto& pass : {nativeRenderPassConstructor().construct({makePlane(0xff0000), camera}), save,
            nativeClearPassConstructor().construct({0x0000ff, 1}), texture, film, fxaa}) {
        call(composer, "addPass", {pass});
    }
    call(composer, "render", {0.25});
    // Premultiplied red at half opacity over blue, then linear luminance.
    const int gray = int(std::lround(255 * 0.5 * (0.2126 + 0.0722)));
    expectPixel(gpu.readPixels(), size / 2, {gray, gray, gray, 255});

    const auto dot = nativeDotScreenPassConstructor().construct({JSValue{}, JSValue{}, JSValue(0)});
    call(composer, "addPass", {dot});
    call(renderer, "setClearColor", {0xff00ff, 1});
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {0, 0, 0, 255});
    for (const auto& pass : {dot, fxaa, film, texture, save, composer}) call(pass, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool validation = argc > 1 && std::string_view(argv[1]) == "--validation";
        renderComposer(validation, false);
        renderComposer(validation, true);
        renderComposer(validation, true, true);
        renderEffects(validation);
        renderOutput(validation);
        std::cout << "Vulkan EffectComposer scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Vulkan EffectComposer failed: " << error.what() << '\n';
        return 1;
    }
}
