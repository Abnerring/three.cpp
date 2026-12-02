#pragma once

#include <openxr/openxr.h>
#include <vulkan/vulkan_core.h>

// Pass to VulkanRendererParameters::openXR before creating the renderer.
// The host enables XR_KHR_vulkan_enable2 on its instance, selects its system,
// and keeps both valid until renderer initialization finishes.
class OpenXRVulkanGraphics {
  public:
    OpenXRVulkanGraphics(XrInstance instance, XrSystemId system, PFN_xrGetInstanceProcAddr getProc);

    uint32_t apiVersion(uint32_t supportedByRenderer) const;
    VkInstance createInstance(PFN_vkGetInstanceProcAddr getProc, const VkInstanceCreateInfo& info) const;
    VkPhysicalDevice graphicsDevice(VkInstance instance) const;
    VkDevice createDevice(PFN_vkGetInstanceProcAddr getProc, VkPhysicalDevice physical,
                          const VkDeviceCreateInfo& info) const;

  private:
    XrInstance instance_;
    XrSystemId system_;
    PFN_xrGetInstanceProcAddr getProc_;
    XrVersion minimum_, maximum_;
};
