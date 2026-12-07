#include "cameras/PerspectiveCamera.h"
#include "core/JSPromise.h"
#include "core/JSMap.h"
#include "geometries/PlaneGeometry.h"
#include "lighting/DynamicLighting.h"
#include "lights/AmbientLight.h"
#include "lights/DirectionalLight.h"
#include "lights/HemisphereLight.h"
#include "lights/PointLight.h"
#include "lights/SpotLight.h"
#include "materials/nodes/MeshLambertNodeMaterial.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <string_view>

namespace {
using namespace UtilityNodeRuntime;
using RGB = std::array<int, 3>;

void run(bool validation) {
    constexpr unsigned size = 49; // The center pixel looks exactly down the view axis.
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    auto result = JSValue::object();
    const auto settle = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto result = captures[0];
            result.set(captures[1], arg(args, 0));
            return {};
        }, {result, key});
    };
    awaitNativePromise(renderer.init(), settle("renderer"), settle("error"));
    drainMicrotasks();
    if (result.hasOwn("error")) throw std::runtime_error(result.get("error").toString());
    if (!result.get("renderer").sameValue(renderer.object())) throw std::runtime_error("Renderer initialization failed");
    if (validation && !renderer.vulkanBackend().getInfo().validationEnabled) throw std::runtime_error("Validation unavailable");
    renderer.setSize(size, size);
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);
    renderer.vulkanBackend().srgbOutput = false;

    auto options = JSValue::object();
    options.set("maxPointLights", 2);
    DynamicLighting lighting(options);
    renderer.lighting = lighting;
    auto scene = nativeSceneConstructor().construct();
    const auto camera = nativePerspectiveCameraConstructor().construct({70, 1, .1, 10});
    const auto material = nativeMeshLambertNodeMaterialConstructor().construct();
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({4, 4}), material});
    auto builds = JSValue::array();
    renderer.object().get("debug").set("onNodeBuilderCreated", JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            if (arg(args, 1).sameValue(captures[0])) {
                auto builds = captures[1];
                builds.set(builds.length(), true);
            }
            return {};
        }, {mesh, builds}));
    invoke(mesh.get("position"), "set")({0, 0, -2});
    invoke(scene, "add")({mesh});
    const auto node = lighting.getNode(scene);
    const auto sample = [&](RGB expected, const char* label) {
        renderer.render(scene, camera);
        const auto bytes = renderer.vulkanBackend().readPixels();
        for (unsigned c = 0; c < 3; ++c) {
            const auto actual = bytes.at(4 * ((size / 2) * size + size / 2) + c);
            if (std::abs(actual - expected[c]) > 1) throw std::runtime_error(std::string(label) + " channel " +
                std::to_string(c) + " expected " + std::to_string(expected[c]) + ", got " + std::to_string(actual));
        }
    };
    constexpr auto intensity = std::numbers::pi / 4;
    const auto point = [&](int hex) {
        auto light = nativePointLightConstructor().construct({hex, intensity, 0, 0});
        invoke(light.get("position"), "set")({0, 0, -1});
        return light;
    };
    const auto red = point(0xff0000), green = point(0x00ff00);
    invoke(scene, "add")({red});
    sample({64, 0, 0}, "First batched point light");
    const auto cacheKey = invoke(node, "customCacheKey")();
    const JSMap batches(node.get("_dataNodes"));
    const auto pointBatch = batches.get("PointLight");
    invoke(scene, "add")({green});
    sample({64, 64, 0}, "Two batched point lights");
    invoke(red.get("color"), "setHex")({0x0000ff});
    sample({0, 64, 64}, "Recolored point light in the existing batch");
    invoke(scene, "remove")({red, green});
    sample({0, 0, 0}, "Empty but retained point batch");
    if (builds.length() != 1)
        throw std::runtime_error("Expected one mesh shader build over four point-light frames, got " +
            std::to_string(builds.length()));
    if (!pointBatch.sameValue(batches.get("PointLight")) || !cacheKey.sameValue(invoke(node, "customCacheKey")()))
        throw std::runtime_error("Changing the point light count must retain the batch and shader cache key");

    const auto addedType = nativeAmbientLightConstructor().construct({0xff0000, intensity});
    invoke(scene, "add")({addedType});
    sample({64, 0, 0}, "First ambient light after the point batch");
    if (builds.length() != 2) throw std::runtime_error("A new light type must build a second mesh shader");
    invoke(addedType.get("color"), "setHex")({0x0000ff});
    sample({0, 0, 64}, "Updated ambient uniform");
    if (builds.length() != 2) throw std::runtime_error("Updating the ambient color rebuilt the shader");
    invoke(material, "dispose")();
    sample({0, 0, 64}, "First draw after material disposal");
    if (builds.length() != 3) throw std::runtime_error("Disposing the material must evict the mesh shader");

    const auto geometry = mesh.get("geometry");
    const auto initialPosition = invoke(geometry, "getAttribute")({"position"});
    const auto shifted = nativePlaneGeometryConstructor().construct({4, 4});
    invoke(shifted, "translate")({8, 0, 0});
    invoke(geometry, "setAttribute")({"position", invoke(shifted, "getAttribute")({"position"})});
    sample({0, 0, 0}, "Replacement vertex buffer moves the plane away from the sample");
    invoke(geometry, "setAttribute")({"position", initialPosition});
    sample({0, 0, 64}, "Restored vertex buffer");
    if (builds.length() != 3) throw std::runtime_error("Replacing a vertex buffer of the same layout rebuilt the shader");

    // Use a fresh scene so the mixed-light shader fits the reference device's uniform buffer limit.
    scene = nativeSceneConstructor().construct();
    invoke(scene, "add")({mesh});
    const auto ambient = nativeAmbientLightConstructor().construct({0x0000ff, intensity});
    const auto directional = nativeDirectionalLightConstructor().construct({0xff0000, intensity});
    invoke(directional.get("position"), "set")({0, 0, 1});
    invoke(scene, "add")({ambient, directional});
    sample({64, 0, 64}, "Ambient and directional batches");
    const auto hemi = nativeHemisphereLightConstructor().construct({0x00ff00, 0x000000, intensity});
    invoke(hemi.get("position"), "set")({0, 0, 1});
    invoke(scene, "add")({hemi});
    sample({64, 64, 64}, "Hemisphere batch");
    const auto spot = nativeSpotLightConstructor().construct({0x0000ff, intensity, 0, std::numbers::pi / 4, .25, 0});
    invoke(spot.get("position"), "set")({0, 0, 1});
    invoke(scene, "add")({spot});
    sample({64, 64, 128}, "Spot batch");
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Dynamic lighting batches and Vulkan pixels passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
