#include "renderers/vulkan/OpenXRSessionResources.h"
#include "renderers/VulkanRenderer.h"
#include <vulkan/vulkan_core.h>
#ifndef XR_USE_GRAPHICS_API_VULKAN
#define XR_USE_GRAPHICS_API_VULKAN
#endif
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(XrResult result, const char* operation) {
    if (XR_FAILED(result)) throw std::runtime_error(std::string(operation) + " failed with XrResult " + std::to_string(result));
}

template<typename Function>
Function resolve(XrInstance instance, PFN_xrGetInstanceProcAddr getProc, const char* name) {
    PFN_xrVoidFunction function{};
    check(getProc(instance, name, &function), name);
    if (!function) throw std::runtime_error(std::string("Missing OpenXR function ") + name);
    return reinterpret_cast<Function>(function);
}

template<typename T, typename Enumerate>
std::vector<T> enumerate(const char* name, const T& initial, Enumerate query) {
    uint32_t count{};
    check(query(0, &count, nullptr), name);
    while (count) {
        std::vector<T> values(count, initial);
        const auto capacity = count;
        const auto result = query(capacity, &count, values.data());
        if (result == XR_ERROR_SIZE_INSUFFICIENT && count > capacity) continue;
        check(result, name);
        if (count > capacity) throw std::runtime_error(std::string(name) + " returned an invalid count");
        values.resize(count);
        return values;
    }
    return {};
}

struct Handles {
    std::shared_ptr<void> parent;
    PFN_xrDestroySession destroySession{};
    PFN_xrDestroySpace destroySpace{};
    PFN_xrDestroySwapchain destroySwapchain{};
    XrSession session{};
    XrSpace space{};
    XrSwapchain swapchain{};

    ~Handles() {
        if (swapchain) destroySwapchain(swapchain);
        if (space) destroySpace(space);
        if (session) destroySession(session);
    }
};

bool supportedFormat(int64_t format) {
    return format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_B8G8R8A8_UNORM ||
           format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_B8G8R8A8_SRGB ||
           format == VK_FORMAT_R16G16B16A16_SFLOAT;
}

XrReferenceSpaceType selectSpace(const std::vector<XrReferenceSpaceType>& spaces,
                                 const std::optional<XrReferenceSpaceType>& requested) {
    auto offered = [&](auto value) { return std::ranges::find(spaces, value) != spaces.end(); };
    for (const auto type : {XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR, XR_REFERENCE_SPACE_TYPE_STAGE,
                            XR_REFERENCE_SPACE_TYPE_LOCAL, XR_REFERENCE_SPACE_TYPE_VIEW}) {
        if (offered(type) && (!requested || type == *requested)) return type;
    }
    throw std::runtime_error("No compatible OpenXR reference space");
}
}

OpenXRSessionResources::OpenXRSessionResources(XrInstance instance, XrSystemId system, PFN_xrGetInstanceProcAddr getProc,
                                               const VulkanDeviceHandles& vk, const OpenXRSessionOptions& options) {
    if (!instance || !system || !getProc || !vk.instance || !vk.physicalDevice || !vk.device || !vk.queue)
        throw std::invalid_argument("OpenXR session creation requires live instance, system, device and queue handles");
    if (!(options.usage & XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT))
        throw std::invalid_argument("Projection swapchain requires color attachment usage");

    auto owner = std::make_shared<Handles>();
    owner->parent = options.parentLifetime;
    owner->destroySession = resolve<PFN_xrDestroySession>(instance, getProc, "xrDestroySession");
    owner->destroySpace = resolve<PFN_xrDestroySpace>(instance, getProc, "xrDestroySpace");
    owner->destroySwapchain = resolve<PFN_xrDestroySwapchain>(instance, getProc, "xrDestroySwapchain");

    const auto getViews = resolve<PFN_xrEnumerateViewConfigurationViews>(instance, getProc, "xrEnumerateViewConfigurationViews");
    const auto config = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    const auto views = enumerate("xrEnumerateViewConfigurationViews", XrViewConfigurationView{XR_TYPE_VIEW_CONFIGURATION_VIEW},
        [&](uint32_t capacity, uint32_t* count, XrViewConfigurationView* out) {
            return getViews(instance, system, config, capacity, count, out);
        });
    if (views.size() != 2) throw std::runtime_error("OpenXR primary stereo requires two views");

    // Both eyes use a full layer in the same array image. Accommodate the larger
    // recommended extent while respecting the maximum reported for either eye.
    uint32_t width = 0, height = 0;
    uint32_t maxWidth = std::numeric_limits<int32_t>::max(), maxHeight = maxWidth;
    for (const auto& view : views) {
        if (!view.recommendedImageRectWidth || !view.recommendedImageRectHeight ||
            !view.maxImageRectWidth || !view.maxImageRectHeight || !view.maxSwapchainSampleCount)
            throw std::runtime_error("Invalid OpenXR stereo swapchain limits");
        width = std::max(width, view.recommendedImageRectWidth);
        height = std::max(height, view.recommendedImageRectHeight);
        maxWidth = std::min(maxWidth, view.maxImageRectWidth);
        maxHeight = std::min(maxHeight, view.maxImageRectHeight);
    }

    const auto getModes = resolve<PFN_xrEnumerateEnvironmentBlendModes>(instance, getProc, "xrEnumerateEnvironmentBlendModes");
    const auto modes = enumerate("xrEnumerateEnvironmentBlendModes", XrEnvironmentBlendMode{},
        [&](uint32_t capacity, uint32_t* count, XrEnvironmentBlendMode* out) {
            return getModes(instance, system, config, capacity, count, out);
        });
    if (modes.empty() || (options.blendMode && std::ranges::find(modes, *options.blendMode) == modes.end()))
        throw std::runtime_error("No compatible OpenXR environment blend mode");
    config_.blendMode = options.blendMode.value_or(modes.front());

    XrGraphicsBindingVulkan2KHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN2_KHR};
    binding.instance = vk.instance;
    binding.physicalDevice = vk.physicalDevice;
    binding.device = vk.device;
    binding.queueFamilyIndex = vk.queueFamilyIndex;
    binding.queueIndex = vk.queueIndex;
    XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
    sessionInfo.next = &binding;
    sessionInfo.systemId = system;
    const auto createSession = resolve<PFN_xrCreateSession>(instance, getProc, "xrCreateSession");
    XrSession session{};
    check(createSession(instance, &sessionInfo, &session), "xrCreateSession");
    owner->session = session;

    const auto getSpaces = resolve<PFN_xrEnumerateReferenceSpaces>(instance, getProc, "xrEnumerateReferenceSpaces");
    const auto spaces = enumerate("xrEnumerateReferenceSpaces", XrReferenceSpaceType{},
        [&](uint32_t capacity, uint32_t* count, XrReferenceSpaceType* out) {
            return getSpaces(session, capacity, count, out);
        });
    spaceType_ = selectSpace(spaces, options.referenceSpaceType);
    XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    spaceInfo.referenceSpaceType = spaceType_;
    spaceInfo.poseInReferenceSpace.orientation.w = 1;
    const auto createSpace = resolve<PFN_xrCreateReferenceSpace>(instance, getProc, "xrCreateReferenceSpace");
    XrSpace space{};
    check(createSpace(session, &spaceInfo, &space), "xrCreateReferenceSpace");
    owner->space = space;

    const auto getFormats = resolve<PFN_xrEnumerateSwapchainFormats>(instance, getProc, "xrEnumerateSwapchainFormats");
    const auto formats = enumerate("xrEnumerateSwapchainFormats", int64_t{},
        [&](uint32_t capacity, uint32_t* count, int64_t* out) { return getFormats(session, capacity, count, out); });
    const auto format = std::ranges::find_if(formats, [&](int64_t offered) {
        return supportedFormat(offered) && (!options.colorFormat || *options.colorFormat == offered);
    });
    if (format == formats.end()) throw std::runtime_error("No compatible OpenXR Vulkan color swapchain format");
    auto& swap = config_.swapchainInfo;
    swap.usageFlags = options.usage;
    swap.format = *format;
    swap.sampleCount = swap.faceCount = swap.mipCount = 1;
    swap.arraySize = static_cast<uint32_t>(views.size());
    swap.width = std::min(width, maxWidth);
    swap.height = std::min(height, maxHeight);
    const auto createSwap = resolve<PFN_xrCreateSwapchain>(instance, getProc, "xrCreateSwapchain");
    XrSwapchain swapchain{};
    check(createSwap(session, &swap, &swapchain), "xrCreateSwapchain");
    owner->swapchain = swapchain;
    config_.getInstanceProcAddr = getProc;
    config_.instance = instance;
    config_.session = session;
    config_.space = space;
    config_.swapchain = swapchain;
    config_.viewConfiguration = config;
    config_.layerFlags = options.layerFlags.value_or(config_.blendMode == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND
        ? XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT : 0);
    config_.lifetime = std::move(owner);
}

const char* OpenXRSessionResources::webReferenceSpaceType() const {
    if (spaceType_ == XR_REFERENCE_SPACE_TYPE_VIEW) return "viewer";
    if (spaceType_ == XR_REFERENCE_SPACE_TYPE_LOCAL) return "local";
    return "local-floor";
}
