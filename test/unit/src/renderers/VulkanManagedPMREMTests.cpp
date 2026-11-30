#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLCubeRenderTarget.h"
#include "renderers/WebGLRenderTarget.h"
#include "cameras/OrthographicCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "core/NativeArray.h"
#include "extras/DataUtils.h"
#include "extras/PMREMGenerator.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/MeshStandardMaterial.h"
#include "materials/RawShaderMaterial.h"
#include "math/Color.h"
#include "objects/Mesh.h"
#include "scenes/Scene.h"
#include "textures/DataTexture.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using Args = std::vector<JSValue>;
using ColorComponents = std::array<double, 4>;
constexpr int faceCount = 6;
constexpr int levelCount = 6;
constexpr int baseSize = 256;
constexpr int screenSize = 64;
constexpr ColorComponents dark{.25, .5, 2, 1};
constexpr ColorComponents bright{4, .5, 2, 1};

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

void finish(const VulkanRenderer& renderer, const JSValue& gl) {
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), "PMREM left GL error " + error.toString());
    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "PMREM emitted Vulkan validation messages");
}

JSValue hdrPanorama() {
    constexpr int width = 64;
    constexpr int height = 32;
    Uint16Array pixels(width * height * 4);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // Latitude-independent bright band centered at the +Z longitude, u = 0.75.
            const auto& color = x >= 44 && x < 52 ? bright : dark;
            const auto offset = (y * width + x) * 4;
            for (std::size_t channel = 0; channel < color.size(); ++channel) {
                pixels[offset + channel] = toHalfFloat(color[channel]);
            }
        }
    }
    auto texture = nativeDataTextureConstructor().construct({
        NativeArray_detail::wrap(pixels), width, height, RGBAFormat, HalfFloatType,
        EquirectangularReflectionMapping
    });
    texture.set("colorSpace", LinearSRGBColorSpace);
    texture.set("magFilter", LinearFilter);
    texture.set("minFilter", LinearFilter);
    texture.set("needsUpdate", true);
    return texture;
}

void checkLayout(const JSValue& target) {
    const auto texture = target.get("texture");
    require(target.get("isWebGLCubeRenderTarget").strictEquals(true) &&
        target.get("width").strictEquals(baseSize) && target.get("height").strictEquals(baseSize) &&
        target.get("depthBuffer").strictEquals(false), "PMREM allocates a 256-square cube without depth");
    require(texture.get("isCubeTexture").strictEquals(true) && texture.get("isPMREMTexture").strictEquals(true) &&
        texture.get("isRenderTargetTexture").strictEquals(true) && texture.get("name").strictEquals("PMREM"),
        "PMREM owns a canonical named cube render texture");
    require(texture.get("format").strictEquals(RGBAFormat) && texture.get("type").strictEquals(HalfFloatType) &&
        texture.get("colorSpace").strictEquals(LinearSRGBColorSpace), "PMREM stores linear RGBA16F radiance");
    require(texture.get("minFilter").strictEquals(LinearMipmapLinearFilter) &&
        texture.get("magFilter").strictEquals(LinearFilter) && texture.get("generateMipmaps").strictEquals(false),
        "PMREM mip storage keeps the source filters and uses manually rendered levels");
    const auto mipmaps = texture.get("mipmaps");
    require(mipmaps.length() == levelCount, "256-square PMREM stores exactly six mip levels");
    for (int level = 0; level < levelCount; ++level) {
        const auto mip = mipmaps.get(JSValue(level));
        const int size = baseSize >> level;
        require(mip.get("width").strictEquals(size) && mip.get("height").strictEquals(size),
            "PMREM has the source mip dimensions at level " + std::to_string(level));
    }
    const auto viewport = target.get("viewport");
    require(viewport.get("x").strictEquals(0) && viewport.get("y").strictEquals(0) &&
        viewport.get("z").strictEquals(baseSize) && viewport.get("w").strictEquals(baseSize),
        "PMREM restores the target viewport after its last mip");
}

// Read each face and level through an ordinary samplerCube draw into an RGBA16F target.
// One column per face and level avoids switching the tested source cube to an attachment.
std::array<ColorComponents, faceCount * levelCount> readMipCenters(VulkanRenderer& renderer, const JSValue& cube) {
    constexpr int width = faceCount * levelCount;
    const auto facade = renderer.object();
    const auto target = nativeWebGLRenderTargetConstructor().construct({width, 1,
        fields({{"type", HalfFloatType}, {"depthBuffer", false}})});
    const auto material = nativeRawShaderMaterialConstructor().construct({fields({
        {"glslVersion", GLSL3},
        {"uniforms", fields({{"filteredMap", fields({{"value", cube}})}})},
        {"vertexShader", "precision highp float; in vec3 position; void main() { gl_Position = vec4(position, 1.0); }"},
        {"fragmentShader", R"glsl(
precision highp float;
precision highp int;
uniform highp samplerCube filteredMap;
out vec4 color;
void main() {
    const vec3 directions[6] = vec3[6](vec3(1,0,0), vec3(-1,0,0), vec3(0,1,0),
        vec3(0,-1,0), vec3(0,0,1), vec3(0,0,-1));
    int column = int(gl_FragCoord.x);
    color = textureLod(filteredMap, directions[column % 6], float(column / 6));
}
)glsl"}
    })});
    auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    mesh.set("frustumCulled", false);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    call(facade, "setRenderTarget", {target});
    renderer.render(scene, camera);
    const auto pixels = renderer.readPixelsHalfFloat();
    require(pixels.size() == width * 4, "PMREM sampling writes every HDR readback column");

    std::array<ColorComponents, width> decoded{};
    for (std::size_t column = 0; column < decoded.size(); ++column) {
        for (std::size_t channel = 0; channel < decoded[column].size(); ++channel) {
            decoded[column][channel] = fromHalfFloat(pixels[column * 4 + channel]);
        }
    }
    call(facade, "setRenderTarget", {nullptr});
    call(target, "dispose");
    return decoded;
}

void expectRadiance(double actual, double expected, double tolerance, const std::string& context) {
    require(std::isfinite(actual) && std::abs(actual - expected) <= tolerance,
        context + " expected " + std::to_string(expected) + ", obtained " + std::to_string(actual));
}

// Observe the real renderer calls to check CubeCamera's face ordering and the selected mip viewport.
JSValue observePasses(JSValue facade, const JSValue& observedMesh) {
    auto passes = JSValue::array();
    const auto original = facade.get("render");
    facade.set("render", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) {
        if (args.at(0).sameValue(captures[2])) {
            const auto target = call(receiver, "getRenderTarget");
            const auto material = args.at(0).get("material");
            auto log = captures[0];
            log.set(JSValue(log.length()), fields({
                {"target", target}, {"face", call(receiver, "getActiveCubeFace")},
                {"level", call(receiver, "getActiveMipmapLevel")}, {"viewportWidth", target.get("viewport").get("z")},
                {"material", material.get("name")}, {"input", material.get("uniforms").get("envMap").get("value")}
            }));
        }
        return captures[1].call(receiver, args);
    }, {passes, original, observedMesh}));
    return passes;
}

void checkPass(const JSValue& passes, int first, const JSValue& target, const JSValue& source,
               int level, const char* material) {
    for (int face = 0; face < faceCount; ++face) {
        const auto pass = passes.get(JSValue(first + face));
        require(pass.get("target").sameValue(target) && pass.get("input").sameValue(source),
            "PMREM passes preserve their source and target texture identities");
        require(pass.get("face").strictEquals(face) && pass.get("level").strictEquals(level) &&
            pass.get("material").strictEquals(material), "PMREM executes each original shader in face order");
        require(pass.get("viewportWidth").strictEquals(baseSize >> level), "PMREM renders a mip-sized viewport");
    }
}

void directEquirectangular(bool validation) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    auto xr = facade.get("xr");
    xr.set("enabled", true);
    const auto gl = call(facade, "getContext");
    const auto generator = nativeClassicPMREMGeneratorConstructor().construct({facade});
    const auto previous = nativeWebGLCubeRenderTargetConstructor().construct({8, fields({{"depthBuffer", false}})});
    auto previousMips = previous.get("texture").get("mipmaps");
    call(previousMips, "push", {fields({{"width", 8}, {"height", 8}}), fields({{"width", 4}, {"height", 4}})});
    call(facade, "setRenderTarget", {previous, 4, 1});
    const auto framebuffer = call(gl, "getParameter", {0x8ca6});
    const auto programs = renderer.info.get("programs");
    const auto initialPrograms = programs.length();
    call(generator, "compileCubemapShader");
    call(generator, "compileEquirectangularShader");
    require(programs.length() == initialPrograms + 2, "PMREM prewarming creates both real conversion programs");
    call(generator, "compileCubemapShader");
    call(generator, "compileEquirectangularShader");
    require(programs.length() == initialPrograms + 2, "PMREM prewarming is idempotent");

    const auto panorama = hdrPanorama();
    const auto originalRender = facade.get("render");
    const auto passes = observePasses(facade, generator.get("_boxMesh"));
    const auto target = call(generator, "fromEquirectangular", {panorama});
    facade.set("render", originalRender);
    require(call(facade, "getRenderTarget").sameValue(previous) &&
        call(facade, "getActiveCubeFace").strictEquals(4) && call(facade, "getActiveMipmapLevel").strictEquals(1) &&
        call(gl, "getParameter", {0x8ca6}).sameValue(framebuffer) && xr.get("enabled").strictEquals(true),
        "PMREM preserves the previous target, face, mip, native framebuffer and XR flag");
    checkLayout(target);

    const auto sourceTarget = generator.get("_sourceTarget");
    const auto source = sourceTarget.get("texture");
    require(source.get("generateMipmaps").strictEquals(true) && source.get("mipmapsAutoUpdate").strictEquals(true) &&
        source.get("minFilter").strictEquals(LinearMipmapLinearFilter) && source.get("mipmaps").length() == 0,
        "The internal source generates a full mip chain and the PMREM retains its partial, manual chain");
    require(passes.length() == (levelCount + 1) * faceCount, "Conversion and every PMREM level render all six faces");
    checkPass(passes, 0, sourceTarget, panorama, 0, "PMREMEquirectangularToCubemap");
    for (int level = 0; level < levelCount; ++level) {
        checkPass(passes, (level + 1) * faceCount, target, source, level,
            level < 3 ? "PMREMGGXConvolution" : "PMREMGGXIntegration");
    }

    call(generator, "dispose");
    const auto radiance = readMipCenters(renderer, target.get("texture"));
    for (const auto& pixel : radiance) {
        expectRadiance(pixel[1], .5, .005, "Every face and mip conserves uniform green radiance");
        expectRadiance(pixel[2], 2, .01, "Every face and mip conserves uniform HDR blue radiance");
        expectRadiance(pixel[3], 1, .005, "Every face and mip is opaque");
    }
    expectRadiance(radiance[4][0], bright[0], .015, "+Z has the sharp HDR band in the mirror mip");
    expectRadiance(radiance[5][0], dark[0], .015, "-Z has the dark band in the mirror mip");
    expectRadiance(radiance[faceCount + 4][0], bright[0], .12, "The first glossy mip preserves the band center");
    const auto roughRed = radiance[(levelCount - 1) * faceCount + 4][0];
    require(roughRed > dark[0] + .15 && roughRed < bright[0] - .25,
        "The roughest GGX integration mip mixes both longitude bands, obtained " + std::to_string(roughRed));

    call(previous, "dispose");
    call(target, "dispose");
    call(panorama, "dispose");
    finish(renderer, gl);
    std::cout << "PMREM equirectangular verified 42 source renders and 36 GPU samples\n";
}

void directSceneAndCubemap(bool validation) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    const auto gl = call(facade, "getContext");
    const auto generator = nativeClassicPMREMGeneratorConstructor().construct({facade});

    // Capture a small HDR patch centered on +X against a dark, uniform sky.
    const auto sky = nativeColorConstructor().construct({dark[0], dark[1], dark[2]});
    call(facade, "setClearColor", {sky, 1});
    const auto material = nativeMeshBasicMaterialConstructor().construct();
    call(material.get("color"), "setRGB", {bright[0], bright[1], bright[2]});
    const auto geometry = nativePlaneGeometryConstructor().construct({.8, .8});
    const auto patch = nativeMeshConstructor().construct({geometry, material});
    patch.get("position").set("x", 2);
    patch.get("rotation").set("y", -std::acos(-1.0) / 2);
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {patch});

    facade.set("autoClear", false);
    facade.set("autoClearColor", false);
    facade.set("autoClearDepth", false);
    facade.set("autoClearStencil", false);
    const auto originalRender = facade.get("render");
    const auto scenePasses = observePasses(facade, generator.get("_boxMesh"));
    const auto captured = call(generator, "fromScene", {scene, .30});
    facade.set("render", originalRender);
    require(scene.get("background").isNull() &&
        facade.get("autoClear").strictEquals(false) && facade.get("autoClearColor").strictEquals(false) &&
        facade.get("autoClearDepth").strictEquals(false) && facade.get("autoClearStencil").strictEquals(false),
        "fromScene restores the background and the four automatic clear flags");
    checkLayout(captured);

    const auto sourceTarget = generator.get("_sourceTarget");
    const auto source = sourceTarget.get("texture");
    const auto capturedTexture = captured.get("texture");
    require(sourceTarget.get("depthBuffer").strictEquals(true) && source.get("mipmapsAutoUpdate").strictEquals(true),
        "fromScene captures depth and re-enables source mip updates after the initial blur");
    require(scenePasses.length() == (levelCount + 2) * faceCount, "fromScene adds two spherical Gaussian passes");
    checkPass(scenePasses, 0, captured, source, 0, "PMREMSphericalGaussianBlur");
    checkPass(scenePasses, faceCount, sourceTarget, capturedTexture, 0, "PMREMSphericalGaussianBlur");
    checkPass(scenePasses, 2 * faceCount, captured, source, 0, "PMREMGGXConvolution");

    facade.set("autoClear", true);
    facade.set("autoClearColor", true);
    facade.set("autoClearDepth", true);
    facade.set("autoClearStencil", true);
    const auto capturedRadiance = readMipCenters(renderer, capturedTexture);
    const auto softenedRed = capturedRadiance[0][0];
    require(softenedRed > dark[0] + .3 && softenedRed < bright[0] - .5,
        "A positive sigma mixes the HDR patch with its surroundings even at mip zero, obtained " +
        std::to_string(softenedRed));
    expectRadiance(capturedRadiance[1][0], dark[0], .015, "The opposite face keeps its dark background after blur");

    const auto cubePasses = observePasses(facade, generator.get("_boxMesh"));
    const auto converted = call(generator, "fromCubemap", {capturedTexture});
    facade.set("render", originalRender);
    checkLayout(converted);
    require(cubePasses.length() == (levelCount + 1) * faceCount, "fromCubemap converts and filters every face");
    checkPass(cubePasses, 0, sourceTarget, capturedTexture, 0, "PMREMCubemapToCubemap");
    checkPass(cubePasses, faceCount, converted, source, 0, "PMREMGGXConvolution");
    require(call(facade, "getRenderTarget").isNull() && call(gl, "getParameter", {0x8ca6}).isNull(),
        "Scene capture and cube conversion restore the default framebuffer");

    call(generator, "dispose");
    const auto convertedRadiance = readMipCenters(renderer, converted.get("texture"));
    for (int face = 0; face < faceCount; ++face) {
        expectRadiance(convertedRadiance[face][0], capturedRadiance[face][0], .025,
            "Converting a render target cubemap preserves the orientation of its mirror mip");
    }
    for (const auto* radiance : {&capturedRadiance, &convertedRadiance}) {
        for (const auto& pixel : *radiance) {
            expectRadiance(pixel[1], .5, .005, "Scene and cubemap preserve uniform green radiance");
            expectRadiance(pixel[2], 2, .01, "Scene and cubemap preserve uniform HDR blue radiance");
            expectRadiance(pixel[3], 1, .005, "Scene and cubemap preserve opaque alpha");
        }
    }

    call(converted, "dispose");
    call(captured, "dispose");
    call(geometry, "dispose");
    call(material, "dispose");
    finish(renderer, gl);
    std::cout << "PMREM fromScene and fromCubemap verified 72 GPU samples\n";
}

void automaticBackground(bool validation) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    const auto gl = call(facade, "getContext");
    const auto panorama = hdrPanorama();
    auto scene = nativeSceneConstructor().construct();
    scene.set("background", panorama);
    scene.set("backgroundIntensity", .2);
    scene.set("backgroundBlurriness", .1);
    auto camera = nativePerspectiveCameraConstructor().construct({50, 1, .1, 10});
    camera.get("rotation").set("y", std::acos(-1.0));

    const auto center = [&] {
        renderer.render(scene, camera);
        const auto pixels = renderer.readPixels();
        require(pixels.size() == screenSize * screenSize * 4, "Scene background produces a complete screen readback");
        const auto offset = (screenSize / 2 * screenSize + screenSize / 2) * 4;
        require(std::abs(int(pixels[offset + 1]) - 26) <= 2 && std::abs(int(pixels[offset + 2]) - 102) <= 2 &&
            pixels[offset + 3] == 255, "The filtered scene background retains constant HDR channels after intensity scaling");
        return int(pixels[offset]);
    };
    const int sharp = center();
    require(std::abs(sharp - 204) <= 8, "Low background blurriness samples the bright gloss mips");
    scene.set("backgroundBlurriness", 1);
    const int rough = center();
    require(rough > 20 && rough < sharp - 12, "High background blurriness samples the rough GGX mip");
    require(call(facade, "getRenderTarget").isNull() && call(gl, "getParameter", {0x8ca6}).isNull(),
        "Automatic background PMREM restores the default framebuffer");
    std::cout << "PMREM scene background verified 2 GPU readbacks\n";

    // Reuse the same environment with no explicit material map or lights.
    scene.set("background", nullptr);
    scene.set("environment", panorama);
    camera.get("rotation").set("y", 0);
    camera.get("position").set("z", 3);
    const auto material = nativeMeshStandardMaterialConstructor().construct({fields({
        {"metalness", 1}, {"roughness", 0}
    })});
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    const auto mesh = nativeMeshConstructor().construct({geometry, material});
    call(scene, "add", {mesh});
    const auto surface = [&] {
        renderer.render(scene, camera);
        const auto pixels = renderer.readPixels();
        require(pixels.size() == screenSize * screenSize * 4, "Scene environment produces a complete screen readback");
        const auto offset = (screenSize / 2 * screenSize + screenSize / 2) * 4;
        require(pixels[offset + 3] == 255, "The metallic surface is opaque");
        return ColorComponents{double(pixels[offset]) / 255, double(pixels[offset + 1]) / 255,
            double(pixels[offset + 2]) / 255, double(pixels[offset + 3]) / 255};
    };
    scene.set("environmentIntensity", 0);
    const auto unlit = surface();
    scene.set("environmentIntensity", .2);
    const auto reflected = surface();
    for (int channel = 0; channel < 3; ++channel) {
        expectRadiance(unlit[channel], 0, .005, "Zero environment intensity leaves the metal unlit");
        expectRadiance(reflected[channel], bright[channel] * .2, .055,
            "Scene.environment lights the metal with the +Z HDR reflection");
    }
    call(geometry, "dispose");
    call(material, "dispose");
    call(panorama, "dispose");
    finish(renderer, gl);
    std::cout << "PMREM scene environment verified 2 metallic surface readbacks\n";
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
            else throw std::invalid_argument("Unknown PMREM test option " + argument);
        }
        require(only.empty() || only == "equirectangular" || only == "background" || only == "scene-cubemap",
            "Unknown PMREM test scenario");
        if (only.empty() || only == "equirectangular") directEquirectangular(validation);
        if (only.empty() || only == "background") automaticBackground(validation);
        if (only.empty() || only == "scene-cubemap") directSceneAndCubemap(validation);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed PMREM failed: " << error.what() << '\n';
        return 1;
    }
}
