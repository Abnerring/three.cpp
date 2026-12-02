#pragma once

#include "core/JSValue.h"
#include <openxr/openxr.h>
#include <functional>
#include <memory>
#include <span>

// Use on the session's frame thread. The application creates the running Vulkan
// session, reference space and projection swapchain using the renderer's device.
// The swapchain must be a single-sample color array with one layer per view.
struct OpenXRProjectionConfig {
    PFN_xrGetInstanceProcAddr getInstanceProcAddr = nullptr;
    XrInstance instance = XR_NULL_HANDLE;
    XrSession session = XR_NULL_HANDLE;
    XrSpace space = XR_NULL_HANDLE;
    XrSwapchain swapchain = XR_NULL_HANDLE;
    XrSwapchainCreateInfo swapchainInfo{XR_TYPE_SWAPCHAIN_CREATE_INFO};
    XrViewConfigurationType viewConfiguration = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    XrEnvironmentBlendMode blendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    XrCompositionLayerFlags layerFlags = 0;
    // Retained by every imported image. Its owner must keep the swapchain and
    // parent session alive until all Vulkan work and renderer views are retired.
    std::shared_ptr<void> lifetime;
};

struct OpenXRProjectionFrame {
    XrTime displayTime;
    XrDuration displayPeriod;
    XrViewStateFlags viewStateFlags;
    std::span<const XrView> views; // in runtime view order, also the image array index
    const JSValue& colorTexture;   // wrapped VkImage for subImage.colorTexture
    uint32_t imageIndex;
};

class OpenXRProjection {
  public:
    using Draw = std::function<void(const OpenXRProjectionFrame&)>;
    OpenXRProjection(const JSValue& rendererDevice, const OpenXRProjectionConfig& config);
    ~OpenXRProjection();
    OpenXRProjection(const OpenXRProjection&) = delete;
    OpenXRProjection& operator=(const OpenXRProjection&) = delete;

    // Wait, begin, locate, draw, release and end one frame. On a finite image
    // timeout, submit no layers and retry that acquired image on the next frame.
    // A draw exception releases the image and ends the frame before propagating.
    // The callback must submit all Vulkan commands referring to the image before
    // returning. Native runtime failures are reported as XrResult.
    XrResult renderFrame(const Draw& draw, XrDuration imageWait = XR_INFINITE_DURATION);
    JSValue colorFormat() const;

  private:
    friend class OpenXRRendererSession;
    using DrawAndSelectLayer = std::function<bool(const OpenXRProjectionFrame&)>;
    // A session ended by its animation callback releases the image and submits zero layers.
    XrResult renderSessionFrame(const DrawAndSelectLayer& draw, XrDuration imageWait);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
