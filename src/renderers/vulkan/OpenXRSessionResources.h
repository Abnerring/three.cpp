#pragma once

#include "renderers/vulkan/OpenXRProjection.h"
#include <optional>

struct VulkanDeviceHandles;

struct OpenXRSessionOptions {
    // When omitted, prefer a floor-level space, then LOCAL. Use the runtime's
    // preferred blend mode and first color format supported by the Vulkan backend.
    std::optional<XrReferenceSpaceType> referenceSpaceType;
    std::optional<XrEnvironmentBlendMode> blendMode;
    std::optional<int64_t> colorFormat;
    XrSwapchainUsageFlags usage = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    std::optional<XrCompositionLayerFlags> layerFlags;
    // Retain the host's instance and Vulkan device until all imported images retire.
    std::shared_ptr<void> parentLifetime;
};

class OpenXRSessionResources {
  public:
    // Use handles from a renderer created with OpenXRVulkanGraphics for the
    // same instance and system. The host handles READY/STOPPING and instance events.
    OpenXRSessionResources(XrInstance instance, XrSystemId system, PFN_xrGetInstanceProcAddr getProc,
                           const VulkanDeviceHandles& vulkan, const OpenXRSessionOptions& options = {});

    // Copies retain the session, reference space and swapchain through lifetime.
    const OpenXRProjectionConfig& projectionConfig() const { return config_; }
    XrReferenceSpaceType referenceSpaceType() const { return spaceType_; }
    const char* webReferenceSpaceType() const;

  private:
    OpenXRProjectionConfig config_;
    XrReferenceSpaceType spaceType_{};
};
