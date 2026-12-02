#include "renderers/vulkan/OpenXRProjection.h"
#include "core/RenderTarget.h"
#include "renderers/vulkan/VulkanNodeRender.h"
#ifdef THREECPP_HAS_NATIVE_TINT
#include "cameras/PerspectiveCamera.h"
#include "core/JSPromise.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/vulkan/OpenXRRendererSession.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"
#include <chrono>
#include <cmath>
#include <thread>
#endif
#include "XRHostImages.h"
#ifndef XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#endif
#include <openxr/openxr_platform.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

template <typename H>
H handle(std::uintptr_t value) {
    if constexpr (std::is_pointer_v<H>) return reinterpret_cast<H>(value);
    else return static_cast<H>(value);
}

const auto instance = handle<XrInstance>(11);
const auto session = handle<XrSession>(12);
const auto space = handle<XrSpace>(13);
const auto chain = handle<XrSwapchain>(14);
constexpr XrTime predictedTime = 718273645;
constexpr XrDuration period = 11000000;
constexpr unsigned width = XRHostImages::size, height = XRHostImages::size;

struct Runtime {
    enum class Image { available, acquired, writable };
    Image image = Image::available;
    std::vector<std::string> calls;
    unsigned index = 1;
    std::array<VkImage, 2> images;
    unsigned timeouts = 0;
    unsigned submittedLayers = 0;
    bool visible = true;
    bool validPose = true;
    bool begun = false;
    XrResult acquireResult = XR_SUCCESS;
    XrResult releaseResult = XR_SUCCESS;
    XrResult beginResult = XR_SUCCESS;
    XrResult endResult = XR_SUCCESS;
#ifdef THREECPP_HAS_NATIVE_TINT
    std::function<void()> destroyAdapter;
#endif
    std::vector<XrDuration> waitTimeouts;
    std::vector<XrCompositionLayerProjectionView> submitted;
};
thread_local Runtime* runtime;

XrView locatedView(unsigned eye) {
    XrView view{XR_TYPE_VIEW};
    view.pose.orientation = {0, 0, eye ? -0.6f : 0.6f, 0.8f};
    view.pose.position = {eye ? 0.037f : -0.031f, 1.61f, -0.2f};
    view.fov = {eye ? -0.75f : -0.89f, eye ? 0.88f : 0.78f, 0.79f, -0.72f};
    return view;
}

XRAPI_ATTR XrResult XRAPI_CALL enumerateImages(XrSwapchain target, uint32_t capacity, uint32_t* count,
                                              XrSwapchainImageBaseHeader* output) {
    require(target == chain, "Wrong swapchain enumerated");
    const auto& images = runtime->images;
    *count = static_cast<uint32_t>(images.size());
    if (capacity == 0) return XR_SUCCESS;
    if (capacity < images.size()) return XR_ERROR_SIZE_INSUFFICIENT;
    auto* native = reinterpret_cast<XrSwapchainImageVulkanKHR*>(output);
    for (unsigned i = 0; i < images.size(); ++i) {
        require(native[i].type == XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR, "Wrong swapchain image structure");
        native[i].image = images[i];
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL acquire(XrSwapchain target, const XrSwapchainImageAcquireInfo* info, uint32_t* index) {
    require(target == chain && (!info || info->type == XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO), "Invalid acquire args");
    require(runtime->image == Runtime::Image::available, "Acquired an image twice");
    runtime->calls.emplace_back("acquire");
    if (XR_FAILED(runtime->acquireResult)) return runtime->acquireResult;
    runtime->image = Runtime::Image::acquired;
    *index = runtime->index;
    return runtime->acquireResult;
}

XRAPI_ATTR XrResult XRAPI_CALL waitImage(XrSwapchain target, const XrSwapchainImageWaitInfo* info) {
    require(target == chain && info && info->type == XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO, "Invalid wait args");
    require(runtime->image == Runtime::Image::acquired, "Waited without an acquired image");
    runtime->calls.emplace_back("waitImage");
    runtime->waitTimeouts.push_back(info->timeout);
    if (runtime->timeouts) {
        --runtime->timeouts;
        return XR_TIMEOUT_EXPIRED;
    }
    runtime->image = Runtime::Image::writable;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL release(XrSwapchain target, const XrSwapchainImageReleaseInfo* info) {
    require(target == chain && (!info || info->type == XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO), "Invalid release args");
    require(runtime->image == Runtime::Image::writable, "Released an image before wait succeeded");
    runtime->calls.emplace_back("release");
    if (XR_FAILED(runtime->releaseResult)) return runtime->releaseResult;
    runtime->image = Runtime::Image::available;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL waitFrame(XrSession client, const XrFrameWaitInfo* info, XrFrameState* state) {
    require(client == session && (!info || info->type == XR_TYPE_FRAME_WAIT_INFO) && state->type == XR_TYPE_FRAME_STATE,
            "Invalid waitFrame args");
    runtime->calls.emplace_back("waitFrame");
    state->shouldRender = runtime->visible;
    state->predictedDisplayTime = predictedTime;
    state->predictedDisplayPeriod = period;
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL begin(XrSession client, const XrFrameBeginInfo* info) {
    require(client == session && (!info || info->type == XR_TYPE_FRAME_BEGIN_INFO) && !runtime->begun, "Invalid beginFrame");
    runtime->calls.emplace_back("begin");
    runtime->begun = XR_SUCCEEDED(runtime->beginResult);
    return runtime->beginResult;
}

XRAPI_ATTR XrResult XRAPI_CALL locate(XrSession client, const XrViewLocateInfo* info, XrViewState* state,
                                     uint32_t capacity, uint32_t* count, XrView* output) {
    require(client == session && info->type == XR_TYPE_VIEW_LOCATE_INFO && info->space == space &&
            info->displayTime == predictedTime && info->viewConfigurationType == XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,
            "Views located for wrong space, time, or configuration");
    require(state->type == XR_TYPE_VIEW_STATE, "Invalid view state structure");
    runtime->calls.emplace_back("locate");
    state->viewStateFlags = XR_VIEW_STATE_ORIENTATION_VALID_BIT;
    if (runtime->validPose) state->viewStateFlags |= XR_VIEW_STATE_POSITION_VALID_BIT;
    *count = 2;
    if (capacity == 0) return XR_SUCCESS;
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    for (unsigned i = 0; i < *count; ++i) {
        require(output[i].type == XR_TYPE_VIEW, "Uninitialized view structure");
        output[i] = locatedView(i);
    }
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL end(XrSession client, const XrFrameEndInfo* info) {
    require(client == session && runtime->begun && info->type == XR_TYPE_FRAME_END_INFO, "Invalid endFrame");
    if (info->layerCount) require(runtime->image == Runtime::Image::available, "Submitted a layer before releasing its image");
    require(info->displayTime == predictedTime, "Wrong compositor display time");
    require(info->environmentBlendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND, "Wrong compositor blend mode");
    runtime->calls.emplace_back("end");
    runtime->begun = false;
    runtime->submittedLayers = info->layerCount;
    runtime->submitted.clear();
    if (!info->layerCount) return runtime->endResult;
    require(info->layerCount == 1 && info->layers[0]->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION, "Wrong layer type");
    const auto& layer = *reinterpret_cast<const XrCompositionLayerProjection*>(info->layers[0]);
    require(layer.space == space && layer.viewCount == 2, "Wrong projection space or view count");
    require(layer.layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT, "Wrong projection layer flags");
    runtime->submitted.assign(layer.views, layer.views + layer.viewCount);
    return XR_SUCCESS;
}

XRAPI_ATTR XrResult XRAPI_CALL resolve(XrInstance client, const char* name, PFN_xrVoidFunction* output) {
    require(client == instance, "Resolved OpenXR function for wrong instance");
    const struct { const char* name; PFN_xrVoidFunction pointer; } functions[]{
        {"xrEnumerateSwapchainImages", reinterpret_cast<PFN_xrVoidFunction>(enumerateImages)},
        {"xrAcquireSwapchainImage", reinterpret_cast<PFN_xrVoidFunction>(acquire)},
        {"xrWaitSwapchainImage", reinterpret_cast<PFN_xrVoidFunction>(waitImage)},
        {"xrReleaseSwapchainImage", reinterpret_cast<PFN_xrVoidFunction>(release)},
        {"xrWaitFrame", reinterpret_cast<PFN_xrVoidFunction>(waitFrame)},
        {"xrBeginFrame", reinterpret_cast<PFN_xrVoidFunction>(begin)},
        {"xrLocateViews", reinterpret_cast<PFN_xrVoidFunction>(locate)},
        {"xrEndFrame", reinterpret_cast<PFN_xrVoidFunction>(end)}
    };
    for (const auto& function : functions) {
        if (std::strcmp(name, function.name) == 0) {
            *output = function.pointer;
            return XR_SUCCESS;
        }
    }
    *output = nullptr;
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}

void checkSubmission() {
    require(runtime->submitted.size() == 2, "Missing submitted stereo views");
    for (unsigned i = 0; i < 2; ++i) {
        const auto expected = locatedView(i);
        const auto& submitted = runtime->submitted[i];
        require(submitted.type == XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW, "Wrong projection view type");
        require(std::memcmp(&expected.pose, &submitted.pose, sizeof(XrPosef)) == 0 &&
                std::memcmp(&expected.fov, &submitted.fov, sizeof(XrFovf)) == 0, "Runtime view pose/FOV did not reach compositor");
        require(submitted.subImage.swapchain == chain && submitted.subImage.imageArrayIndex == i &&
                submitted.subImage.imageRect.offset.x == 0 && submitted.subImage.imageRect.offset.y == 0 &&
                submitted.subImage.imageRect.extent.width == width && submitted.subImage.imageRect.extent.height == height,
                "Wrong swapchain, image array layer, or rectangle in submitted projection");
    }
}

#ifdef THREECPP_HAS_NATIVE_TINT
using Args = std::vector<JSValue>;

JSValue call(const JSValue& owner, const char* name, const Args& args = {}) {
    return owner.get(name).call(owner, args);
}

void settle(const JSValue& promise) {
    const auto result = JSValue::object();
    const auto settleInto = +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set(captures[1], args.at(0));
        return {};
    };
    awaitNativePromise(promise, JSValue::function(settleInto, {result, "value"}),
                       JSValue::function(settleInto, {result, "error"}));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (!result.has("value") && !result.has("error")) {
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("Renderer session promise timed out");
        if (!drainMicrotasks() && !drainHostTasks()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (result.has("error")) {
        const auto error = result.get("error");
        throw std::runtime_error((error.isObject() ? error.get("message") : error).toString());
    }
}

void checkFrameView(const JSValue& view, unsigned eye, double zNear, double zFar) {
    const auto close = [](double actual, double expected) {
        require(std::abs(actual - expected) < 2e-5, "Session pose or asymmetric WebGPU projection differs from OpenXR");
    };
    const auto source = locatedView(eye);
    const auto pose = view.get("transform").get("matrix");
    const auto q = source.pose.orientation;
    close(pose.get("0").toNumber(), 1.0 - 2.0 * q.z * q.z);
    close(pose.get("1").toNumber(), 2.0 * q.w * q.z);
    close(pose.get("4").toNumber(), -2.0 * q.w * q.z);
    close(pose.get("12").toNumber(), source.pose.position.x);
    close(pose.get("13").toNumber(), source.pose.position.y);
    close(pose.get("14").toNumber(), source.pose.position.z);
    const auto matrix = view.get("projectionMatrix");
    const auto clip = [&](double x, double y, double z, unsigned row) {
        return (matrix.get(row).toNumber() * x + matrix.get(row + 4).toNumber() * y +
                matrix.get(row + 8).toNumber() * z + matrix.get(row + 12).toNumber()) / -z;
    };
    close(clip(zNear * std::tan(source.fov.angleLeft), 0, -zNear, 0), -1);
    close(clip(zNear * std::tan(source.fov.angleRight), 0, -zNear, 0), 1);
    close(clip(0, zNear * std::tan(source.fov.angleDown), -zNear, 1), -1);
    close(clip(0, zNear * std::tan(source.fov.angleUp), -zNear, 1), 1);
    close(clip(0, 0, -zNear, 2), 0);
    close(clip(0, 0, -zFar, 2), 1);
}

void checkSessionPixels(const XRHostImages::Bytes& bytes) {
    const auto check = [&](unsigned eye, unsigned x, unsigned y, unsigned red, unsigned green) {
        const auto offset = 4 * (eye * width * height + y * width + x);
        require(bytes[offset] == red && bytes[offset + 1] == green && bytes[offset + 2] == 0,
                "Public renderer did not draw the expected eye into the XR runtime image");
    };
    check(0, width / 2, height / 2, 255, 0);
    check(1, width / 2, height / 2, 0, 255);
    for (unsigned eye = 0; eye < 2; ++eye) check(eye, 1, 1, 0, 0);
}

void testRendererSession(VulkanRenderer& vulkan, XRHostImages& host, const OpenXRProjectionConfig& config) {
    auto& fake = *runtime;
    WebGPURenderer renderer(vulkan);
    auto object = renderer.object(), scene = nativeSceneConstructor().construct();
    const auto geometry = nativePlaneGeometryConstructor().construct({0.8, 0.8});
    for (unsigned eye = 0; eye < 2; ++eye) {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("fragmentNode", nativeTSLBaseBinding("vec4").call({}, {eye == 0 ? 1 : 0, eye == 1 ? 1 : 0, 0, 1}));
        auto mesh = nativeMeshConstructor().construct({geometry, material});
        call(mesh.get("position"), "set", {0, 1.61, -1.2});
        call(mesh.get("layers"), "set", {eye + 1});
        call(scene, "add", {mesh});
    }
    const auto camera = nativePerspectiveCameraConstructor().construct({70, 1, 0.5, 40});
    object.set("outputColorSpace", LinearSRGBColorSpace);
    renderer.xr.set("enabled", true);
    auto observed = JSValue::object();
    observed.set("count", 0);
    settle(renderer.setAnimationLoop(JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        if (args.size() < 2 || args[1].isUndefined()) return {};
        const auto& frame = args[1];
        require(std::abs(args[0].toNumber() - 10.0) < 1e-8, "OpenXR display time did not use the session time origin");
        auto seen = c[3];
        const auto number = seen.get("count").toNumber();
        const auto xr = c[0].get("xr"), reference = call(xr, "getReferenceSpace");
        require(call(xr, "getFrame").strictEquals(frame), "Public callback received the wrong active XR frame");
        const auto views = call(frame, "getViewerPose", {reference}).get("views");
        require(views.length() == 2, "Public callback did not expose two XR views");
        for (unsigned eye = 0; eye < 2; ++eye)
            checkFrameView(views.get(eye), eye, number == 0 ? 0.25 : 0.5, number == 0 ? 15 : 40);
        seen.set("frame", frame);
        seen.set("space", reference);
        seen.set("count", number + 1);
        call(c[0], "render", {c[1], c[2]});
        return {};
    }, {object, scene, camera, observed})));
    OpenXRRendererSession bridge(vulkan.getDeviceObject(), config, "local-floor", predictedTime - 10000000);
    const auto sessionObject = bridge.object();
    settle(bridge.start(renderer));
    require(call(renderer.xr, "getSession").strictEquals(sessionObject), "Public setSession did not select the native session");
    auto depth = JSValue::object();
    depth.set("depthNear", 0.25);
    depth.set("depthFar", 15);
    call(sessionObject, "updateRenderState", {depth});
    for (unsigned index : {0u, 1u}) {
        fake.index = index;
        const auto other = host.read(1 - index);
        require(bridge.renderFrame() == XR_SUCCESS, "Public renderer session frame failed");
        require(observed.get("count").toNumber() == index + 1, "Wrong number of public animation callbacks");
        require(call(renderer.xr, "getFrame").isNull(), "Renderer retained an active frame after submission");
        checkSubmission();
        checkSessionPixels(host.read(index));
        require(host.read(1 - index) == other, "Public renderer overwrote an unacquired image");
        bool expired = false;
        try { call(observed.get("frame"), "getViewerPose", {observed.get("space")}); }
        catch (const std::exception&) { expired = true; }
        require(expired, "Expired XR frame still allows pose queries");
        if (index == 0) {
            fake.visible = false;
            require(bridge.renderFrame() == XR_SUCCESS && fake.submitted.empty(), "Invisible session frame submitted a layer");
            fake.visible = true;
            require(observed.get("count").strictEquals(1), "Invisible frame consumed the next draw callback");
        }
    }
    bridge.end();
    require(call(renderer.xr, "getSession").isNull() && renderer.getOutputRenderTarget().isNull(),
            "Ended session did not restore renderer output");

    enum class Shutdown { end, destroy, failedEnd };
    for (const auto mode : {Shutdown::end, Shutdown::destroy, Shutdown::failedEnd}) {
        auto owned = std::make_unique<OpenXRRendererSession>(vulkan.getDeviceObject(), config, "local-floor", predictedTime);
        const auto session = owned->object();
        auto state = JSValue::object();
        state.set("endEvents", 0);
        call(session, "addEventListener", {"end", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
            require(!runtime->begun && runtime->image == Runtime::Image::available,
                    "Session dispatched its end event while the runtime frame or image was still active");
            auto state = c[0];
            state.set("endEvents", state.get("endEvents").toNumber() + 1);
            return {};
        }, {state})});
        fake.destroyAdapter = [&] { owned.reset(); };
        settle(renderer.setAnimationLoop(JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            if (args.size() < 2 || args[1].isUndefined()) return {};
            auto state = c[0];
            state.set("frame", args[1]);
            if (c[1].toBoolean()) runtime->destroyAdapter();
            else state.set("endPromise", call(args[1].get("session"), "end"));
            require(state.get("endEvents").strictEquals(0), "Dispatched end while the animation callback was running");
            return {};
        }, {state, mode == Shutdown::destroy})));
        settle(owned->start(renderer));
        call(session, "requestAnimationFrame", {JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
            auto state = c[0];
            state.set("extraFrame", true);
            return {};
        }, {state})});
        fake.endResult = mode == Shutdown::failedEnd ? XR_ERROR_RUNTIME_FAILURE : XR_SUCCESS;
        const auto outcome = owned->renderFrame();
        fake.destroyAdapter = {};
        require(outcome == fake.endResult, "Ending during the callback lost the OpenXR endFrame result");
        fake.endResult = XR_SUCCESS;
        require(fake.submittedLayers == 0 && !fake.begun && fake.image == Runtime::Image::available,
                "Ending inside a callback failed to return the acquired image in an empty frame");
        require(state.get("frame").isObject() && state.get("endEvents").strictEquals(1) && !state.has("extraFrame"),
                "Session teardown did not stop the rest of the callback batch");
        require(call(renderer.xr, "getSession").isNull() && renderer.getOutputRenderTarget().isNull(),
                "Session teardown in callback failed to restore renderer output");
        if (state.has("endPromise")) settle(state.get("endPromise"));
        if (owned) require(owned->renderFrame() == XR_ERROR_SESSION_NOT_RUNNING, "Ended session resumed pumping");
    }
    settle(renderer.dispose());
}
#endif

void run(bool validation) {
    VulkanRenderer vulkan({width, height, validation});
    const auto device = vulkan.getDeviceObject();
    XRHostImages host(VulkanRenderer::deviceHandles(device));
    Runtime fake;
    runtime = &fake;
    fake.images = {host.description(0).image, host.description(1).image};
    OpenXRProjectionConfig config;
    config.instance = instance;
    config.session = session;
    config.space = space;
    config.swapchain = chain;
    config.getInstanceProcAddr = resolve;
    config.blendMode = XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND;
    config.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    config.swapchainInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    config.swapchainInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    config.swapchainInfo.width = width;
    config.swapchainInfo.height = height;
    config.swapchainInfo.arraySize = 2;
    config.swapchainInfo.sampleCount = config.swapchainInfo.faceCount = config.swapchainInfo.mipCount = 1;
    OpenXRProjection projection(device, config);

    std::array<JSValue, 2> wrappers;
    auto options = JSValue::object();
    options.set("depth", 2);
    options.set("depthBuffer", false);
    auto target = nativeRenderTargetConstructor().construct({width, height, options});
    const auto draw = [&](const OpenXRProjectionFrame& frame) {
        require(fake.image == Runtime::Image::writable && fake.begun, "Drew outside acquired image or frame");
        fake.calls.emplace_back("draw");
        require(frame.imageIndex == fake.index && frame.displayTime == predictedTime && frame.displayPeriod == period,
                "Draw received wrong time, period or swapchain index");
        require(frame.views.size() == 2 && frame.viewStateFlags ==
                    (XR_VIEW_STATE_ORIENTATION_VALID_BIT | XR_VIEW_STATE_POSITION_VALID_BIT), "Draw lost runtime views or flags");
        const auto imported = getVulkanXRImage(frame.colorTexture, device);
        require(imported && imported->image == fake.images[fake.index] && imported->arrayLayers == 2 &&
                imported->usage == VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, "Draw received wrong Vulkan image");
        auto& wrapper = wrappers.at(fake.index);
        if (!wrapper.isUndefined()) require(wrapper.strictEquals(frame.colorTexture), "Wrapper identity changed on reacquire");
        wrapper = frame.colorTexture;
        for (unsigned eye = 0; eye < 2; ++eye) {
            const auto pose = locatedView(eye);
            require(frame.views[eye].pose.position.x == pose.pose.position.x, "Draw received the wrong eye pose");
            VulkanNodeRender::setRenderTarget(vulkan, target, eye, 0, false, frame.colorTexture);
            const std::array<double, 4> color{eye == 0 ? 1.0 : 0.0, eye == 1 ? 1.0 : 0.0, 0.0, 1.0};
            VulkanNodeRender::clear(vulkan, target, true, false, false, color, 1, 0);
        }
    };
    const auto trace = [&](std::initializer_list<const char*> names) {
        const std::vector<std::string> expected(names.begin(), names.end());
        if (fake.calls != expected) {
            std::string message = "Unexpected OpenXR frame operations:";
            for (const auto& call : fake.calls) message += " " + call;
            throw std::runtime_error(message);
        }
        fake.calls.clear();
    };
    const auto untouched = host.read(0);
    require(projection.renderFrame(draw) == XR_SUCCESS, "Initial frame failed");
    trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "draw", "release", "end"});
    checkSubmission();
    const auto pixels = host.read(1);
    const auto pixel = (height / 2 * width + width / 2) * 4;
    require(pixels[pixel] == 255 && pixels[pixel + 1] == 0 &&
            pixels[pixel + width * height * 4] == 0 && pixels[pixel + width * height * 4 + 1] == 255,
            "Submitted eyes did not render to the host swapchain array");
    require(host.read(0) == untouched, "Wrote to the other swapchain image");

    fake.visible = false;
    require(projection.renderFrame(draw) == XR_SUCCESS, "Invisible frame failed");
    trace({"waitFrame", "begin", "end"});
    require(fake.submitted.empty(), "Invisible frame submitted a layer");
    fake.visible = true;
    fake.validPose = false;
    require(projection.renderFrame(draw) == XR_SUCCESS, "Untracked frame failed");
    trace({"waitFrame", "begin", "locate", "end"});
    require(fake.submitted.empty(), "Submitted an invalid view pose");
    fake.validPose = true;

    fake.timeouts = 1;
    fake.index = 0;
    require(projection.renderFrame(draw, 17) == XR_TIMEOUT_EXPIRED, "Did not propagate finite timeout");
    trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "end"});
    require(fake.submitted.empty() && fake.image == Runtime::Image::acquired && fake.waitTimeouts.back() == 17,
            "Timeout released or submitted an unwritable image");
    require(projection.renderFrame(draw, 42) == XR_SUCCESS && fake.waitTimeouts.back() == 42, "Retry failed");
    trace({"waitFrame", "begin", "locate", "waitImage", "draw", "release", "end"});
    checkSubmission();
    require(host.read(0) == pixels, "Retried frame wrote to the wrong image");

    fake.acquireResult = XR_ERROR_RUNTIME_FAILURE;
    require(projection.renderFrame(draw) == XR_ERROR_RUNTIME_FAILURE, "Acquire error was lost");
    trace({"waitFrame", "begin", "locate", "acquire", "end"});
    require(fake.submitted.empty(), "Submitted a layer after acquire failure");
    fake.acquireResult = XR_SUCCESS;
    struct DrawError {};
    bool caught = false;
    try {
        projection.renderFrame([&](const OpenXRProjectionFrame&) { fake.calls.emplace_back("draw"); throw DrawError{}; });
    } catch (const DrawError&) { caught = true; }
    require(caught, "Callback exception was lost");
    trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "draw", "release", "end"});
    require(fake.submitted.empty(), "Submitted a layer after draw exception");
    fake.index = 1;
    require(projection.renderFrame(draw) == XR_SUCCESS, "Could not resume after draw exception");
    trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "draw", "release", "end"});
    checkSubmission();
    require(!wrappers[0].strictEquals(wrappers[1]), "Distinct swapchain images shared a wrapper");

    fake.releaseResult = XR_ERROR_RUNTIME_FAILURE;
    require(projection.renderFrame(draw) == XR_ERROR_RUNTIME_FAILURE, "Release error was lost");
    trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "draw", "release", "end"});
    require(fake.submitted.empty(), "Submitted an unreleased image");
    fake.releaseResult = XR_SUCCESS;
    fake.beginResult = XR_FRAME_DISCARDED;
    require(projection.renderFrame([&](const OpenXRProjectionFrame& frame) {
        require(projection.renderFrame(draw) == XR_ERROR_CALL_ORDER_INVALID, "Started a frame during draw callback");
        draw(frame);
    }) == XR_FRAME_DISCARDED, "Lost qualified success from beginFrame");
    trace({"release", "waitFrame", "begin", "locate", "acquire", "waitImage", "draw", "release", "end"});
    checkSubmission();
    fake.beginResult = XR_SUCCESS;
    {
        OpenXRProjection idle(device, config);
        fake.timeouts = 1;
        require(idle.renderFrame(draw, 0) == XR_TIMEOUT_EXPIRED, "Zero-duration poll did not time out");
        trace({"waitFrame", "begin", "locate", "acquire", "waitImage", "end"});
    }
    trace({"waitImage", "release"});
    require(fake.image == Runtime::Image::available && fake.waitTimeouts.back() == XR_INFINITE_DURATION,
            "Destruction left an acquired image in the projection swapchain");
    VulkanNodeRender::setRenderTarget(vulkan, nullptr, 0, 0, false);
    target.get("dispose").call(target);
#ifdef THREECPP_HAS_NATIVE_TINT
    testRendererSession(vulkan, host, config);
#endif
    require(!validation || vulkan.getInfo().validationEnabled, "Validation layer unavailable");
    for (const auto& message : vulkan.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "OpenXR projection submission, stereo pixels, timeout and frame recovery passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
