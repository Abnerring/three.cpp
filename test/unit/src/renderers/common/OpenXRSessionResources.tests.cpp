#include "renderers/VulkanRenderer.h"
#include "renderers/vulkan/OpenXRSessionResources.h"
#include <vulkan/vulkan_core.h>
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr_platform.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
template<class T> T handle(uintptr_t value) {
    if constexpr (std::is_pointer_v<T>) return reinterpret_cast<T>(value);
    else return static_cast<T>(value);
}
const auto instance = handle<XrInstance>(1);
const auto session = handle<XrSession>(2);
const auto space = handle<XrSpace>(3);
const auto swapchain = handle<XrSwapchain>(4);
constexpr XrSystemId systemId = 42;
const VulkanDeviceHandles vk{handle<VkInstance>(5), handle<VkPhysicalDevice>(6), handle<VkDevice>(7), handle<VkQueue>(8), 3, 1};
std::vector<std::string_view> released;
std::vector<XrReferenceSpaceType> spaces;
std::vector<int64_t> formats;
std::vector<XrEnvironmentBlendMode> modes;
XrReferenceSpaceType wantedSpace;
std::string_view fail;
unsigned formatReads;

void require(bool value, const char* detail) {
    if (!value) throw std::runtime_error(detail);
}
template<class T>
XrResult list(const std::vector<T>& values, uint32_t cap, uint32_t* count, T* out) {
    *count = static_cast<uint32_t>(values.size());
    if (cap == 0) return out ? XR_ERROR_VALIDATION_FAILURE : XR_SUCCESS;
    if (cap < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    std::copy(values.begin(), values.end(), out);
    return XR_SUCCESS;
}
XrResult XRAPI_CALL viewConfigs(XrInstance inst, XrSystemId id, XrViewConfigurationType type, uint32_t cap,
                               uint32_t* count, XrViewConfigurationView* views) {
    if (inst != instance || id != systemId || type != XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO)
        return XR_ERROR_VALIDATION_FAILURE;
    *count = fail == "view count" ? 1 : 2;
    if (!cap) return XR_SUCCESS;
    for (uint32_t i = 0; i < *count; ++i) {
        if (views[i].type != XR_TYPE_VIEW_CONFIGURATION_VIEW || views[i].next) return XR_ERROR_VALIDATION_FAILURE;
        views[i].recommendedImageRectWidth = i ? 900 : 1000;
        views[i].recommendedImageRectHeight = i ? 768 : 640;
        views[i].maxImageRectWidth = i ? 960 : 1200;
        views[i].maxImageRectHeight = 840;
        views[i].recommendedSwapchainSampleCount = 4;
        views[i].maxSwapchainSampleCount = 4;
    }
    return XR_SUCCESS;
}
XrResult XRAPI_CALL blendModes(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t cap,
                              uint32_t* count, XrEnvironmentBlendMode* out) {
    return list(modes, cap, count, out);
}
XrResult XRAPI_CALL newSession(XrInstance inst, const XrSessionCreateInfo* info, XrSession* out) {
    if (fail == "session") return XR_ERROR_RUNTIME_FAILURE;
    const auto* binding = static_cast<const XrGraphicsBindingVulkan2KHR*>(info->next);
    if (inst != instance || info->type != XR_TYPE_SESSION_CREATE_INFO || info->systemId != systemId ||
        !binding || binding->type != XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR || binding->next ||
        binding->instance != vk.instance || binding->physicalDevice != vk.physicalDevice ||
        binding->device != vk.device || binding->queueFamilyIndex != 3 || binding->queueIndex != 1)
        return XR_ERROR_VALIDATION_FAILURE;
    *out = session;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL allSpaces(XrSession s, uint32_t cap, uint32_t* count, XrReferenceSpaceType* out) {
    return s == session ? list(spaces, cap, count, out) : XR_ERROR_HANDLE_INVALID;
}
XrResult XRAPI_CALL newSpace(XrSession s, const XrReferenceSpaceCreateInfo* info, XrSpace* out) {
    if (fail == "space") return XR_ERROR_RUNTIME_FAILURE;
    const auto& p = info->poseInReferenceSpace;
    if (s != session || info->type != XR_TYPE_REFERENCE_SPACE_CREATE_INFO || info->referenceSpaceType != wantedSpace ||
        p.position.x || p.position.y || p.position.z || p.orientation.x || p.orientation.y || p.orientation.z ||
        p.orientation.w != 1) return XR_ERROR_VALIDATION_FAILURE;
    *out = space;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL allFormats(XrSession s, uint32_t cap, uint32_t* count, int64_t* out) {
    if (s != session) return XR_ERROR_HANDLE_INVALID;
    ++formatReads;
    if (!cap && !formats.empty()) { *count = 1; return XR_SUCCESS; }
    return list(formats, cap, count, out);
}
XrResult XRAPI_CALL newSwap(XrSession s, const XrSwapchainCreateInfo* info, XrSwapchain* out) {
    if (fail == "swapchain") return XR_ERROR_RUNTIME_FAILURE;
    if (s != session || info->type != XR_TYPE_SWAPCHAIN_CREATE_INFO || info->createFlags || info->next ||
        info->arraySize != 2 || info->sampleCount != 1 || info->mipCount != 1 || info->faceCount != 1 ||
        info->width != 960 || info->height != 768) return XR_ERROR_VALIDATION_FAILURE;
    *out = swapchain;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL delSwap(XrSwapchain s) { released.push_back(s == swapchain ? "swapchain" : "wrong"); return XR_SUCCESS; }
XrResult XRAPI_CALL delSpace(XrSpace s) { released.push_back(s == space ? "space" : "wrong"); return XR_SUCCESS; }
XrResult XRAPI_CALL delSession(XrSession s) { released.push_back(s == session ? "session" : "wrong"); return XR_SUCCESS; }
XrResult XRAPI_CALL dispatch(XrInstance inst, const char* name, PFN_xrVoidFunction* proc) {
    if (inst != instance || fail == name) return XR_ERROR_FUNCTION_UNSUPPORTED;
    const std::pair<std::string_view, PFN_xrVoidFunction> table[]{
        {"xrEnumerateViewConfigurationViews", reinterpret_cast<PFN_xrVoidFunction>(viewConfigs)},
        {"xrEnumerateEnvironmentBlendModes", reinterpret_cast<PFN_xrVoidFunction>(blendModes)},
        {"xrEnumerateReferenceSpaces", reinterpret_cast<PFN_xrVoidFunction>(allSpaces)},
        {"xrEnumerateSwapchainFormats", reinterpret_cast<PFN_xrVoidFunction>(allFormats)},
        {"xrCreateSession", reinterpret_cast<PFN_xrVoidFunction>(newSession)},
        {"xrCreateReferenceSpace", reinterpret_cast<PFN_xrVoidFunction>(newSpace)},
        {"xrCreateSwapchain", reinterpret_cast<PFN_xrVoidFunction>(newSwap)},
        {"xrDestroySession", reinterpret_cast<PFN_xrVoidFunction>(delSession)},
        {"xrDestroySpace", reinterpret_cast<PFN_xrVoidFunction>(delSpace)},
        {"xrDestroySwapchain", reinterpret_cast<PFN_xrVoidFunction>(delSwap)},
    };
    for (const auto& [key, value] : table) if (key == name) { *proc = value; return XR_SUCCESS; }
    return XR_ERROR_FUNCTION_UNSUPPORTED;
}
void run() {
    modes = {XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND, XR_ENVIRONMENT_BLEND_MODE_OPAQUE};
    spaces = {XR_REFERENCE_SPACE_TYPE_LOCAL, XR_REFERENCE_SPACE_TYPE_STAGE};
    formats = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM};
    wantedSpace = XR_REFERENCE_SPACE_TYPE_STAGE;
    std::optional<OpenXRProjectionConfig> retained;
    auto parent = std::make_shared<int>(123);
    const auto weak = std::weak_ptr<int>(parent);
    {
        OpenXRSessionOptions options;
        options.parentLifetime = std::move(parent);
        OpenXRSessionResources resources(instance, systemId, dispatch, vk, options);
        retained = resources.projectionConfig();
        require(resources.referenceSpaceType() == wantedSpace && std::string_view(resources.webReferenceSpaceType()) == "local-floor",
                "Wrong space fallback");
        require(retained->session == session && retained->space == space && retained->swapchain == swapchain &&
                retained->swapchainInfo.format == VK_FORMAT_B8G8R8A8_UNORM && formatReads == 3 &&
                retained->blendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND &&
                retained->layerFlags == XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT, "Wrong projection parameters");
    }
    require(!weak.expired() && released.empty(), "Copy of projection config lost its XR resources");
    retained.reset();
    require(weak.expired() && released == std::vector<std::string_view>{"swapchain","space","session"}, "Wrong teardown order");
    {
        wantedSpace = XR_REFERENCE_SPACE_TYPE_LOCAL;
        OpenXRSessionOptions options;
        options.referenceSpaceType = wantedSpace;
        options.blendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        options.colorFormat = VK_FORMAT_R8G8B8A8_UNORM;
        options.usage |= XR_SWAPCHAIN_USAGE_TRANSFER_SRC_BIT;
        OpenXRSessionResources resources(instance, systemId, dispatch, vk, options);
        const auto& config = resources.projectionConfig();
        require(config.swapchainInfo.format == *options.colorFormat && config.blendMode == *options.blendMode &&
                config.swapchainInfo.usageFlags == options.usage && config.layerFlags == 0 &&
                std::string_view(resources.webReferenceSpaceType()) == "local", "Explicit projection options changed");
    }
    wantedSpace = XR_REFERENCE_SPACE_TYPE_STAGE;
    const auto expectFailure = [&](std::string_view at, const std::vector<std::string_view>& destroyed, OpenXRSessionOptions options = {}) {
        released.clear();
        fail = at;
        try {
            OpenXRSessionResources unexpected(instance, systemId, dispatch, vk, options);
        } catch (const std::exception&) {
            require(released == destroyed, "Failed session startup released the wrong handles");
            return;
        }
        throw std::runtime_error("Unexpected success during failed session setup");
    };
    expectFailure("view count", {});
    expectFailure("session", {});
    expectFailure("space", {"session"});
    expectFailure("xrEnumerateSwapchainFormats", {"space","session"});
    expectFailure("swapchain", {"space","session"});
    OpenXRSessionOptions unsupported;
    unsupported.colorFormat = VK_FORMAT_D32_SFLOAT;
    expectFailure("", {"space","session"}, unsupported);
    unsupported = {};
    unsupported.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    expectFailure("", {"session"}, unsupported);
    unsupported = {};
    unsupported.blendMode = XR_ENVIRONMENT_BLEND_MODE_ADDITIVE;
    expectFailure("", {}, unsupported);
}
}

int main() {
    try {
        run();
        std::cout << "OpenXR Vulkan session binding, view configuration, swapchain selection and teardown passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
