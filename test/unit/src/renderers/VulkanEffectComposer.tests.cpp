#include "cameras/OrthographicCamera.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "objects/Mesh.h"
#include "core/JSGlobal.h"
#include "postprocessing/AfterimagePass.h"
#include "postprocessing/BloomPass.h"
#include "postprocessing/HalftonePass.h"
#include "postprocessing/RenderTransitionPass.h"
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
void renderBloom(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    renderer.set("autoClear", false);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto target = nativeWebGLRenderTargetConstructor().construct({size, size, fields({
        {"type", HalfFloatType}, {"stencilBuffer", true}
    })});
    const auto composer = nativeEffectComposerConstructor().construct({renderer, target});
    const auto input = nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({})},
        {"vertexShader", "void main() { gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", "void main() { gl_FragColor = vec4(0.25, 0.125, 0.5, 1.0); }"}
    })});
    const auto mask = nativeMaskPassConstructor().construct({makePlane(0xffffff, true), camera});
    const auto bloom = nativeBloomPassConstructor().construct({0.5});
    const auto copy = nativeShaderPassConstructor().construct({CopyShader::nativeCopyShader().get("CopyShader")});
    for (const auto& pass : {input, mask, bloom, nativeClearMaskPassConstructor().construct(), copy}) {
        call(composer, "addPass", {pass});
    }
    call(composer, "render", {0.25});

    // The kernel preserves the uniform input. Additive blending scales the
    // blurred color by the combine strength and again by the resulting alpha.
    const auto pixels = gpu.readPixels();
    expectPixel(pixels, size / 4, {80, 40, 159, 255});
    expectPixel(pixels, size * 3 / 4, {64, 32, 128, 255});
    const auto gl = call(renderer, "getContext");
    require(call(gl, "getError").strictEquals(0), "Bloom leaves no GL errors");
    for (const auto& pass : {copy, bloom, input, composer}) call(pass, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderAfterimage(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);

    auto global = nativeGlobalObject();
    const auto originalWindow = global.getOwnPropertyDescriptor("window");
    global.set("window", fields({{"innerWidth", 2}, {"innerHeight", 3}}));
    const auto afterimage = nativeAfterimagePassConstructor().construct({0.5});
    if (originalWindow) global.defineProperty("window", *originalWindow);
    else global.erase("window");

    auto beauty = nativeRenderPassConstructor().construct({makePlane(0xff0000), camera});
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    call(composer, "addPass", {beauty});
    call(composer, "addPass", {afterimage});

    const auto firstOld = afterimage.get("_textureOld");
    const auto firstComp = afterimage.get("_textureComp");
    call(renderer, "setRenderTarget", {firstOld});
    call(renderer, "setClearColor", {0, 0});
    call(renderer, "clear");
    call(renderer, "setRenderTarget", {nullptr});

    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {255, 0, 0, 255});
    require(afterimage.get("_textureOld").strictEquals(firstComp), "Afterimage swaps its temporal targets");

    beauty.set("scene", makePlane(0x00ff00));
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {128, 255, 0, 255});
    require(afterimage.get("_textureOld").strictEquals(firstOld), "Afterimage reuses both temporal targets");

    beauty.set("scene", makePlane(0x0000ff));
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {64, 128, 255, 255});

    const auto gl = call(renderer, "getContext");
    require(call(gl, "getError").strictEquals(0), "Afterimage leaves no GL errors");
    call(afterimage, "dispose");
    call(composer, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderHalftone(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto gl = call(renderer, "getContext");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto halftone = nativeHalftonePassConstructor().construct({
        fields({{"blending", 0}, {"greyscale", true}})
    });
    call(composer, "addPass", {nativeRenderPassConstructor().construct({makePlane(0xff0000), camera})});
    call(composer, "addPass", {halftone});

    // Zero blend takes the original RGB before the shader averages its channels.
    call(composer, "render", {0.25});
    require(call(gl, "getError").strictEquals(0), "HalftonePass greyscale draw reported a GL error");
    expectPixel(gpu.readPixels(), size / 2, {85, 85, 85, 255});

    halftone.get("uniforms").get("disable").set("value", true);
    call(composer, "render", {0.25});
    require(call(gl, "getError").strictEquals(0), "HalftonePass bypass draw reported a GL error");
    expectPixel(gpu.readPixels(), size / 2, {255, 0, 0, 255});

    call(halftone, "dispose");
    call(composer, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderTransition(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto gl = call(renderer, "getContext");
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto transition = nativeRenderTransitionPassConstructor().construct({
        makePlane(0xff0000), camera, makePlane(0x0000ff), camera
    });
    call(composer, "addPass", {transition});

    call(transition, "useTexture", {false});
    call(transition, "setTransition", {0.25});
    call(composer, "render", {0.25});
    require(call(gl, "getError").strictEquals(0), "RenderTransitionPass untextured draw reported a GL error");
    expectPixel(gpu.readPixels(), size / 2, {64, 0, 191, 255});

    // Scene A's red channel supplies a constant mask of one. At this
    // threshold and ratio, the shader weights the two scenes equally.
    call(transition, "setTexture", {transition.get("_renderTargetA").get("texture")});
    call(transition, "useTexture", {true});
    call(transition, "setTextureThreshold", {0.5});
    call(transition, "setTransition", {0.625});
    call(composer, "render", {0.25});
    require(call(gl, "getError").strictEquals(0), "RenderTransitionPass textured draw reported a GL error");
    expectPixel(gpu.readPixels(), size / 2, {128, 0, 128, 255});

    call(transition, "dispose");
    call(composer, "dispose");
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
        renderBloom(validation);
        renderAfterimage(validation);
        renderHalftone(validation);
        renderTransition(validation);
        std::cout << "Vulkan EffectComposer scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Vulkan EffectComposer failed: " << error.what() << '\n';
        return 1;
    }
}
