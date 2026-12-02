#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "loaders/materialx/MaterialXHextile.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "nodes/accessors/UV.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace {
using Args = std::vector<JSValue>;
constexpr unsigned extent = 32;
constexpr std::array<std::pair<int, int>, 5> samples{{{20, 29}, {25, 26}, {11, 18}, {11, 23}, {15, 14}}};

// RGB8 expected values evaluated from the pinned three.js graph (11738a9d).
// At pixel (x,y) the plane's centered UV is ((x+.5)/32-.5, .5-(y+.5)/32).
// The source derivatives are (1/32,0) and (0,-1/32) before each tile transform.
// The first three samples have three nonzero blend weights and span both triangle orientations.
struct Output {
    const char* name;
    int tile;
    int rgb[samples.size()][3];
};
constexpr Output expected[] = {
    {"weights", -1, {{91,80,84}, {95,80,80}, {91,80,84}, {11,239,5}, {10,207,38}}},
    {"blend",   -1, {{82,87,85}, {91,88,76}, {82,87,85}, {0,255,0}, {0,255,0}}},
    {"coords",   0, {{125,61,0}, {104,90,0}, {68,92,0}, {55,79,0}, {73,83,0}}},
    {"coords",   1, {{109,62,0}, {121,76,0}, {91,88,0}, {84,77,0}, {89,92,0}}},
    {"coords",   2, {{111,75,0}, {124,67,0}, {84,94,0}, {81,87,0}, {99,100,0}}},
    {"ddx",      0, {{189,118,0}, {144,108,0}, {170,86,0}, {170,86,0}, {193,97,0}}},
    {"ddx",      1, {{168,118,0}, {155,116,0}, {162,104,0}, {162,104,0}, {170,86,0}}},
    {"ddx",      2, {{155,116,0}, {168,118,0}, {152,116,0}, {152,116,0}, {158,120,0}}},
    {"ddy",      0, {{118,66,0}, {108,111,0}, {86,85,0}, {86,85,0}, {97,62,0}}},
    {"ddy",      1, {{118,87,0}, {116,100,0}, {104,93,0}, {104,93,0}, {86,85,0}}},
    {"ddy",      2, {{116,100,0}, {118,87,0}, {116,103,0}, {116,103,0}, {120,97,0}}},
};

JSValue tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}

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

int checkPixels(const Output& output, const std::vector<std::uint8_t>& pixels) {
    if (pixels.size() != extent * extent * 4) throw std::runtime_error("Unexpected readback extent");
    int maxError = 0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto [x, y] = samples[i];
        const auto offset = 4 * (extent * y + x);
        for (int channel = 0; channel < 3; ++channel) {
            const int actual = pixels[offset + channel], reference = output.rgb[i][channel];
            const int error = std::abs(actual - reference);
            maxError = std::max(maxError, error);
            if (error > 2) {
                throw std::runtime_error(std::string(output.name) + "[" + std::to_string(output.tile) +
                    "] pixel (" + std::to_string(x) + "," + std::to_string(y) + "), channel " +
                    std::to_string(channel) + ": expected " + std::to_string(reference) + ", got " + std::to_string(actual));
            }
        }
        if (output.tile < 0 && std::abs(pixels[offset] + pixels[offset + 1] + pixels[offset + 2] - 255) > 1)
            throw std::runtime_error(std::string(output.name) + ": RGB8 weights do not sum to one");
    }
    return maxError;
}

void run(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{extent, extent, validation});
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    initialize(renderer);
    if (validation && !renderer.vulkanBackend().getInfo().validationEnabled)
        throw std::runtime_error("Khronos validation layer was requested but is inactive");

    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").get("set").call(camera.get("position"), {0, 0, 3});
    const auto scene = nativeSceneConstructor().construct();
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({2, 2});
    scene.get("add").call(scene, {nativeMeshConstructor().construct({geometry, material})});

    const auto uv = nativeUVBinding("uv").call({});
    const auto coord = tsl("sub", {uv, tsl("vec2", {.5, .5})});
    const auto tiles = MaterialXHextile::mxHextileCoord(coord, .67, tsl("vec2", {-53, 17}),
        .81, tsl("vec2", {.19, 1.51}), .42, tsl("vec2", {-.71, .22}));
    const auto blend = MaterialXHextile::mxHextileComputeBlendWeights(
        tsl("vec3", {.22, .67, .41}), tiles.get("weights"), .81);

    int maxError = 0;
    for (const auto& output : expected) {
        const std::string_view name = output.name;
        auto field = name == "blend" ? blend : tiles.get(output.name);
        JSValue color;
        if (output.tile < 0) {
            color = tsl("vec4", {field, 1});
        } else {
            // Encode signed coordinates and derivatives into an unsigned target.
            const double gain = name == "coords" ? .25 : 4;
            color = tsl("vec4", {tsl("add", {.5, tsl("mul", {gain, field.get(output.tile)})}), 0, 1});
        }
        material.set("fragmentNode", color);
        material.set("needsUpdate", true);
        renderer.render(scene, camera);
        maxError = std::max(maxError, checkPixels(output, renderer.vulkanBackend().readPixels()));
    }
    for (const auto& message : renderer.vulkanBackend().getValidationMessages())
        throw std::runtime_error(message);
    std::cout << "MaterialXHextile passed 165 channel comparisons, maximum RGB8 error " << maxError << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        const bool validation = argc == 2 && std::string_view(argv[1]) == "--validation";
        if (argc != 1 && !validation) throw std::invalid_argument("Expected no arguments or --validation");
        run(validation);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
