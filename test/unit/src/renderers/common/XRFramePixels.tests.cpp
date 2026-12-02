#include "cameras/PerspectiveCamera.h"
#include "constants.h"
#include "core/EventDispatcher.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "math/Matrix4.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace {
using Args = std::vector<JSValue>;
using RGB = std::array<unsigned, 3>;
constexpr unsigned width = 64, height = 24;
constexpr RGB red{255, 0, 0}, green{0, 255, 0}, black{0, 0, 0};

JSValue call(const JSValue& owner, const char* method, const Args& args = {}) {
    return owner.get(method).call(owner, args);
}

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

JSValue awaitResult(const JSValue& promise) {
    auto result = JSValue::object();
    auto settle = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            auto result = c[0];
            result.set(c[1], args.at(0));
            return {};
        }, {result, key});
    };
    awaitNativePromise(promise, settle("value"), settle("error"));
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (!result.has("value") && !result.has("error")) {
        check(std::chrono::steady_clock::now() < deadline, "XR GPU operation timed out");
        if (!drainMicrotasks() && !drainHostTasks()) std::this_thread::sleep_for(1ms);
    }
    if (result.has("error")) {
        const auto reason = result.get("error");
        throw std::runtime_error((reason.isObject() ? reason.get("message") : reason).toString());
    }
    return result.get("value");
}

JSValue makeView(const JSValue& projection, unsigned viewportX, double eyeX) {
    auto view = JSValue::object(), viewport = JSValue::object(), transform = JSValue::object();
    auto matrix = nativeMatrix4Constructor().construct();
    call(matrix, "makeTranslation", {eyeX, 0, 1});
    transform.set("matrix", call(matrix, "toArray"));
    viewport.set("x", viewportX);
    viewport.set("y", 2);
    viewport.set("width", 20);
    viewport.set("height", 20);
    view.set("viewport", viewport);
    view.set("transform", transform);
    view.set("projectionMatrix", projection);
    return view;
}

void expectPixel(const JSValue& row, unsigned x, RGB expected, const char* sample) {
    RGB actual{};
    for (unsigned i = 0; i < actual.size(); ++i)
        actual[i] = static_cast<unsigned>(row.get(JSValue(4 * x + i)).number());
    if (actual != expected)
        throw std::runtime_error(std::string(sample) + " at x=" + std::to_string(x) + " read RGB " +
            std::to_string(actual[0]) + "," + std::to_string(actual[1]) + "," + std::to_string(actual[2]));
}

JSValue sessionProvider(const JSValue& space, bool webgpu) {
    auto session = EventDispatcher::runtimeConstructor().construct();
    auto features = JSValue::array();
    if (webgpu) call(features, "push", {"webgpu"});
    session.set("enabledFeatures", features);
    session.set("updateRenderState", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; }));
    session.set("requestReferenceSpace", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        check(args.at(0).strictEquals("local-floor"), "Unexpected XR reference space type");
        return resolveNativePromise(c[0]);
    }, {space}));
    session.set("requestAnimationFrame", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        auto session = receiver;
        session.set("callback", args.at(0));
        const auto previous = session.get("request");
        const auto next = previous.isUndefined() ? 1 : previous.toNumber() + 1;
        session.set("request", next);
        return next;
    }));
    session.set("cancelAnimationFrame", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        auto session = receiver;
        check(args.at(0).strictEquals(session.get("request")), "Stopped a different XR frame request");
        session.set("callback", nullptr);
        return {};
    }));
    return session;
}

void endSession(const JSValue& session) {
    auto event = JSValue::object();
    event.set("type", "end");
    call(session, "dispatchEvent", {event});
    check(session.get("callback").isNull(), "XR frame request survived session end");
}

void run(bool validation) {
    auto global = nativeGlobalObject();
    auto layer = JSValue::object(), binding = JSValue::object();
    layer.set("framebuffer", nullptr);
    layer.set("framebufferWidth", width);
    layer.set("framebufferHeight", height);
    layer.set("textureWidth", width);
    layer.set("textureHeight", height);
    layer.set("getViewport", JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
        return args.at(0).get("viewport");
    }));
    global.set("XRWebGLLayer", JSValue::constructor(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        return c[0];
    }, {layer}, "XRWebGLLayer", 3));
    binding.set("getPreferredColorFormat", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return "rgba8unorm"; }));
    binding.set("createProjectionLayer", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        check(args.at(0).get("colorFormat").strictEquals("rgba8unorm"), "Missing preferred projection format");
        return c[0];
    }, {layer}));
    global.set("XRGPUBinding", JSValue::constructor(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        auto binding = c[0];
        binding.set("device", args.at(1));
        return binding;
    }, {binding}, "XRGPUBinding", 2));
    VulkanRenderer backend(VulkanRendererParameters{width, height, validation});
    WebGPURenderer renderer(backend);
    awaitResult(renderer.init());
    auto runtime = renderer.object(), xr = runtime.get("xr");
    const auto animation = runtime.get("_animation"), oldContext = call(animation, "getContext");
    runtime.set("outputColorSpace", LinearSRGBColorSpace);
    auto scene = nativeSceneConstructor().construct();
    const auto plane = nativePlaneGeometryConstructor().construct({0.5, 0.5});
    for (unsigned eye = 0; eye < 2; ++eye) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {eye == 0 ? 1 : 0, eye == 1 ? 1 : 0, 0, 1}));
        const auto mesh = nativeMeshConstructor().construct({plane, material});
        call(mesh.get("layers"), "set", {eye + 1});
        call(scene, "add", {mesh});
    }
    auto userCamera = nativePerspectiveCameraConstructor().construct({90, 1, 0.1, 10});
    userCamera.set("coordinateSystem", WebGPUCoordinateSystem);
    call(userCamera, "updateProjectionMatrix");
    const auto projection = call(userCamera.get("projectionMatrix"), "toArray");
    const auto space = JSValue::object();
    auto session = sessionProvider(space, false), switches = JSValue::object();
    // Supply the legacy XR layer interface for these side-by-side pixel draws.
    auto backendObject = runtime.get("backend");
    check(backendObject.get("isWebGPUBackend").strictEquals(true), "Modern renderer did not select WebGPU session behavior");
    backendObject.set("isWebGPUBackend", false);
    backendObject.set("makeXRCompatible", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return resolveNativePromise(); }));
    xr.set("enabled", true);
    const auto callback = JSValue::function(+[](const JSValue& manager, const Args& args, const Args& c) -> JSValue {
        if (args.at(1).isUndefined()) {
            auto state = c[3];
            state.set("restored", true);
            return {};
        }
        check(call(manager, "getFrame").strictEquals(args.at(1)), "Frame must be current during the render callback");
        check(call(c[0], "getOutputRenderTarget").strictEquals(c[3].get("target")), "XR frame must select the local output image");
        call(c[0], "render", {c[1], c[2]});
        return {};
    }, {runtime, scene, userCamera, switches});
    awaitResult(renderer.setAnimationLoop(callback));
    awaitResult(call(xr, "setSession", {session}));
    const auto target = xr.get("_xrRenderTarget");
    switches.set("target", target);
    switches.set("restored", false);
    check(call(xr, "getSession").strictEquals(session) && call(animation, "getContext").strictEquals(session), "Session did not take over the frame loop");

    auto renderFrame = [&](double time, unsigned leftX, unsigned rightX, double rightEyeX) {
        auto views = JSValue::array(), pose = JSValue::object(), frame = JSValue::object();
        call(views, "push", {makeView(projection, leftX, 0), makeView(projection, rightX, rightEyeX)});
        pose.set("views", views);
        frame.set("getViewerPose", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            check(args.at(0).strictEquals(c[0]), "Frame received a different reference space");
            return c[1];
        }, {space, pose}));
        call(session, "callback", {time, frame});
        check(call(xr, "getFrame").isNull(), "XR frame must be cleared after rendering");
        const auto row = awaitResult(renderer.readRenderTargetPixelsAsync(target, 0, height / 2, width, 1));
        check(row.get("length").strictEquals(width * 4), "Unexpected readback width");
        expectPixel(row, 31, black, "Gap between viewports");
        return row;
    };

    const auto first = renderFrame(10, 2, 38, 0);
    expectPixel(first, 12, red, "Left-eye layer");
    expectPixel(first, 48, green, "Right-eye layer");
    const auto swapped = renderFrame(20, 38, 2, 0);
    expectPixel(swapped, 12, green, "Right eye after viewport swap");
    expectPixel(swapped, 48, red, "Left eye after viewport swap");
    const auto shifted = renderFrame(30, 38, 2, 0.5);
    expectPixel(shifted, 7, green, "Right eye after pose translation");
    expectPixel(shifted, 12, black, "Previous right-eye location");
    expectPixel(shifted, 48, red, "Stationary left eye");

    check(!validation || renderer.vulkanBackend().getInfo().validationEnabled, "Vulkan validation was requested but unavailable");
    endSession(session);
    check(xr.get("isPresenting").strictEquals(false) && call(xr, "getSession").isNull(), "Session did not end");
    check(switches.get("restored").toBoolean() && renderer.getAnimationLoop().strictEquals(callback) &&
          call(animation, "getContext").strictEquals(oldContext), "Session did not resume the original callback and frame source");
    check(renderer.getOutputRenderTarget().isNull(), "Session left the XR target bound");
    call(target, "dispose");

    backendObject.set("isWebGPUBackend", true);
    auto gpuSession = sessionProvider(space, true);
    awaitResult(renderer.setAnimationLoop(nullptr));
    awaitResult(call(xr, "setSession", {gpuSession}));
    const auto device = backendObject.get("device"), gpuTarget = xr.get("_xrRenderTarget");
    check(device.isObject() && binding.get("device").strictEquals(device), "XR binding did not receive the initialized Vulkan device");
    check(call(xr, "getBaseLayer").strictEquals(layer) && gpuTarget.get("depth").strictEquals(2) &&
          gpuTarget.get("texture").get("isArrayTexture").toBoolean(), "GPU projection layer did not create its stereo target");
    endSession(gpuSession);
    check(call(animation, "getContext").strictEquals(oldContext) && xr.get("_xrRenderTarget").isNull(),
          "GPU session did not restore the frame source and release its target");
    awaitResult(renderer.dispose());
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "XR stereo pixels followed viewports and eye poses across three frames.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
