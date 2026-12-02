#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "core/JSRegExp.h"
#include "loaders/HDRLoader.h"
#include "loaders/NativeBlobURL.h"
#include "core/NativeArray.h"
#include "core/RenderTarget.h"
#include "geometries/PlaneGeometry.h"
#include "loaders/MaterialXLoader.h"
#include "lights/AmbientLight.h"
#include "lights/DirectionalLight.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "materials/nodes/MeshPhysicalNodeMaterial.h"
#include "nodes/accessors/UV.h"
#include "nodes/display/NormalMapNode.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
using Image = std::vector<std::uint8_t>;
using RGB = std::array<int, 3>;
constexpr unsigned extent = 32;
constexpr std::array<std::array<unsigned, 2>, 5> samples = {{{9, 9}, {22, 9}, {16, 16}, {9, 22}, {22, 22}}};

const char graphXML[] = R"XML(
<materialx version="1.39" colorspace="lin_rec709">
  <nodegraph name="Sum">
    <add name="mix_components" type="color3">
      <input name="in1" type="color3" value="0.125, 0.125, 0.5"/>
      <input name="in2" type="color3" value="0.125, 0.375, 0.25"/>
    </add>
    <output name="out" type="color3" nodename="mix_components"/>
  </nodegraph>
</materialx>)XML";

JSValue awaitResult(const JSValue& promise) {
    auto state = JSValue::object();
    const auto settle = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto result = captures[0];
            result.set(captures[1], args.empty() ? JSValue{} : args.front());
            return {};
        }, {state, key});
    };
    awaitNativePromise(promise, settle("value"), settle("error"));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!state.hasOwn("value") && !state.hasOwn("error")) {
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Timed out awaiting result");
        if (drainMicrotasks() || drainHostTasks()) continue;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (state.hasOwn("error")) throw std::runtime_error(state.get("error").toString());
    return state.get("value");
}

void initialize(WebGPURenderer& renderer) {
    if (!awaitResult(renderer.init()).strictEquals(renderer.object())) throw std::runtime_error("Unexpected renderer");
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

JSValue tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}

JSValue parseMaterial(const JSValue& loader, const std::string& xml, const char* name, const JSValue& expectedClass) {
    const auto result = call(loader, "parse", {xml});
    const auto errors = result.get("errors");
    if (errors.type() != JSValue::Type::Array || errors.length() != 0)
        throw std::runtime_error(std::string(name) + ": loader reported errors");
    const auto material = result.get("materials").get(name);
    if (!material.isObject() || !material.instanceOf(expectedClass) || !material.get("name").strictEquals(name))
        throw std::runtime_error(std::string(name) + ": missing or incorrect material from loader");
    return material;
}

Image draw(WebGPURenderer& renderer, const JSValue& scene, const JSValue& camera) {
    renderer.render(scene, camera);
    auto bytes = renderer.vulkanBackend().readPixels();
    if (bytes.size() != extent * extent * 4) throw std::runtime_error("Unexpected Vulkan readback dimensions");
    return bytes;
}

RGB pixel(const Image& bytes, unsigned x, unsigned y) {
    const auto i = 4 * (extent * y + x);
    return {bytes[i], bytes[i + 1], bytes[i + 2]};
}

void check(const Image& actual, unsigned x, unsigned y, RGB expected, int tolerance, const char* label) {
    const auto found = pixel(actual, x, y);
    for (unsigned c = 0; c < 3; ++c) {
        if (std::abs(found[c] - expected[c]) > tolerance)
            throw std::runtime_error(std::string(label) + " at pixel (" + std::to_string(x) + "," + std::to_string(y) +
                "), channel " + std::to_string(c) + ": expected " + std::to_string(expected[c]) + ", got " + std::to_string(found[c]));
    }
}

Image readTarget(WebGPURenderer& renderer, const JSValue& target) {
    const auto data = awaitResult(renderer.readRenderTargetPixelsAsync(target, 0, 0, extent, extent));
    const auto array = NativeArray_detail::unwrap(data);
    const auto& bytes = std::get<Uint8Array>(array.storage());
    if (bytes.size() != extent * extent * 4) throw std::runtime_error("Unexpected target readback size");
    return Image(bytes.begin(), bytes.end());
}

JSValue archiveURL(const char* name) {
    const auto fixture = std::filesystem::path(__FILE__).parent_path() / "fixtures" / name;
    std::ifstream file(fixture, std::ios::binary);
    if (!file) throw std::runtime_error("Could not open the MaterialX texture archive: " + fixture.string());
    const Image archive{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return NativeBlobURL::create(Uint8Array(archive));
}

void checkArchivedTexture(WebGPURenderer& renderer, const JSValue& scene, const JSValue& camera, JSValue mesh) {
    const auto url = archiveURL("quadrants.mtlx.zip");
    LoadingManager manager;
    HDRLoader hdr(manager);
    manager.addHandler(createNativeRegExp("^blob:"), hdr.object());
    MaterialXLoader loader(manager);
    const auto result = awaitResult(loader.loadAsync(url));
    NativeBlobURL::revoke(url);
    if (result.get("log").length() != 0)
        throw std::runtime_error("MaterialX HDR load reported: " + result.get("log").toJSON().value().dump());
    const auto material = result.get("materials").get("Quadrants");
    if (!material.instanceOf(nativeMeshBasicNodeMaterialConstructor()))
        throw std::runtime_error("Missing Quadrants material in loaded archive");
    loader.dispose();
    mesh.set("material", material);
    const auto target = nativeRenderTargetConstructor().construct({extent, extent});
    renderer.setRenderTarget(target);
    renderer.render(scene, camera);
    const auto pixels = readTarget(renderer, target);
    // Measured with the pinned WebGPURenderer in materialx-archive-pixels.html.
    check(pixels, 9, 9, {0, 0, 255}, 1, "archived HDR upper left");
    check(pixels, 22, 9, {255, 255, 0}, 1, "archived HDR upper right");
    check(pixels, 16, 16, {113, 170, 28}, 1, "archived HDR bilinear center");
    check(pixels, 9, 22, {255, 0, 0}, 1, "archived HDR lower left");
    check(pixels, 22, 22, {0, 255, 0}, 1, "archived HDR lower right");
    check(pixels, 1, 1, {0, 0, 0}, 0, "archived HDR exterior");
    renderer.setRenderTarget(nullptr);
    call(target, "dispose");
}

JSValue archivedMaterials(const char* name) {
    const auto url = archiveURL(name);
    LoadingManager manager;
    // Serve the archive by its relative filename, just as in the browser reference.
    // The embedded images keep the object URLs supplied by MaterialXLoader.
    manager.setURLModifier(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        return args[0].strictEquals(captures[0]) ? captures[1] : args[0];
    }, {name, url}));
    MaterialXLoader loader(manager);
    const auto result = awaitResult(loader.loadAsync(name));
    NativeBlobURL::revoke(url);
    if (result.get("log").length() != 0)
        throw std::runtime_error(std::string(name) + ": " + result.get("log").toJSON().value().dump());
    loader.dispose();
    return result.get("materials");
}

void checkArchivedRasterImages(WebGPURenderer& renderer, const JSValue& scene, const JSValue& camera, JSValue mesh) {
    const auto materials = archivedMaterials("raster-images.mtlx.zip");
    // Each alpha graph outputs the sampled alpha as gray, so even an opaque
    // MeshBasicNodeMaterial exposes the decoder's alpha channel. JPEGColor uses
    // the document's srgb_texture to lin_rec709 conversion.
    struct MaterialSamples { const char* name; std::array<RGB, samples.size()> colors; int tolerance; };
    constexpr MaterialSamples cases[] = {
        {"PNGColor",  {{{215,65,145}, {57,131,221}, {69,160,131}, {170,35,95}, {45,195,120}}}, 1},
        {"PNGAlpha",  {{{153,153,153}, {255,255,255}, {106,106,106}, {51,51,51}, {85,85,85}}}, 1},
        {"JPEGColor", {{{11,34,142}, {173,111,11}, {37,90,35}, {156,10,25}, {14,116,41}}}, 2},
        {"JPEGAlpha", {{{255,255,255}, {255,255,255}, {255,255,255}, {255,255,255}, {255,255,255}}}, 0}
    };
    const auto target = nativeRenderTargetConstructor().construct({extent, extent});
    renderer.setRenderTarget(target);
    for (const auto& entry : cases) {
        const auto material = materials.get(entry.name);
        if (!material.instanceOf(nativeMeshBasicNodeMaterialConstructor()))
            throw std::runtime_error(std::string("Missing archived MaterialX material ") + entry.name);
        mesh.set("material", material);
        renderer.render(scene, camera);
        const auto pixels = readTarget(renderer, target);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const auto [x,y] = samples[i];
            check(pixels, x, y, entry.colors[i], entry.tolerance, entry.name);
        }
        check(pixels, 1, 1, {0, 0, 0}, 0, entry.name);
    }
    renderer.setRenderTarget(nullptr);
    call(target, "dispose");
}

void checkDirectionalNormalMap(WebGPURenderer& renderer, const JSValue& scene, const JSValue& camera) {
    const auto materials = archivedMaterials("lit-normal-map.mtlx.zip");
    const auto light = nativeDirectionalLightConstructor().construct({0xffffff, std::numbers::pi * .75});
    call(scene, "add", {light, light.get("target")});
    const auto target = nativeRenderTargetConstructor().construct({extent, extent});
    renderer.setRenderTarget(target);
    // Edge WebGPU measurements from materialx-directional-pixels.html. Both materials
    // use the same sRGB JPEG albedo. Mapped also decodes a four-quadrant PNG normal map.
    struct LitCase {
        const char* name;
        int x, y, z;
        std::array<RGB, samples.size()> colors;
    };
    constexpr LitCase cases[] = {
        {"Flat",   0,0,1, {{{8,25,107}, {130,83,8}, {28,67,26}, {117,8,19}, {10,87,30}}}},
        {"Mapped", 0,0,1, {{{5,16,68}, {84,54,5}, {23,56,22}, {75,5,12}, {7,56,20}}}},
        {"Mapped", 1,0,1, {{{4,12,49}, {60,38,4}, {6,14,5}, {116,8,19}, {0,0,0}}}},
        {"Mapped",-1,0,1, {{{4,11,48}, {59,38,4}, {27,65,25}, {0,0,0}, {10,87,30}}}},
        {"Mapped", 0,1,1, {{{8,25,106}, {0,0,0}, {14,35,13}, {53,3,9}, {5,40,14}}}},
        {"Mapped", 0,0,-1, {{{0,0,0}, {0,0,0}, {0,0,0}, {0,0,0}, {0,0,0}}}}
    };
    for (const bool hasTangents : {true, false}) {
        const auto geometry = nativePlaneGeometryConstructor().construct({1.5, 1.5});
        if (hasTangents) call(geometry, "computeTangents");
        auto mesh = nativeMeshConstructor().construct({geometry, materials.get("Flat")});
        call(scene, "add", {mesh});
        for (const auto& entry : cases) {
            const auto material = materials.get(entry.name);
            if (!material.instanceOf(nativeMeshPhysicalNodeMaterialConstructor()))
                throw std::runtime_error(std::string("Missing physical MaterialX material ") + entry.name);
            mesh.set("material", material);
            call(light.get("position"), "set", {entry.x, entry.y, entry.z});
            renderer.render(scene, camera);
            const auto pixels = readTarget(renderer, target);
            const auto label = std::string(entry.name) + (hasTangents ? " with" : " without")
                + " tangents, light (" + std::to_string(entry.x) + "," + std::to_string(entry.y)
                + "," + std::to_string(entry.z) + ")";
            // The pinned MaterialX Mapped graph gives black for every light without tangents.
            const bool black = !hasTangents && std::string_view(entry.name) == "Mapped";
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const auto [x,y] = samples[i];
                check(pixels, x, y, black ? RGB{0,0,0} : entry.colors[i], black ? 0 : 2, label.c_str());
            }
            check(pixels, 1, 1, {0,0,0}, 0, label.c_str());
        }
        call(scene, "remove", {mesh});
        call(geometry, "dispose");
    }
    call(scene, "remove", {light, light.get("target")});

    // The ordinary TSL normal map uses the derivative frame. Encode the view-space
    // normal as linear RGB so mirrored and anisotropic UVs give distinct colors.
    auto frame = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto normal = nativeNormalMapNodeBinding("normalMap").call({}, {tsl("vec3", {.875, .75, .75})});
    frame.set("colorNode", call(call(normal, "mul", {.5}), "add", {.5}));
    auto derivatives = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto texcoord = nativeUVBinding("uv").call();
    const auto gradient = tsl("vec3", {call(texcoord.get("x"), "dFdx"), call(texcoord.get("y"), "dFdy"), 0});
    derivatives.set("colorNode", call(call(gradient, "mul", {6}), "add", {.5}));
    struct FrameCase { double scaleU, scaleV; RGB color, gradient; const char* label; };
    constexpr FrameCase frames[] = {
        {1, 1, {220,189,189}, {191,191,128}, "ordinary UV"},
        {-1, 1, {35,189,189}, {64,191,128}, "mirrored U"},
        {1, -1, {220,66,189}, {191,64,128}, "mirrored V"},
        {.5, 1, {187,207,207}, {159,191,128}, "half-scale U"},
        {0, 0, {128,128,255}, {128,128,128}, "collapsed UV"}
    };
    for (const auto& entry : frames) {
        const auto geometry = nativePlaneGeometryConstructor().construct({1.5, 1.5});
        const auto uv = call(geometry, "getAttribute", {"uv"});
        for (int i = 0; i < uv.get("count").toNumber(); ++i) {
            const double u = call(uv, "getX", {i}).toNumber() * entry.scaleU;
            const double v = call(uv, "getY", {i}).toNumber() * entry.scaleV;
            call(uv, "setXY", {i, u, v});
        }
        auto mesh = nativeMeshConstructor().construct({geometry, derivatives});
        call(scene, "add", {mesh});
        renderer.render(scene, camera);
        const auto gradientPixels = readTarget(renderer, target);
        const auto gradientLabel = std::string("signed UV derivatives, ") + entry.label;
        for (const auto& [x, y] : samples) check(gradientPixels, x, y, entry.gradient, 1, gradientLabel.c_str());
        mesh.set("material", frame);
        renderer.render(scene, camera);
        const auto pixels = readTarget(renderer, target);
        for (const auto& [x, y] : samples) check(pixels, x, y, entry.color, 1, entry.label);
        check(pixels, 1, 1, {0,0,0}, 0, entry.label);
        call(scene, "remove", {mesh});
        call(geometry, "dispose");
    }
    call(frame, "dispose");
    call(derivatives, "dispose");
    renderer.setRenderTarget(nullptr);
    call(target, "dispose");
}

void run(const std::filesystem::path& checkout, bool validation) {
    const auto fixture = checkout / "examples/materialx/standard_surface_opacity_only_test.mtlx";
    std::ifstream file(fixture, std::ios::binary);
    if (!file) throw std::runtime_error("Could not open the pinned MaterialX fixture: " + fixture.string());
    const std::string fixtureXML{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};

    const auto loader = nativeMaterialXLoaderConstructor().construct();
    const auto basic = parseMaterial(loader, graphXML, "Sum", nativeMeshBasicNodeMaterialConstructor());
    const auto physical = parseMaterial(loader, fixtureXML, "mat_opacity_only_test", nativeMeshPhysicalNodeMaterialConstructor());
    WebGPURenderer renderer(VulkanRendererParameters{extent, extent, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    initialize(renderer);
    if (validation && !renderer.vulkanBackend().getInfo().validationEnabled)
        throw std::runtime_error("Khronos validation was requested but is inactive");
    renderer.setClearColor(JSValue(0), 1);
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {0, 0, 3});
    const auto scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({1.5, 1.5});
    const auto background = draw(renderer, scene, camera);
    auto mesh = nativeMeshConstructor().construct({geometry, basic});
    call(scene, "add", {mesh});
    const auto basicPixels = draw(renderer, scene, camera);
    for (const auto& [x, y] : samples) check(basicPixels, x, y, {64, 128, 191}, 2, "nodegraph channel sum");
    check(basicPixels, 1, 1, pixel(background, 1, 1), 0, "nodegraph exterior");
    checkArchivedTexture(renderer, scene, camera, mesh);
    checkArchivedRasterImages(renderer, scene, camera, mesh);
    call(scene, "remove", {mesh});
    checkDirectionalNormalMap(renderer, scene, camera);
    call(scene, "add", {mesh});

    // Without lighting the surface contributes black, so the two clear colors each
    // expose the 50% background contribution specified by the fixture.
    auto reference = nativeMeshPhysicalNodeMaterialConstructor().construct();
    reference.set("colorNode", tsl("color", {.2, .8, .2}));
    reference.set("roughnessNode", tsl("float", {.2}));
    reference.set("opacityNode", tsl("float", {.5}));
    reference.set("transparent", true);
    for (const int clear : {0xff0000, 0x0000ff}) {
        renderer.setClearColor(JSValue(clear), 1);
        mesh.set("material", physical);
        const auto loadedPixels = draw(renderer, scene, camera);
        mesh.set("material", reference);
        const auto referencePixels = draw(renderer, scene, camera);
        const RGB exterior = clear == 0xff0000 ? RGB{255, 0, 0} : RGB{0, 0, 255};
        const RGB blended = clear == 0xff0000 ? RGB{128, 0, 0} : RGB{0, 0, 128};
        for (const auto& [x, y] : samples) {
            check(loadedPixels, x, y, blended, 2, "pinned opacity material over background");
            check(loadedPixels, x, y, pixel(referencePixels, x, y), 2, "hand-authored physical material");
        }
        check(loadedPixels, 1, 1, exterior, 0, "physical material exterior");
    }
    // Captured from the pinned WebGPURenderer using materialx-ambient-pixels.html.
    // Changing the same light between frames also checks its uniform updates.
    const auto target = nativeRenderTargetConstructor().construct({extent, extent});
    renderer.setRenderTarget(target);
    renderer.setClearColor(JSValue(0), 1);
    mesh.set("material", physical);
    auto ambient = nativeAmbientLightConstructor().construct();
    call(scene, "add", {ambient});
    struct AmbientCase { double intensity; bool greenOnly; RGB expected; };
    constexpr AmbientCase ambientCases[] = {
        {0, false, {0, 0, 0}}, {std::numbers::pi, false, {25, 98, 25}},
        {std::numbers::pi / 2, false, {12, 49, 12}}, {std::numbers::pi, true, {0, 98, 0}}
    };
    for (const auto& light : ambientCases) {
        ambient.set("intensity", light.intensity);
        const int rb = light.greenOnly ? 0 : 1;
        call(ambient.get("color"), "setRGB", {rb, 1, rb});
        renderer.render(scene, camera);
        const auto pixels = readTarget(renderer, target);
        for (const auto& [x, y] : samples) check(pixels, x, y, light.expected, 1, "MaterialX ambient light");
        check(pixels, 1, 1, {0, 0, 0}, 0, "MaterialX ambient exterior");
    }
    renderer.setRenderTarget(nullptr);
    call(target, "dispose");
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
    std::cout << "MaterialXLoader Vulkan pixels match node colors, archived HDR, PNG and JPEG samples, directional normal maps, opacity and ambient lighting.\n";
}
}

int main(int argc, char** argv) {
    try {
        const bool validation = argc == 3 && std::string_view(argv[2]) == "--validation";
        if (argc != 2 && !validation) throw std::invalid_argument("Expected <pinned-three.js-directory> [--validation]");
        run(argv[1], validation);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
