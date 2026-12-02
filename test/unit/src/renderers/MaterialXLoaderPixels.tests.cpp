#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "loaders/MaterialXLoader.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "materials/nodes/MeshPhysicalNodeMaterial.h"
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

void initialize(WebGPURenderer& renderer) {
    auto state = JSValue::object();
    const auto settle = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto result = captures[0];
            result.set(captures[1], args.at(0));
            return {};
        }, {state, key});
    };
    awaitNativePromise(renderer.init(), settle("renderer"), settle("error"));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!state.has("renderer") && !state.has("error")) {
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Timed out initializing the renderer");
        if (drainMicrotasks() || drainHostTasks()) continue;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (state.has("error")) throw std::runtime_error("Renderer initialization failed: " + state.get("error").toString());
    if (!state.get("renderer").strictEquals(renderer.object())) throw std::runtime_error("Unexpected renderer");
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
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
    std::cout << "MaterialXLoader Vulkan pixels match the nodegraph sum and the pinned opacity material.\n";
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
