#include "renderers/vulkan/OpenXRVulkanGraphics.h"

#ifndef XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#endif
#include <openxr/openxr_platform.h>
#include <algorithm>
#include <stdexcept>
#include <string>

namespace {
void checkResult(XrResult result, const char* operation) {
    if (XR_FAILED(result))
        throw std::runtime_error(std::string(operation) + " failed with XrResult " + std::to_string(result));
}

template<typename Proc>
Proc resolve(PFN_xrGetInstanceProcAddr get, XrInstance instance, const char* name) {
    PFN_xrVoidFunction function = nullptr;
    checkResult(get(instance, name, &function), name);
    if (!function) throw std::runtime_error(std::string("Missing OpenXR entry point ") + name);
    return reinterpret_cast<Proc>(function);
}

template<typename Handle>
Handle created(Handle handle, VkResult result, const char* operation) {
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result));
    if (!handle) throw std::runtime_error(std::string(operation) + " returned a null handle");
    return handle;
}
}

OpenXRVulkanGraphics::OpenXRVulkanGraphics(XrInstance instance, XrSystemId system, PFN_xrGetInstanceProcAddr get)
    : instance_(instance), system_(system), getProc_(get) {
    if (!instance || !system || !get) throw std::invalid_argument("OpenXR graphics requires an instance, system and dispatch");
    XrGraphicsRequirementsVulkan2KHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR};
    const auto query = resolve<PFN_xrGetVulkanGraphicsRequirements2KHR>(get, instance, "xrGetVulkanGraphicsRequirements2KHR");
    checkResult(query(instance, system, &requirements), "xrGetVulkanGraphicsRequirements2KHR");
    minimum_ = requirements.minApiVersionSupported;
    maximum_ = requirements.maxApiVersionSupported;
}

uint32_t OpenXRVulkanGraphics::apiVersion(uint32_t supported) const {
    const auto upper = XR_MAKE_VERSION(VK_API_VERSION_MAJOR(supported), VK_API_VERSION_MINOR(supported), VK_API_VERSION_PATCH(supported));
    const auto selected = std::min<XrVersion>(upper, maximum_);
    if (selected < minimum_ || selected < XR_MAKE_VERSION(1, 1, 0))
        throw std::runtime_error("OpenXR and three.cpp have no common Vulkan API version (requires Vulkan 1.1 or newer)");
    return VK_MAKE_API_VERSION(0, XR_VERSION_MAJOR(selected), XR_VERSION_MINOR(selected), std::min(XR_VERSION_PATCH(selected), 4095u));
}

VkInstance OpenXRVulkanGraphics::createInstance(PFN_vkGetInstanceProcAddr get, const VkInstanceCreateInfo& info) const {
    XrVulkanInstanceCreateInfoKHR request{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
    request.systemId = system_;
    request.pfnGetInstanceProcAddr = get;
    request.vulkanCreateInfo = &info;
    VkInstance result{};
    VkResult vkResult = VK_ERROR_INITIALIZATION_FAILED;
    const auto create = resolve<PFN_xrCreateVulkanInstanceKHR>(getProc_, instance_, "xrCreateVulkanInstanceKHR");
    checkResult(create(instance_, &request, &result, &vkResult), "xrCreateVulkanInstanceKHR");
    return created(result, vkResult, "xrCreateVulkanInstanceKHR");
}

VkPhysicalDevice OpenXRVulkanGraphics::graphicsDevice(VkInstance instance) const {
    XrVulkanGraphicsDeviceGetInfoKHR request{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
    request.systemId = system_;
    request.vulkanInstance = instance;
    VkPhysicalDevice device{};
    const auto select = resolve<PFN_xrGetVulkanGraphicsDevice2KHR>(getProc_, instance_, "xrGetVulkanGraphicsDevice2KHR");
    checkResult(select(instance_, &request, &device), "xrGetVulkanGraphicsDevice2KHR");
    if (!device) throw std::runtime_error("OpenXR returned a null Vulkan physical device");
    return device;
}

VkDevice OpenXRVulkanGraphics::createDevice(PFN_vkGetInstanceProcAddr get, VkPhysicalDevice physical,
                                           const VkDeviceCreateInfo& info) const {
    XrVulkanDeviceCreateInfoKHR request{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
    request.systemId = system_;
    request.pfnGetInstanceProcAddr = get;
    request.vulkanPhysicalDevice = physical;
    request.vulkanCreateInfo = &info;
    VkDevice result{};
    VkResult vkResult = VK_ERROR_INITIALIZATION_FAILED;
    const auto create = resolve<PFN_xrCreateVulkanDeviceKHR>(getProc_, instance_, "xrCreateVulkanDeviceKHR");
    checkResult(create(instance_, &request, &result, &vkResult), "xrCreateVulkanDeviceKHR");
    return created(result, vkResult, "xrCreateVulkanDeviceKHR");
}
