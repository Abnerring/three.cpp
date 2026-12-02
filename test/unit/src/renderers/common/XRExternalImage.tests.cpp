#include "cameras/PerspectiveCamera.h"
#include "core/EventDispatcher.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "math/Matrix4.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/common/QuadMesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"
#include "XRHostImages.h"
#include <chrono>
#include <iostream>
#include <string_view>
#include <thread>

namespace {
using Args = std::vector<JSValue>;
using RGB = std::array<unsigned char, 3>;
constexpr RGB blue{0, 0, 255}, black{};
constexpr unsigned char linearQuarter = 64, srgbQuarter = 137;
constexpr auto size = XRHostImages::size;

void require(bool pass, const char* message) {
    if (!pass) throw std::runtime_error(message);
}

JSValue call(const JSValue& self, const char* name, const Args& args = {}) {
    return self.get(name).call(self, args);
}

JSValue settle(const JSValue& promise) {
    auto result = JSValue::object();
    const auto save = +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        auto result = c[0];
        result.set(c[1], args.at(0));
        return {};
    };
    awaitNativePromise(promise, JSValue::function(save, {result, "value"}), JSValue::function(save, {result, "error"}));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (!result.has("error") && !result.has("value") && std::chrono::steady_clock::now() < deadline) {
        if (!drainMicrotasks() && !drainHostTasks()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (result.has("error")) {
        const auto error = result.get("error");
        throw std::runtime_error((error.isObject() ? error.get("message") : error).toString());
    }
    require(result.has("value"), "XR provider did not finish initialization");
    return result.get("value");
}

JSValue returns(const JSValue& value) {
    return JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue { return c[0]; }, {value});
}

JSValue installBinding() {
    auto binding = JSValue::object(), layer = JSValue::object();
    layer.set("textureWidth", size);
    layer.set("textureHeight", size);
    binding.set("getPreferredColorFormat", returns("rgba8unorm"));
    binding.set("createProjectionLayer", returns(layer));
    binding.set("getViewSubImage", JSValue::function(+[](const JSValue& binding, const Args& args, const Args&) -> JSValue {
        const auto view = args.at(1);
        auto subImage = JSValue::object();
        subImage.set("colorTexture", binding.get("image"));
        subImage.set("viewport", view.get("viewport"));
        subImage.set("getViewDescriptor", returns(view.get("descriptor")));
        return subImage;
    }));
    nativeGlobalObject().set("XRGPUBinding", JSValue::constructor(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        auto binding = c[0];
        binding.set("device", args.at(1));
        return binding;
    }, {binding}, "XRGPUBinding", 2));
    return binding;
}

JSValue makeSession() {
    auto session = EventDispatcher::runtimeConstructor().construct(), features = JSValue::array();
    call(features, "push", {"webgpu"});
    session.set("enabledFeatures", features);
    session.set("requestReferenceSpace", returns(JSValue::object()));
    session.set("updateRenderState", returns({}));
    session.set("requestAnimationFrame", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        auto session = receiver;
        session.set("callback", args.at(0));
        return 1;
    }));
    session.set("cancelAnimationFrame", JSValue::function(+[](const JSValue& receiver, const Args&, const Args&) -> JSValue {
        auto session = receiver;
        session.set("callback", nullptr);
        return {};
    }));
    return session;
}

JSValue makeFrame(const JSValue& projection, unsigned leftLayer) {
    auto matrix = nativeMatrix4Constructor().construct();
    call(matrix, "makeTranslation", {0, 0, 1});
    auto transform = JSValue::object(), viewport = JSValue::object(), views = JSValue::array();
    transform.set("matrix", call(matrix, "toArray"));
    viewport.set("x", 0);
    viewport.set("y", 0);
    viewport.set("width", size);
    viewport.set("height", size);
    for (const auto layer : {leftLayer, 1u - leftLayer}) {
        auto view = JSValue::object(), descriptor = JSValue::object();
        descriptor.set("dimension", "2d");
        descriptor.set("baseArrayLayer", layer);
        descriptor.set("arrayLayerCount", 1);
        view.set("transform", transform);
        view.set("projectionMatrix", projection);
        view.set("viewport", viewport);
        view.set("descriptor", descriptor);
        call(views, "push", {view});
    }
    auto pose = JSValue::object(), frame = JSValue::object();
    pose.set("views", views);
    frame.set("getViewerPose", returns(pose));
    return frame;
}

void pixel(const XRHostImages::Bytes& bytes, unsigned layer, unsigned x, unsigned y, RGB expected, const char* stage) {
    const auto offset = 4 * ((layer * size + y) * size + x);
    const RGB actual{bytes[offset], bytes[offset + 1], bytes[offset + 2]};
    if (actual != expected) throw std::runtime_error(std::string(stage) + ", layer " + std::to_string(layer) +
        " at (" + std::to_string(x) + "," + std::to_string(y) + ") read RGB " +
        std::to_string(actual[0]) + "," + std::to_string(actual[1]) + "," + std::to_string(actual[2]));
}

void stereo(const XRHostImages::Bytes& bytes, unsigned leftLayer, const char* stage, unsigned char level = linearQuarter) {
    pixel(bytes, leftLayer, size / 2, size / 2, {level, 0, 0}, stage);
    pixel(bytes, 1 - leftLayer, size / 2, size / 2, {0, level, 0}, stage);
    for (unsigned layer = 0; layer < 2; ++layer) pixel(bytes, layer, 1, 1, black, stage);
}

void run(bool validation) {
    auto binding = installBinding();
    VulkanRenderer vulkan(VulkanRendererParameters{size, size, validation});
    const auto device = vulkan.getDeviceObject();
    {
        XRHostImages host(VulkanRenderer::deviceHandles(device));
        const auto a = wrapVulkanXRImage(device, host.description(0)), b = wrapVulkanXRImage(device, host.description(1));
        for (auto i : {0u, 1u}) pixel(host.read(i), 1, size / 2, size / 2, blue, "new host image");
        WebGPURenderer renderer(vulkan);
        auto scene = nativeSceneConstructor().construct(), plane = nativePlaneGeometryConstructor().construct({0.75, 0.75});
        for (unsigned i = 0; i < 2; ++i) {
            auto material = nativeMeshBasicNodeMaterialConstructor().construct();
            material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {i == 0 ? 0.25 : 0, i == 1 ? 0.25 : 0, 0, 1}));
            auto mesh = nativeMeshConstructor().construct({plane, material});
            call(mesh.get("layers"), "set", {i + 1});
            call(scene, "add", {mesh});
        }
        auto runtime = renderer.object();
        auto camera = nativePerspectiveCameraConstructor().construct({90, 1, 0.1, 10});
        camera.set("coordinateSystem", WebGPUCoordinateSystem);
        call(camera, "updateProjectionMatrix");
        const auto projection = call(camera.get("projectionMatrix"), "toArray");
        runtime.set("outputColorSpace", LinearSRGBColorSpace);
        renderer.xr.set("enabled", true);
        settle(renderer.setAnimationLoop(JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            if (!args.at(1).isUndefined()) call(c[0], "render", {c[1], c[2]});
            return {};
        }, {runtime, scene, camera})));
        auto session = makeSession();
        settle(call(renderer.xr, "setSession", {session}));
        require(binding.get("device").strictEquals(device), "Session bound a different device");
        auto frame = [&](double time, const JSValue& image, unsigned leftLayer) {
            binding.set("image", image);
            call(session, "callback", {time, makeFrame(projection, leftLayer)});
            require(call(renderer.xr, "getFrame").isNull(), "XR frame failed to finish");
        };
        frame(10, a, 0);
        const auto first = host.read(0);
        stereo(first, 0, "first acquired image");
        pixel(host.read(1), 0, size / 2, size / 2, blue, "unacquired second image");
        frame(20, b, 1);
        const auto second = host.read(1);
        stereo(second, 1, "new image with reversed descriptor layers");
        require(host.read(0) == first, "Replacement frame overwrote the previous swapchain image");
        frame(30, b, 0);
        stereo(host.read(1), 0, "same image with changed descriptors");
        frame(40, a, 1);
        stereo(host.read(0), 1, "reacquired first image");
        runtime.set("outputColorSpace", SRGBColorSpace);
        frame(50, b, 1);
        // The pinned renderer skips camera coordinate-system updates while presenting.
        // Its shared output camera still maps the quad to z=-1 until an ordinary frame.
        const auto quadCamera = nativeQuadMeshConstructor().construct().get("camera");
        require(quadCamera.get("coordinateSystem").strictEquals(WebGLCoordinateSystem), "Cold XR changed output camera coordinates");
        const auto cold = host.read(1);
        for (unsigned layer = 0; layer < 2; ++layer) pixel(cold, layer, size / 2, size / 2, black, "cold sRGB fullscreen output");
        auto end = JSValue::object();
        end.set("type", "end");
        call(session, "dispatchEvent", {end});
        renderer.render(scene, camera);
        require(quadCamera.get("coordinateSystem").strictEquals(WebGPUCoordinateSystem), "Ordinary frame did not update the output camera");
        session = makeSession();
        settle(call(renderer.xr, "setSession", {session}));
        frame(60, b, 1);
        // Fullscreen output selects the active face in eye order, even though
        // direct drawing uses the provider's reversed ArrayCamera view descriptors.
        stereo(host.read(1), 0, "sRGB fullscreen output to active faces", srgbQuarter);
        runtime.set("outputColorSpace", LinearSRGBColorSpace);
        runtime.set("_samples", 4);
        frame(70, a, 1);
        require(renderer.xr.get("_xrRenderTarget").get("samples").strictEquals(4), "Direct XR target did not select four samples");
        const auto resolved = host.read(0);
        stereo(resolved, 1, "four-sample resolve to reversed host layers");
        for (unsigned layer = 0; layer < 2; ++layer) {
            const unsigned channel = 1 - layer;
            bool partiallyCovered = false;
            for (unsigned i = 0; i < size * size; ++i) {
                const auto value = resolved[4 * (layer * size * size + i) + channel];
                if (value > 0 && value < linearQuarter) partiallyCovered = true;
            }
            require(partiallyCovered, "Missing multisampled edge coverage on a resolved host layer");
        }
        frame(80, b, 0);
        stereo(host.read(1), 0, "four-sample resolve after acquiring the next image");
        require(host.read(0) == resolved, "Resolving the next frame changed the released host image");
        call(session, "dispatchEvent", {end});
        require(call(renderer.xr, "getSession").isNull(), "Session failed to release its output");
        settle(renderer.dispose());
        stereo(host.read(0), 1, "first image after session and renderer disposal");
        stereo(host.read(1), 0, "second image after session and renderer disposal");
    }
    require(!validation || vulkan.getInfo().validationEnabled, "Validation layer unavailable");
    for (const auto& message : vulkan.getValidationMessages()) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Direct, sRGB, and four-sample XR frames wrote the expected eyes into the host's two Vulkan images.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
