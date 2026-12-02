#include "renderers/vulkan/OpenXRProjection.h"
#include "renderers/vulkan/VulkanXRImage.h"

#ifndef XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#endif
#include <openxr/openxr_platform.h>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(XrResult result, const char* operation) {
    if (XR_FAILED(result))
        throw std::runtime_error(std::string(operation) + " failed with OpenXR result " + std::to_string(result));
}

template<typename Function>
Function resolve(const OpenXRProjectionConfig& config, const char* name) {
    PFN_xrVoidFunction function = nullptr;
    check(config.getInstanceProcAddr(config.instance, name, &function), name);
    if (!function) throw std::runtime_error(std::string("Missing OpenXR function ") + name);
    return reinterpret_cast<Function>(function);
}

// Preserve a qualified success across later successful calls, and report a hard
// error if cleanup fails after an otherwise successful frame.
XrResult combine(XrResult prior, XrResult result) {
    if (XR_FAILED(prior)) return prior;
    if (XR_FAILED(result)) return result;
    if (prior == XR_SESSION_LOSS_PENDING || result == XR_SESSION_LOSS_PENDING) return XR_SESSION_LOSS_PENDING;
    return result == XR_SUCCESS ? prior : result;
}
}

struct OpenXRProjection::Impl {
    OpenXRProjectionConfig config;
    PFN_xrWaitFrame waitFrame;
    PFN_xrBeginFrame beginFrame;
    PFN_xrLocateViews locateViews;
    PFN_xrAcquireSwapchainImage acquireImage;
    PFN_xrWaitSwapchainImage waitImage;
    PFN_xrReleaseSwapchainImage releaseImage;
    PFN_xrEndFrame endFrame;
    std::vector<JSValue> images;
    std::vector<XrView> views;
    std::vector<XrCompositionLayerProjectionView> projectionViews;
    enum class ImageState { none, acquired, waited } imageState = ImageState::none;
    uint32_t index = 0;
    bool inFrame = false;

    Impl(const JSValue& device, const OpenXRProjectionConfig& input) : config(input) {
        const auto& info = config.swapchainInfo;
        constexpr auto maxExtent = std::numeric_limits<int32_t>::max();
        if (!config.getInstanceProcAddr || !config.instance || !config.session || !config.space || !config.swapchain)
            throw std::invalid_argument("OpenXR projection requires a live instance, session, space and swapchain");
        if (info.type != XR_TYPE_SWAPCHAIN_CREATE_INFO || info.sampleCount != 1 || info.faceCount != 1 ||
            info.mipCount != 1 || info.arraySize == 0 || info.width == 0 || info.height == 0 ||
            info.width > maxExtent || info.height > maxExtent || !(info.usageFlags & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT) ||
            (info.createFlags & XR_SWAPCHAIN_CREATE_STATIC_IMAGE_BIT))
            throw std::invalid_argument("OpenXR projection requires a dynamic single-sample 2D color swapchain");
        config.swapchainInfo.next = nullptr;
        waitFrame = resolve<PFN_xrWaitFrame>(config, "xrWaitFrame");
        beginFrame = resolve<PFN_xrBeginFrame>(config, "xrBeginFrame");
        locateViews = resolve<PFN_xrLocateViews>(config, "xrLocateViews");
        acquireImage = resolve<PFN_xrAcquireSwapchainImage>(config, "xrAcquireSwapchainImage");
        waitImage = resolve<PFN_xrWaitSwapchainImage>(config, "xrWaitSwapchainImage");
        releaseImage = resolve<PFN_xrReleaseSwapchainImage>(config, "xrReleaseSwapchainImage");
        endFrame = resolve<PFN_xrEndFrame>(config, "xrEndFrame");
        const auto enumerate = resolve<PFN_xrEnumerateSwapchainImages>(config, "xrEnumerateSwapchainImages");
        uint32_t count = 0;
        check(enumerate(config.swapchain, 0, &count, nullptr), "xrEnumerateSwapchainImages");
        if (!count) throw std::runtime_error("OpenXR swapchain has no images");
        std::vector<XrSwapchainImageVulkanKHR> native(count, {XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        check(enumerate(config.swapchain, count, &count, reinterpret_cast<XrSwapchainImageBaseHeader*>(native.data())),
              "xrEnumerateSwapchainImages");
        if (!count || count > native.size()) throw std::runtime_error("OpenXR returned an invalid swapchain image count");
        VulkanXRImage description{};
        description.format = static_cast<VkFormat>(info.format);
        description.width = info.width;
        description.height = info.height;
        description.arrayLayers = info.arraySize;
        description.lifetime = config.lifetime;
        if (info.usageFlags & XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT) description.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (info.usageFlags & XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT) description.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        images.reserve(count);
        for (uint32_t i = 0; i < count; ++i) {
            description.image = native[i].image;
            images.push_back(wrapVulkanXRImage(device, description));
        }
        views.resize(info.arraySize, {XR_TYPE_VIEW});
        projectionViews.resize(info.arraySize, {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW});
        for (uint32_t eye = 0; eye < projectionViews.size(); ++eye) {
            auto& sub = projectionViews[eye].subImage;
            sub.swapchain = config.swapchain;
            sub.imageArrayIndex = eye;
            sub.imageRect.extent = {static_cast<int32_t>(info.width), static_cast<int32_t>(info.height)};
        }
    }

    XrResult release() {
        XrSwapchainImageReleaseInfo info{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
        const auto result = releaseImage(config.swapchain, &info);
        if (XR_SUCCEEDED(result)) imageState = ImageState::none;
        return result;
    }

    XrResult wait(XrDuration timeout) {
        XrSwapchainImageWaitInfo info{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        info.timeout = timeout;
        const auto result = waitImage(config.swapchain, &info);
        if (XR_SUCCEEDED(result) && result != XR_TIMEOUT_EXPIRED) imageState = ImageState::waited;
        return result;
    }

    ~Impl() {
        // A timed-out frame leaves one acquired image in the borrowed swapchain.
        // Finish its wait before releasing, so the caller can reuse the swapchain.
        if (imageState == ImageState::acquired) wait(XR_INFINITE_DURATION);
        if (imageState == ImageState::waited) release();
    }

    XrResult finish(XrTime time, uint32_t viewCount = 0) {
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        layer.space = config.space;
        layer.layerFlags = config.layerFlags;
        layer.viewCount = viewCount;
        layer.views = projectionViews.data();
        const auto entry = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
        XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
        info.displayTime = time;
        info.environmentBlendMode = config.blendMode;
        info.layerCount = viewCount ? 1u : 0u;
        info.layers = viewCount ? &entry : nullptr;
        return endFrame(config.session, &info);
    }

    XrResult render(const DrawAndSelectLayer& draw, XrDuration timeout) {
        if (inFrame) return XR_ERROR_CALL_ORDER_INVALID;
        if (!draw || timeout < 0) return XR_ERROR_VALIDATION_FAILURE;
        inFrame = true;
        struct Reset { bool& flag; ~Reset() { flag = false; } } reset{inFrame};
        XrResult status = XR_SUCCESS;
        // A failed release leaves the previous image in its waited state.
        if (imageState == ImageState::waited) {
            status = release();
            if (XR_FAILED(status)) return status;
        }
        XrFrameWaitInfo waitInfo{XR_TYPE_FRAME_WAIT_INFO};
        XrFrameState frame{XR_TYPE_FRAME_STATE};
        status = combine(status, waitFrame(config.session, &waitInfo, &frame));
        if (XR_FAILED(status)) return status;
        XrFrameBeginInfo beginInfo{XR_TYPE_FRAME_BEGIN_INFO};
        status = combine(status, beginFrame(config.session, &beginInfo));
        if (XR_FAILED(status)) return status;
        const auto emptyFrame = [&](XrResult result) {
            return combine(combine(status, result), finish(frame.predictedDisplayTime));
        };
        if (!frame.shouldRender) return emptyFrame(XR_SUCCESS);

        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = config.viewConfiguration;
        locate.displayTime = frame.predictedDisplayTime;
        locate.space = config.space;
        uint32_t count = 0;
        XrViewState viewState{XR_TYPE_VIEW_STATE};
        status = combine(status, locateViews(config.session, &locate, &viewState, static_cast<uint32_t>(views.size()),
                                             &count, views.data()));
        if (XR_FAILED(status)) return emptyFrame(status);
        if (!count || count > views.size()) return emptyFrame(XR_ERROR_RUNTIME_FAILURE);
        constexpr auto valid = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT;
        if ((viewState.viewStateFlags & valid) != valid) return emptyFrame(XR_SUCCESS);
        if (imageState == ImageState::none) {
            XrSwapchainImageAcquireInfo info{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            status = combine(status, acquireImage(config.swapchain, &info, &index));
            if (XR_FAILED(status)) return emptyFrame(status);
            imageState = ImageState::acquired;
        }
        const auto ready = wait(timeout);
        if (XR_FAILED(ready) || ready == XR_TIMEOUT_EXPIRED) return emptyFrame(ready);
        status = combine(status, ready);
        if (index >= images.size()) {
            release();
            return emptyFrame(XR_ERROR_RUNTIME_FAILURE);
        }
        for (uint32_t i = 0; i < count; ++i) {
            projectionViews[i].pose = views[i].pose;
            projectionViews[i].fov = views[i].fov;
        }
        bool submitLayer;
        try {
            submitLayer = draw({frame.predictedDisplayTime, frame.predictedDisplayPeriod, viewState.viewStateFlags,
                                std::span(views).first(count), images[index], index});
        } catch (...) {
            release();
            finish(frame.predictedDisplayTime);
            throw;
        }
        status = combine(status, release());
        if (XR_FAILED(status)) return emptyFrame(status);
        return combine(status, finish(frame.predictedDisplayTime, submitLayer ? count : 0));
    }
};

OpenXRProjection::OpenXRProjection(const JSValue& device, const OpenXRProjectionConfig& config)
    : impl(std::make_unique<Impl>(device, config)) {}
OpenXRProjection::~OpenXRProjection() = default;
JSValue OpenXRProjection::colorFormat() const { return impl->images.front().get("format"); }

XrResult OpenXRProjection::renderFrame(const Draw& draw, XrDuration imageWait) {
    if (!draw) return XR_ERROR_VALIDATION_FAILURE;
    return impl->render([&](const OpenXRProjectionFrame& frame) { draw(frame); return true; }, imageWait);
}

XrResult OpenXRProjection::renderSessionFrame(const DrawAndSelectLayer& draw, XrDuration imageWait) {
    return impl->render(draw, imageWait);
}
