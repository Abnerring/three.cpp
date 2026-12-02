#include "renderers/VulkanRenderer.h"
#include "renderers/vulkan/OpenXRVulkanGraphics.h"
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr_platform.h>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
int instanceToken;
const auto xrInstance = reinterpret_cast<XrInstance>(uintptr_t(&instanceToken));
constexpr XrSystemId systemId = 11;
XrVersion maximum = XR_MAKE_VERSION(1, 1, 0);
VkInstance liveInstance{};
VkPhysicalDevice selected{};
VkDevice liveDevice{};
uint32_t queueFamily{};
PFN_vkGetInstanceProcAddr vkProc{};
enum class Fault { none, requirements, xrInstanceCreate, vkInstanceCreate, foreignGpu, vkDeviceCreate };
Fault fault{};
std::vector<std::string_view> calls;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

XrResult XRAPI_CALL requirements(XrInstance instance, XrSystemId system, XrGraphicsRequirementsVulkan2KHR* info) {
    calls.emplace_back("requirements");
    if (instance != xrInstance || system != systemId || info->type != XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN2_KHR)
        return XR_ERROR_VALIDATION_FAILURE;
    if (fault == Fault::requirements) return XR_ERROR_SYSTEM_INVALID;
    info->minApiVersionSupported = XR_MAKE_VERSION(1, 0, 0);
    info->maxApiVersionSupported = maximum;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL createInstance(XrInstance instance, const XrVulkanInstanceCreateInfoKHR* request, VkInstance* out, VkResult* result) {
    calls.emplace_back("instance");
    if (instance != xrInstance || request->systemId != systemId || request->type != XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR ||
        request->vulkanCreateInfo->pApplicationInfo->apiVersion != VK_API_VERSION_1_1) return XR_ERROR_VALIDATION_FAILURE;
    if (fault == Fault::xrInstanceCreate) return XR_ERROR_RUNTIME_FAILURE;
    if (fault == Fault::vkInstanceCreate) { *result = VK_ERROR_EXTENSION_NOT_PRESENT; return XR_SUCCESS; }
    vkProc = request->pfnGetInstanceProcAddr;
    auto create = reinterpret_cast<PFN_vkCreateInstance>(vkProc(nullptr, "vkCreateInstance"));
    *result = create(request->vulkanCreateInfo, request->vulkanAllocator, out);
    if (*result == VK_SUCCESS) liveInstance = *out;
    return XR_SUCCESS;
}

XrResult XRAPI_CALL selectDevice(XrInstance instance, const XrVulkanGraphicsDeviceGetInfoKHR* request, VkPhysicalDevice* out) {
    calls.emplace_back("select");
    if (instance != xrInstance || request->systemId != systemId || request->type != XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR ||
        liveInstance != request->vulkanInstance) return XR_ERROR_VALIDATION_FAILURE;
    if (fault == Fault::foreignGpu) { *out = reinterpret_cast<VkPhysicalDevice>(&instanceToken); return XR_SUCCESS; }
    const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(vkProc(liveInstance, "vkEnumeratePhysicalDevices"));
    uint32_t count{};
    if (enumerate(liveInstance, &count, nullptr) != VK_SUCCESS || count == 0) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    std::vector<VkPhysicalDevice> devices(count);
    if (enumerate(liveInstance, &count, devices.data()) != VK_SUCCESS) return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    selected = *out = devices.at(0);
    return XR_SUCCESS;
}

XrResult XRAPI_CALL createDevice(XrInstance instance, const XrVulkanDeviceCreateInfoKHR* request, VkDevice* out, VkResult* result) {
    calls.emplace_back("device");
    if (instance != xrInstance || request->systemId != systemId || request->type != XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR ||
        request->vulkanPhysicalDevice != selected || request->pfnGetInstanceProcAddr != vkProc) return XR_ERROR_VALIDATION_FAILURE;
    if (fault == Fault::vkDeviceCreate) { *result = VK_ERROR_FEATURE_NOT_PRESENT; return XR_SUCCESS; }
    const auto create = reinterpret_cast<PFN_vkCreateDevice>(vkProc(liveInstance, "vkCreateDevice"));
    *result = create(selected, request->vulkanCreateInfo, request->vulkanAllocator, out);
    if (*result == VK_SUCCESS) {
        liveDevice = *out;
        queueFamily = request->vulkanCreateInfo->pQueueCreateInfos[0].queueFamilyIndex;
    }
    return XR_SUCCESS;
}

XrResult XRAPI_CALL dispatch(XrInstance instance, const char* name, PFN_xrVoidFunction* out) {
    if (instance != xrInstance) return XR_ERROR_HANDLE_INVALID;
    if (!std::strcmp(name, "xrGetVulkanGraphicsRequirements2KHR")) *out = reinterpret_cast<PFN_xrVoidFunction>(requirements);
    else if (!std::strcmp(name, "xrCreateVulkanInstanceKHR")) *out = reinterpret_cast<PFN_xrVoidFunction>(createInstance);
    else if (!std::strcmp(name, "xrGetVulkanGraphicsDevice2KHR")) *out = reinterpret_cast<PFN_xrVoidFunction>(selectDevice);
    else if (!std::strcmp(name, "xrCreateVulkanDeviceKHR")) *out = reinterpret_cast<PFN_xrVoidFunction>(createDevice);
    else return XR_ERROR_FUNCTION_UNSUPPORTED;
    return XR_SUCCESS;
}

void run(bool validation) {
    auto start = [&] {
        VulkanRendererParameters params{16, 16, validation};
        params.openXR = std::make_shared<OpenXRVulkanGraphics>(xrInstance, systemId, dispatch);
        return std::make_unique<VulkanRenderer>(params);
    };
    auto rejects = [&](Fault next, std::string_view message, std::vector<std::string_view> expected) {
        fault = next;
        calls.clear();
        try { start(); } catch (const std::runtime_error& e) {
            if (std::string_view(e.what()).find(message) == std::string_view::npos) throw;
            require(calls == expected, "OpenXR initialization continued after failure");
            return;
        }
        throw std::runtime_error("Expected initialization failure");
    };
    maximum = XR_MAKE_VERSION(1, 0, 0);
    rejects(Fault::none, "no common Vulkan", {"requirements"});
    maximum = XR_MAKE_VERSION(1, 1, 0);
    rejects(Fault::requirements, "xrGetVulkanGraphicsRequirements2KHR failed", {"requirements"});
    rejects(Fault::xrInstanceCreate, "failed with XrResult", {"requirements", "instance"});
    rejects(Fault::vkInstanceCreate, "failed with VkResult", {"requirements", "instance"});
    rejects(Fault::foreignGpu, "No Vulkan", {"requirements", "instance", "select"});
    rejects(Fault::vkDeviceCreate, "failed with VkResult", {"requirements", "instance", "select", "device"});
    fault = Fault::none;
    calls.clear();
    const auto renderer = start();
    const auto handles = VulkanRenderer::deviceHandles(renderer->getDeviceObject());
    require(calls == std::vector<std::string_view>{"requirements", "instance", "select", "device"}, "Wrong creation order");
    require(handles.instance == liveInstance && handles.physicalDevice == selected && handles.device == liveDevice &&
            handles.queueFamilyIndex == queueFamily && handles.queueIndex == 0 && handles.queue, "Wrong graphics binding");
    renderer->setClearColor(Color(1, 0, 0));
    renderer->clear();
    const auto pixels = renderer->readPixels();
    require(pixels.size() == 16 * 16 * 4 && pixels[0] == 255 && !pixels[1] && !pixels[2], "XR device color readback failed");
    require(!validation || renderer->getInfo().validationEnabled, "Vulkan validation unavailable");
    for (const auto& message : renderer->getValidationMessages()) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "OpenXR graphics negotiation, device selection, failures and Vulkan pixel readback passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
