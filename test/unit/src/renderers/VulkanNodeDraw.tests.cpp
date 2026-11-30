#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "nodes/accessors/Position.h"
#include "nodes/core/UniformNode.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
using RGB = std::array<std::uint8_t, 3>;

constexpr std::uint32_t size = 48;
constexpr RGB red{255, 0, 0};
constexpr RGB green{0, 255, 0};
constexpr RGB blue{0, 0, 255};
constexpr RGB black{0, 0, 0};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

void initialize(WebGPURenderer& renderer) {
    const auto promise = renderer.init();
    auto result = JSValue::object();
    awaitNativePromise(promise, JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("renderer", args.at(0));
            return {};
        }, {result}), JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto state = captures[0];
            state.set("error", args.at(0));
            return {};
        }, {result}));
    drainMicrotasks();
    const auto error = result.get("error");
    if (!error.isUndefined()) {
        throw std::runtime_error("Renderer initialization failed: " +
            (error.isObject() ? error.get("message") : error).toString());
    }
    require(result.get("renderer").strictEquals(renderer.object()), "init() did not resolve to the renderer");
}

JSValue quad(const JSValue& geometry, const JSValue& fragment, double x, double z, int renderOrder) {
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", fragment);
    auto mesh = nativeMeshConstructor().construct({geometry, material});
    call(mesh.get("position"), "set", {x, 0, z});
    mesh.set("renderOrder", renderOrder);
    return mesh;
}

void expectPixel(const std::vector<std::uint8_t>& pixels, std::uint32_t x, RGB expected, const char* sample) {
    require(pixels.size() == size * size * 4, "Unexpected readback extent");
    const auto offset = (size / 2 * size + x) * 4;
    const RGB actual{pixels[offset], pixels[offset + 1], pixels[offset + 2]};
    const auto colorString = [](RGB color) {
        return std::to_string(color[0]) + ", " + std::to_string(color[1]) + ", " + std::to_string(color[2]);
    };
    if (actual != expected) {
        throw std::runtime_error(std::string(sample) + " expected RGB " + colorString(expected) +
                                 ", got " + colorString(actual));
    }
}

void runPositionNode(WebGPURenderer& renderer, const JSValue& camera) {
    const auto scene = nativeSceneConstructor().construct();
    const auto tsl = nativeTSLBase();
    const auto geometry = nativePlaneGeometryConstructor().construct({.4, .8});
    const auto fragment = tsl.get("vec4").call({}, {0, 0, 1, 1});
    const auto mesh = quad(geometry, fragment, .1, 0, 0);
    auto translation = nativeUniformFactory().call({}, {-.45, "float"});
    const auto offset = tsl.get("vec3").call({}, {translation, 0, 0});
    auto material = mesh.get("material");
    material.set("positionNode", call(nativePositionBinding("positionLocal"), "add", {offset}));
    call(scene, "add", {mesh});

    renderer.render(scene, camera);
    auto pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, blue, "positionNode shifted the mesh left");
    expectPixel(pixels, 24, black, "Original mesh center after the left shift");
    expectPixel(pixels, 34, black, "Right sample before the uniform changed");

    translation.set("value", .45);
    renderer.render(scene, camera);
    pixels = renderer.vulkanBackend().readPixels();
    expectPixel(pixels, 12, black, "Left sample after the uniform changed");
    expectPixel(pixels, 34, blue, "positionNode used the updated uniform");
}

void run(bool validation) {
    WebGPURenderer renderer(VulkanRendererParameters{size, size, validation});
    initialize(renderer);
    auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    const auto scene = nativeSceneConstructor().construct();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    call(camera.get("position"), "set", {.1, 0, 3});

    const auto geometry = nativePlaneGeometryConstructor().construct({.9, .8});
    const auto vec4 = nativeTSLBase().get("vec4");
    const auto first = quad(geometry, vec4.call({}, {1, 0, 0, 1}), -.35, .4, 0);
    const auto second = quad(geometry, vec4.call({}, {0, 1, 0, 1}), 0, -.4, 1);
    call(scene, "add", {first, second});

    renderer.render(scene, camera);
    auto pixels = backend.readPixels();
    expectPixel(pixels, 7, red, "First mesh only");
    expectPixel(pixels, 20, red, "Overlap with first mesh in front");
    expectPixel(pixels, 30, green, "Second mesh only");
    expectPixel(pixels, 45, black, "Clear color outside both meshes");

    // Draw order stays fixed while the first mesh moves behind the second.
    first.get("position").set("z", -1);
    renderer.render(scene, camera);
    pixels = backend.readPixels();
    expectPixel(pixels, 7, red, "Moved first mesh only");
    expectPixel(pixels, 20, green, "Overlap with second mesh in front");

    runPositionNode(renderer, camera);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Native TSL Vulkan draw scenarios passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Native TSL Vulkan draw failed: " << error.what() << '\n';
        return 1;
    }
}
