#include "cameras/OrthographicCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "objects/Mesh.h"
#include "core/JSGlobal.h"
#include "core/JSJobs.h"
#include "core/NativeArray.h"
#include "postprocessing/AfterimagePass.h"
#include "postprocessing/BloomPass.h"
#include "postprocessing/BokehPass.h"
#include "postprocessing/HalftonePass.h"
#include "postprocessing/RenderTransitionPass.h"
#include "postprocessing/ClearPass.h"
#include "postprocessing/CubeTexturePass.h"
#include "postprocessing/DotScreenPass.h"
#include "postprocessing/EffectComposer.h"
#include "postprocessing/FXAAPass.h"
#include "postprocessing/FilmPass.h"
#include "postprocessing/GlitchPass.h"
#include "postprocessing/GTAOPass.h"
#include "postprocessing/LUTPass.h"
#include "postprocessing/MaskPass.h"
#include "postprocessing/OutlinePass.h"
#include "postprocessing/OutputPass.h"
#include "postprocessing/RenderPass.h"
#include "postprocessing/RenderPixelatedPass.h"
#include "postprocessing/SAOPass.h"
#include "postprocessing/SavePass.h"
#include "postprocessing/SMAAPass.h"
#include "postprocessing/SSAARenderPass.h"
#include "postprocessing/SSAOPass.h"
#include "postprocessing/SSRPass.h"
#include "postprocessing/TAARenderPass.h"
#include "postprocessing/ShaderPass.h"
#include "postprocessing/TexturePass.h"
#include "postprocessing/UnrealBloomPass.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include "shaders/CopyShader.h"
#include "textures/CubeTexture.h"
#include "textures/Data3DTexture.h"
#include "textures/DataTexture.h"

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
void renderLut(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto textureBytes = nativeGlobalBinding("Uint8Array").construct({32});
    for (int texel = 0; texel < 8; ++texel) {
        // The cube maps (r, g, b) to (1 - r, b, g).
        textureBytes.set(JSValue(4 * texel + 0), (texel & 1) ? 0 : 255);
        textureBytes.set(JSValue(4 * texel + 1), (texel & 4) ? 255 : 0);
        textureBytes.set(JSValue(4 * texel + 2), (texel & 2) ? 255 : 0);
        textureBytes.set(JSValue(4 * texel + 3), 255);
    }
    auto texture = nativeData3DTextureConstructor().construct({textureBytes, 2, 2, 2});
    texture.set("magFilter", LinearFilter);
    texture.set("minFilter", LinearFilter);
    texture.set("needsUpdate", true);
    auto lut = nativeLUTPassConstructor().construct({fields({{"lut", texture}, {"intensity", 0.5}})});
    const auto input = nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({})},
        {"vertexShader", "void main() { gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", "void main() { gl_FragColor = vec4(0.25, 0.5, 0.75, 0.5); }"}
    })});
    call(composer, "addPass", {input});
    call(composer, "addPass", {lut});
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {128, 159, 159, 128});

    lut.set("intensity", 0);
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {64, 128, 191, 128});
    const auto gl = call(renderer, "getContext");
    require(call(gl, "getError").strictEquals(0), "LUTPass reported a GL error");
    for (const auto& resource : {lut, input, composer, texture}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderBokeh(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto scene = makePlane(0xff0000, true);
    auto backdrop = nativeMeshConstructor().construct({
        nativePlaneGeometryConstructor().construct({2, 2}),
        nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0x0000ff}, {"toneMapped", false}})})
    });
    backdrop.get("position").set("z", -0.1);
    scene.get("children").get(JSValue(0)).get("material").set("depthTest", true);
    scene.get("children").get(JSValue(0)).get("material").set("depthWrite", true);
    call(scene, "add", {backdrop});
    const auto camera = nativePerspectiveCameraConstructor().construct({35, 1, 2.5, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto bokeh = nativeBokehPassConstructor().construct({scene, camera, fields({
        {"focus", 3}, {"aperture", 1}, {"maxblur", 0.2}
    })});
    call(composer, "addPass", {nativeRenderPassConstructor().construct({scene, camera})});
    call(composer, "addPass", {bokeh});

    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2 - 1, {255, 0, 0, 255});

    bokeh.get("uniforms").get("focus").set("value", 20);
    call(composer, "render", {0.25});
    const auto defocused = gpu.readPixels();
    const auto offset = (size / 2 * size + size / 2 - 1) * 4;
    require(defocused.at(offset) < 250 && defocused.at(offset + 2) > 5,
        "Bokeh defocus blends both sides of the color boundary");
    require(scene.get("overrideMaterial").isNull(), "Bokeh restores the scene material");
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "Bokeh reported a GL error");
    for (const auto& resource : {bokeh, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderPixelation(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    call(renderer, "setClearColor", {0, 1});
    const auto scene = makePlane(0xff0000, true);
    auto material = scene.get("children").get(JSValue(0)).get("material");
    material.set("depthTest", true);
    material.set("depthWrite", true);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto pixelated = nativeRenderPixelatedPassConstructor().construct({4, scene, camera});
    pixelated.set("normalEdgeStrength", 0);
    call(composer, "addPass", {pixelated});
    call(composer, "render", {0.25});
    const auto pixels = gpu.readPixels();
    expectPixel(pixels, 7, {255, 0, 0, 255});
    expectPixel(pixels, 8, {153, 0, 0, 153});
    expectPixel(pixels, 11, {153, 0, 0, 153});
    expectPixel(pixels, 12, {0, 0, 0, 255});
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "RenderPixelatedPass reported a GL error");
    for (const auto& resource : {pixelated, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderGlitch(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    auto glitch = nativeGlitchPassConstructor().construct({4});
    call(composer, "addPass", {nativeRenderPassConstructor().construct({makePlane(0xff0000), camera})});
    call(composer, "addPass", {glitch});
    auto math = nativeGlobalBinding("Math");
    const auto originalRandom = math.get("random");
    math.set("random", JSValue::function(+[](const JSValue&, const std::vector<JSValue>&,
            const std::vector<JSValue>&) -> JSValue { return 0.5; }));
    call(composer, "render", {0.25});
    math.set("random", originalRandom);
    const auto active = gpu.readPixels();
    bool hasNoise = false;
    for (std::size_t i = 1; i < active.size(); i += 4) hasNoise = hasNoise || active[i] > 10;
    require(hasNoise, "GlitchPass draws noise during the active trigger");

    glitch.set("_curF", 100);
    glitch.set("_randX", 180);
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {255, 0, 0, 255});
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "GlitchPass reported a GL error");
    for (const auto& resource : {glitch, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderCubeTexture(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto faces = JSValue::array();
    for (int face = 0; face < 6; ++face) {
        auto bytes = nativeGlobalBinding("Uint8Array").construct({4});
        bytes.set(JSValue(0), face == 4 ? 255 : 0);
        bytes.set(JSValue(1), face == 5 ? 255 : 0);
        bytes.set(JSValue(3), 255);
        faces.set(JSValue(face), nativeDataTextureConstructor().construct({bytes, 1, 1}));
    }
    auto texture = nativeCubeTextureConstructor().construct({faces});
    texture.set("magFilter", NearestFilter);
    texture.set("minFilter", NearestFilter);
    texture.set("generateMipmaps", false);
    texture.set("needsUpdate", true);
    auto camera = nativePerspectiveCameraConstructor().construct({50, 1, 0.1, 10});
    const auto cube = nativeCubeTexturePassConstructor().construct({camera, texture});
    call(composer, "addPass", {cube});
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, green);
    camera.get("rotation").set("y", std::acos(-1.0));
    call(camera, "updateMatrixWorld");
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {255, 0, 0, 255});
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "CubeTexturePass reported a GL error");
    for (const auto& resource : {cube, composer, texture}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderSmaa(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto input = nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({})},
        {"vertexShader", "varying vec2 vUv; void main() { vUv = uv; gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", "varying vec2 vUv; void main() { gl_FragColor = vUv.x > 0.8 * vUv.y ? vec4(1,0,0,1) : vec4(0,0,1,1); }"}
    })});
    const auto pass = nativeSMAAPassConstructor().construct();
    const auto area = pass.get("_areaTexture"), search = pass.get("_searchTexture");
    require(area.get("version").strictEquals(0) && search.get("version").strictEquals(0),
        "SMAA defers lookup texture uploads until the image load tasks");
    require(drainHostTasks(2) == 2, "Both SMAA lookup image tasks ran");
    const auto checkLookup = [](const JSValue& texture, int width, int height, std::uint32_t expected) {
        const auto image = texture.get("image");
        require(image.get("width").strictEquals(width) && image.get("height").strictEquals(height) &&
                texture.get("version").strictEquals(1), "SMAA loads the expected lookup texture");
        const auto rgba = std::get<Uint8Array>(NativeArray_detail::unwrap(image.get("data")).storage());
        std::uint32_t hash = 2166136261u;
        for (auto byte : rgba) hash = (hash ^ byte) * 16777619u;
        // Reference hashes from the pinned PNGs decoded to RGBA8.
        require(hash == expected, "SMAA lookup pixels match the upstream PNG");
    };
    checkLookup(area, 160, 560, 0x89bc3c65u);
    checkLookup(search, 66, 33, 0xfb38e405u);
    call(composer, "addPass", {input});
    call(composer, "addPass", {pass});
    call(composer, "render", {0.25});
    const auto pixels = gpu.readPixels();
    expectPixel(pixels, 2, blue);
    expectPixel(pixels, 20, {255, 0, 0, 255});
    bool hasBlendedEdge = false;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        if (pixels[i] > 5 && pixels[i + 2] > 5) hasBlendedEdge = true;
    }
    require(hasBlendedEdge, "SMAA blends the diagonal edge");
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "SMAA reported a GL error");
    for (const auto& resource : {pass, input, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderSupersampling(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto scene = makePlane(0xff0000, true);
    const auto mesh = scene.get("children").get(JSValue(0));
    mesh.get("position").set("x", -0.5 + 1.0 / size);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto pass = nativeSSAARenderPassConstructor().construct({scene, camera, 0x0000ff, 1});
    pass.set("sampleLevel", 1);
    pass.set("unbiased", false);
    call(composer, "addPass", {pass});
    call(composer, "render", {0.25});
    const auto pixels = gpu.readPixels();
    expectPixel(pixels, 4, {255, 0, 0, 255});
    expectPixel(pixels, size / 2, {128, 0, 128, 255});
    expectPixel(pixels, 20, blue);
    require(camera.get("view").get("enabled").strictEquals(false), "SSAA clears the jitter view");
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "SSAA reported a GL error");
    for (const auto& resource : {pass, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderTemporalSampling(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    // Overscan to avoid edge coverage variation while testing frame accumulation.
    const auto fullScene = [](int color) {
        auto scene = makePlane(color);
        call(scene.get("children").get(JSValue(0)).get("scale"), "setScalar", {2});
        return scene;
    };
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    auto pass = nativeTAARenderPassConstructor().construct({fullScene(0xff0000), camera});
    pass.set("sampleLevel", 4);
    pass.set("unbiased", false);
    pass.set("accumulate", true);
    const auto copy = nativeShaderPassConstructor().construct({CopyShader::nativeCopyShader().get("CopyShader")});
    call(composer, "addPass", {pass});
    call(composer, "addPass", {copy});
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {255, 0, 0, 255});
    require(pass.get("accumulateIndex").strictEquals(16), "TAA accumulates 16 samples per frame");

    pass.set("scene", fullScene(0x00ff00));
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {128, 128, 0, 255});
    require(pass.get("accumulateIndex").strictEquals(32), "TAA completes its jitter pattern");

    pass.set("scene", fullScene(0x0000ff));
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {128, 128, 0, 255});
    pass.set("sampleLevel", 0);
    pass.set("accumulate", false);
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, blue);
    require(pass.get("accumulateIndex").strictEquals(-1), "TAA resets after fallback to SSAA");
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "TAA reported a GL error");
    for (const auto& resource : {copy, pass, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderUnrealBloom(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    renderer.set("autoClear", false);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto input = nativeShaderPassConstructor().construct({fields({
        {"uniforms", fields({})},
        {"vertexShader", "void main() { gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", "void main() { gl_FragColor = vec4(0.25, 0.25, 0.25, 1.0); }"}
    })});
    auto bloom = nativeUnrealBloomPassConstructor().construct({JSValue{}, 0.5, 0, 0.75});
    call(composer, "addPass", {input});
    call(composer, "addPass", {bloom});

    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 2, {64, 64, 64, 255});

    bloom.set("threshold", 0.1);
    call(composer, "render", {0.25});
    const auto pixels = gpu.readPixels();
    const auto offset = (size / 2 * size + size / 2) * 4;
    require(pixels.at(offset) > 80 && pixels.at(offset) == pixels.at(offset + 1) &&
            pixels.at(offset) == pixels.at(offset + 2), "UnrealBloom composites the bright pixels");
    require(call(call(renderer, "getContext"), "getError").strictEquals(0), "UnrealBloom reported a GL error");
    for (const auto& resource : {bloom, input, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderAmbientOcclusion(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto scene = makePlane(0x0000ff, true);
    auto meshMaterial = scene.get("children").get(JSValue(0)).get("material");
    meshMaterial.set("depthTest", true);
    meshMaterial.set("depthWrite", true);
    const auto camera = nativePerspectiveCameraConstructor().construct({36, 1, .5, 10});
    camera.get("position").set("z", 3);
    const auto composer = nativeEffectComposerConstructor().construct({renderer});
    call(composer, "addPass", {nativeRenderPassConstructor().construct({scene, camera})});

    const auto gtaoConstructor = nativeGTAOPassConstructor();
    const auto saoConstructor = nativeSAOPassConstructor();
    const auto ssaoConstructor = nativeSSAOPassConstructor();
    auto gtao = gtaoConstructor.construct({scene, camera, size, size});
    auto sao = saoConstructor.construct({scene, camera});
    auto ssao = ssaoConstructor.construct({scene, camera, size, size});
    const auto setOutput = [](JSValue pass, const JSValue& constructor, const char* output) {
        if (constructor.strictEquals(nativeSAOPassConstructor())) pass = pass.get("params");
        pass.set("output", constructor.get("OUTPUT").get(output));
    };
    auto gl = call(renderer, "getContext");
    for (const auto& [pass, constructor] : {std::pair{gtao, gtaoConstructor},
                                           std::pair{sao, saoConstructor},
                                           std::pair{ssao, ssaoConstructor}}) {
        const auto name = constructor.get("name").string();
        const char* stage = "set output";
        try {
            setOutput(pass, constructor, "Normal");
            stage = "add";
            call(composer, "addPass", {pass});
            stage = "render";
            call(composer, "render", {0.25});
            stage = "read";
            const auto pixels = gpu.readPixels();
            expectPixel(pixels, size / 4, {128, 128, 255, 255});
            expectPixel(pixels, size * 3 / 4, {47, 47, 255, 255});
            require(scene.get("overrideMaterial").isNull(), "Ambient occlusion restores the scene material");
            require(call(gl, "getError").strictEquals(0), "Ambient occlusion reported a GL error");
            call(composer, "removePass", {pass});
        } catch (const std::exception& error) {
            throw std::runtime_error(name + " Normal/" + stage + ": " + error.what());
        }
    }

    const auto depth = gtao.get("depthTexture");
    call(gtao, "setGBuffer", {depth});
    call(composer, "addPass", {gtao});
    call(composer, "render", {0.25});
    expectPixel(gpu.readPixels(), size / 4, {0, 0, 0, 0});
    setOutput(gtao, gtaoConstructor, "Depth");
    call(composer, "render", {0.25});
    const auto depthPixels = gpu.readPixels();
    const auto nearPixel = (size / 2 * size + size / 4) * 4;
    const auto farPixel = (size / 2 * size + size * 3 / 4) * 4;
    require(depthPixels.at(nearPixel) > depthPixels.at(farPixel), "GTAO displays external depth");
    require(call(gl, "getError").strictEquals(0), "GTAO external depth reported a GL error");
    for (const auto& resource : {gtao, sao, ssao, composer}) call(resource, "dispose");
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderOutline(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    call(renderer, "setClearColor", {0, 1});
    const auto scene = nativeSceneConstructor().construct();
    const auto makeMesh = [](double width, double height, double x, double z) {
        const auto mesh = nativeMeshConstructor().construct({
            nativePlaneGeometryConstructor().construct({width, height}),
            nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0x0000ff}})})
        });
        call(mesh.get("position"), "set", {x, 0, z});
        return mesh;
    };
    const auto selected = makeMesh(1, 1, 0, 0);
    auto selection = JSValue::array();
    selection.set(JSValue(0), selected);
    for (const bool perspective : {false, true}) {
        // The nearer blue plane covers just the left half of the selected square.
        const auto occluder = perspective ? makeMesh(0.5, 1, -0.25, 0.5) : makeMesh(1, 2, -0.5, 0.5);
        call(scene, "add", {selected, occluder});
        const auto camera = perspective ? nativePerspectiveCameraConstructor().construct({90, 1, 0.1, 10})
            : nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 0.1, 10});
        camera.get("position").set("z", 1);
        const auto composer = nativeEffectComposerConstructor().construct({renderer});
        const auto beauty = nativeRenderPassConstructor().construct({scene, camera});
        auto outline = nativeOutlinePassConstructor().construct({JSValue{}, scene, camera, selection});
        outline.set("downSampleRatio", 1);
        call(outline.get("visibleEdgeColor"), "setRGB", {0, 1, 0});
        call(outline.get("hiddenEdgeColor"), "setRGB", {1, 0, 0});
        call(composer, "addPass", {beauty});
        call(composer, "addPass", {outline});
        call(composer, "render", {0.25});

        const auto pixels = gpu.readPixels();
        expectPixel(pixels, size / 2, blue);
        expectPixel(pixels, 1, blue);
        expectPixel(pixels, size - 2, {0, 0, 0, 255});
        const auto leftEdge = (size / 2 * size + size / 4 - 1) * 4;
        const auto rightEdge = (size / 2 * size + size * 3 / 4) * 4;
        require(pixels.at(leftEdge) > 16 && pixels.at(leftEdge + 1) <= 1 && pixels.at(leftEdge + 2) == 255,
                "OutlinePass adds a red hidden edge over the blue occluder");
        require(pixels.at(rightEdge) <= 1 && pixels.at(rightEdge + 1) > 16 && pixels.at(rightEdge + 2) <= 1,
                "OutlinePass adds a green visible edge past the blue silhouette");
        require(selected.get("visible").strictEquals(true) && occluder.get("visible").strictEquals(true) &&
                scene.get("overrideMaterial").isNull(), "OutlinePass restores scene visibility and material");
        const auto error = call(call(renderer, "getContext"), "getError");
        require(error.strictEquals(0), "OutlinePass reported GL error " + error.toString());
        for (const auto& resource : {outline, beauty, composer}) call(resource, "dispose");
        call(scene, "remove", {selected, occluder});
    }
    for (const auto& message : gpu.getValidationMessages()) throw std::runtime_error(message);
}

void renderSsr(bool validation) {
    VulkanRenderer gpu({size, size, validation});
    auto renderer = gpu.object();
    renderer.set("outputColorSpace", LinearSRGBColorSpace);
    const auto scene = nativeSceneConstructor().construct();
    const auto camera = nativePerspectiveCameraConstructor().construct({60, 1, 1, 20});
    const auto geometry = nativePlaneGeometryConstructor().construct({3, 4});
    auto left = nativeMeshConstructor().construct({
        geometry, nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0xff0000}})})
    });
    auto right = nativeMeshConstructor().construct({
        geometry, nativeMeshBasicMaterialConstructor().construct({fields({{"color", 0x00ff00}})})
    });
    call(left.get("position"), "set", {-1.5, 0, -3});
    call(right.get("position"), "set", {1.5, 0, -3});
    call(scene, "add", {left, right});
    auto selection = JSValue::array();
    selection.set(JSValue(0), left);
    const auto constructor = nativeSSRPassConstructor();
    const auto outputs = constructor.get("OUTPUT");
    auto pass = constructor.construct({fields({
        {"renderer", renderer}, {"scene", scene}, {"camera", camera},
        {"width", size}, {"height", size}, {"selects", selection}
    })});
    pass.set("renderToScreen", true);
    pass.set("resolutionScale", 0.5);
    auto render = [&](const char* output) {
        pass.set("output", outputs.get(output));
        call(pass, "render", {renderer, nullptr});
        for (const auto& msg : gpu.getValidationMessages()) throw std::runtime_error(msg);
        const auto error = call(call(renderer, "getContext"), "getError");
        if (error.toNumber() != 0) throw std::runtime_error("GL error " + error.toString());
        const auto pixels = gpu.readPixels();
        const auto pixelAt = [&](int x) {
            const auto off = (size / 2 * size + x) * 4;
            return std::array{int(pixels.at(off)), int(pixels.at(off + 1)), int(pixels.at(off + 2)), int(pixels.at(off + 3))};
        };
        return std::pair{pixelAt(size / 4), pixelAt(3 * size / 4)};
    };
    const auto metal = render("Metalness");
    require(metal.first[0] == 255 && metal.second[0] == 0, "selected and unselected masking");
    const auto beauty = render("Beauty");
    require(beauty.first[0] == 255 && beauty.second[1] == 255, "beauty colors");
    const auto normals = render("Normal");
    require(std::abs(normals.first[0] - 128) <= 1 && normals.first[2] == 255, "normal points up");
    const auto depth = render("Depth");
    require(depth.first[0] > 0 && depth.first[0] < 255, "non-background depth");
    render("Default");
    pass.set("bouncing", true);
    render("Default");
    call(left.get("position"), "set", {-0.75, 0, -4});
    call(left.get("rotation"), "set", {0, 0.7, 0});
    call(right.get("position"), "set", {1.15, 0, -3});
    call(right.get("rotation"), "set", {0, -0.75, 0});
    pass.set("bouncing", false);
    pass.set("blur", false);
    pass.set("resolutionScale", 1);
    pass.set("output", outputs.get("SSR"));
    pass.set("infiniteThick", true);
    pass.set("distanceAttenuation", false);
    pass.set("fresnel", false);
    call(pass, "render", {renderer, nullptr});
    std::size_t hits = 0;
    const auto reflected = gpu.readPixels();
    for (std::size_t off = 0; off < reflected.size(); off += 4) {
        if (reflected[off] < 8 && reflected[off + 1] > 240 && reflected[off + 2] < 8 &&
            reflected[off + 3] > 110 && reflected[off + 3] < 145) {
            ++hits;
        }
    }
    require(hits > 0, "SSR must find opaque green surface");
    call(pass, "dispose");
    for (const auto& msg : gpu.getValidationMessages()) throw std::runtime_error(msg);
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
        renderLut(validation);
        renderBokeh(validation);
        renderPixelation(validation);
        renderGlitch(validation);
        renderCubeTexture(validation);
        renderSmaa(validation);
        renderSupersampling(validation);
        renderTemporalSampling(validation);
        renderUnrealBloom(validation);
        renderOutline(validation);
        renderSsr(validation);
        try {
            renderAmbientOcclusion(validation);
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string("Ambient occlusion: ") + error.what());
        }
        std::cout << "Vulkan EffectComposer scenarios passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Vulkan EffectComposer failed: " << error.what() << '\n';
        return 1;
    }
}
