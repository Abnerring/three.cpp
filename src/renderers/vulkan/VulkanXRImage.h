#pragma once

#include "core/JSValue.h"
#include <vulkan/vulkan_core.h>
#include <cstdint>
#include <memory>

// Description of a single-sample 2D color attachment supplied by the XR runtime.
// Create the image with VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT. A mono image
// has one array layer. The wrapper describes mip level zero.
// The host owns the VkImage and its memory. Keep the swapchain alive until
// the renderer has released its views and pending operations have finished.
// An optional lifetime token can retain it. Host cleanup that uses VkDevice
// must run while that device is alive.
struct VulkanXRImage {
    VkImage image = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    std::uint32_t width = 0, height = 0, arrayLayers = 0;
    std::shared_ptr<void> lifetime;
    // Declare only usages granted by both VkImageCreateInfo and the XR
    // swapchain. Reading pixels or copying from this image requires TRANSFER_SRC.
    // Copying into it requires TRANSFER_DST.
    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
};

// Wrap once per swapchain image and return the result as subImage.colorTexture.
// Use the renderer's graphics queue in the XR graphics binding. Render after
// xrWaitSwapchainImage grants access (retry on XR_TIMEOUT_EXPIRED) and submit
// all commands that reference the image before release. At both
// boundaries the color layout is VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL.
// Serialize host calls that access that queue with Vulkan submissions.
JSValue wrapVulkanXRImage(const JSValue& device, const VulkanXRImage& image);

// Returns null for an ordinary host/mock texture. A wrapped image from a
// different or expired device raises an exception before any Vulkan call.
std::shared_ptr<const VulkanXRImage> getVulkanXRImage(const JSValue& texture, const JSValue& device);
