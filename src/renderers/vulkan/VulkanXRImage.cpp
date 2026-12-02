#include "renderers/vulkan/VulkanXRImage.h"

#include "renderers/VulkanRenderer.h"

namespace {
constexpr auto imageTag = "Vulkan.XRImage";
constexpr auto deviceSlot = "Vulkan.XRImage.device";

const char* textureFormat(VkFormat format) {
    switch (format) {
    case VK_FORMAT_R8G8B8A8_UNORM: return "rgba8unorm";
    case VK_FORMAT_R8G8B8A8_SRGB: return "rgba8unorm-srgb";
    case VK_FORMAT_B8G8R8A8_UNORM: return "bgra8unorm";
    case VK_FORMAT_B8G8R8A8_SRGB: return "bgra8unorm-srgb";
    case VK_FORMAT_R16G16B16A16_SFLOAT: return "rgba16float";
    default: throw JSTypeError("Unsupported Vulkan XR color format");
    }
}

void defineField(JSValue& texture, const char* name, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.enumerable = true;
    texture.defineProperty(name, descriptor);
}
}

JSValue wrapVulkanXRImage(const JSValue& device, const VulkanXRImage& image) {
    if (!VulkanRenderer::deviceHandles(device).device)
        throw JSTypeError("A live renderer device is required to wrap a Vulkan XR image");
    if (!image.image) throw JSTypeError("The Vulkan XR image handle is null");
    if (!image.width || !image.height || !image.arrayLayers)
        throw JSRangeError("Vulkan XR image dimensions and array layer count must be positive");
    if (!(image.usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT))
        throw JSTypeError("Vulkan XR color images require COLOR_ATTACHMENT usage");
    const auto format = textureFormat(image.format);
    const auto description = std::make_shared<VulkanXRImage>(image);
    auto texture = JSValue::hostObject(description, description.get(), imageTag);
    texture.setInternalSlot(deviceSlot, device);
    defineField(texture, "format", format);
    defineField(texture, "dimension", "2d");
    defineField(texture, "width", image.width);
    defineField(texture, "height", image.height);
    defineField(texture, "depthOrArrayLayers", image.arrayLayers);
    defineField(texture, "mipLevelCount", 1);
    defineField(texture, "sampleCount", 1);
    return texture;
}

std::shared_ptr<const VulkanXRImage> getVulkanXRImage(const JSValue& texture, const JSValue& device) {
    if (!texture.isHostObject(imageTag)) return {};
    if (!device.strictEquals(texture.getInternalSlot(deviceSlot)) || !VulkanRenderer::deviceHandles(device).device)
        throw JSTypeError("Vulkan XR image requires its original live device");
    return std::static_pointer_cast<const VulkanXRImage>(texture.hostPayload(imageTag));
}
