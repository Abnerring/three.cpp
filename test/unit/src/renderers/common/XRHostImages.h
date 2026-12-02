#pragma once

#include "renderers/VulkanRenderer.h"
#include "renderers/vulkan/VulkanXRImage.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <array>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

// The XR provider owns these images, the command pool and the readback buffer.
// Use its Vulkan dispatch to check the bytes that would be returned to the compositor.
class XRHostImages {
  public:
    static constexpr unsigned size = 24, layerCount = 2;
    static constexpr VkDeviceSize byteSize = size * size * layerCount * 4;
    using Bytes = std::array<unsigned char, byteSize>;
    explicit XRHostImages(VulkanDeviceHandles handles) : handles(handles) {
        try {
#ifdef _WIN32
            library = LoadLibraryW(L"vulkan-1.dll");
            if (library) address = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(library, "vkGetInstanceProcAddr"));
#else
#ifdef __APPLE__
            for (const auto* name : {"libvulkan.1.dylib", "libvulkan.dylib", "libMoltenVK.dylib"}) {
                library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
                if (library) break;
            }
#else
            library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
            if (library) address = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr"));
#endif
            if (!address || !handles.device) throw std::runtime_error("XR host could not access the Vulkan loader or device");
#define LOAD(name) name = reinterpret_cast<PFN_##name>(address(handles.instance, #name)); if (!name) throw std::runtime_error(#name)
            LOAD(vkGetPhysicalDeviceMemoryProperties);
            LOAD(vkCreateImage); LOAD(vkGetImageMemoryRequirements); LOAD(vkBindImageMemory);
            LOAD(vkCreateBuffer); LOAD(vkGetBufferMemoryRequirements); LOAD(vkBindBufferMemory);
            LOAD(vkAllocateMemory); LOAD(vkFreeMemory); LOAD(vkDestroyBuffer); LOAD(vkDestroyImage);
            LOAD(vkCreateCommandPool); LOAD(vkDestroyCommandPool); LOAD(vkAllocateCommandBuffers);
            LOAD(vkResetCommandBuffer); LOAD(vkBeginCommandBuffer); LOAD(vkEndCommandBuffer);
            LOAD(vkCmdPipelineBarrier); LOAD(vkCmdClearColorImage); LOAD(vkCmdCopyImageToBuffer);
            LOAD(vkQueueSubmit); LOAD(vkQueueWaitIdle); LOAD(vkMapMemory); LOAD(vkUnmapMemory);
            LOAD(vkInvalidateMappedMemoryRanges);
#undef LOAD
            initialize();
        } catch (...) {
            cleanup();
            throw;
        }
    }
    XRHostImages(const XRHostImages&) = delete;
    XRHostImages& operator=(const XRHostImages&) = delete;
    ~XRHostImages() { cleanup(); }

    VulkanXRImage description(unsigned index) const {
        return {images.at(index), VK_FORMAT_R8G8B8A8_UNORM, size, size, layerCount};
    }

    Bytes read(unsigned index) {
        const auto image = images.at(index);
        begin();
        barrier(image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layerCount};
        copy.imageExtent = {size, size, 1};
        vkCmdCopyImageToBuffer(command, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
        barrier(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
        submit();
        void* mapped = nullptr;
        check(vkMapMemory(handles.device, bufferMemory, 0, VK_WHOLE_SIZE, 0, &mapped), "map readback");
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
        range.memory = bufferMemory;
        range.size = VK_WHOLE_SIZE;
        const auto status = vkInvalidateMappedMemoryRanges(handles.device, 1, &range);
        Bytes bytes{};
        if (status == VK_SUCCESS) std::memcpy(bytes.data(), mapped, bytes.size());
        vkUnmapMemory(handles.device, bufferMemory);
        check(status, "invalidate readback");
        return bytes;
    }
  private:
    VulkanDeviceHandles handles;
#ifdef _WIN32
    HMODULE library = nullptr;
#else
    void* library = nullptr;
#endif
    PFN_vkGetInstanceProcAddr address = nullptr;
#define PROC(name) PFN_##name name = nullptr
    PROC(vkGetPhysicalDeviceMemoryProperties);
    PROC(vkCreateImage); PROC(vkGetImageMemoryRequirements); PROC(vkBindImageMemory);
    PROC(vkCreateBuffer); PROC(vkGetBufferMemoryRequirements); PROC(vkBindBufferMemory);
    PROC(vkAllocateMemory); PROC(vkFreeMemory); PROC(vkDestroyBuffer); PROC(vkDestroyImage);
    PROC(vkCreateCommandPool); PROC(vkDestroyCommandPool); PROC(vkAllocateCommandBuffers);
    PROC(vkResetCommandBuffer); PROC(vkBeginCommandBuffer); PROC(vkEndCommandBuffer);
    PROC(vkCmdPipelineBarrier); PROC(vkCmdClearColorImage); PROC(vkCmdCopyImageToBuffer);
    PROC(vkQueueSubmit); PROC(vkQueueWaitIdle); PROC(vkMapMemory); PROC(vkUnmapMemory);
    PROC(vkInvalidateMappedMemoryRanges);
#undef PROC
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
    std::array<VkImage, 2> images{};
    std::array<VkDeviceMemory, 2> memory{};
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory bufferMemory = VK_NULL_HANDLE;

    static void check(VkResult result, const char* operation) {
        if (result != VK_SUCCESS) throw std::runtime_error(std::string(operation) + " returned " + std::to_string(result));
    }
    VkDeviceMemory allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags flags) {
        VkPhysicalDeviceMemoryProperties properties;
        vkGetPhysicalDeviceMemoryProperties(handles.physicalDevice, &properties);
        for (unsigned i = 0; i < properties.memoryTypeCount; ++i) {
            if (!(req.memoryTypeBits & (1u << i)) || (properties.memoryTypes[i].propertyFlags & flags) != flags) continue;
            VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            info.allocationSize = req.size;
            info.memoryTypeIndex = i;
            VkDeviceMemory result;
            check(vkAllocateMemory(handles.device, &info, nullptr, &result), "allocate host resource");
            return result;
        }
        throw std::runtime_error("XR host found no compatible memory");
    }
    void initialize() {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = handles.queueFamilyIndex;
        check(vkCreateCommandPool(handles.device, &poolInfo, nullptr, &pool), "create command pool");
        VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = pool;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = 1;
        check(vkAllocateCommandBuffers(handles.device, &cmdInfo, &command), "allocate command buffer");
        VkMemoryRequirements requirements{};
        VkBufferCreateInfo bufInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bufInfo.size = byteSize;
        bufInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(handles.device, &bufInfo, nullptr, &buffer), "create readback buffer");
        vkGetBufferMemoryRequirements(handles.device, buffer, &requirements);
        bufferMemory = allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
        check(vkBindBufferMemory(handles.device, buffer, bufferMemory, 0), "bind readback buffer");
        begin();
        for (unsigned i = 0; i < images.size(); ++i) {
            VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            info.imageType = VK_IMAGE_TYPE_2D;
            info.format = VK_FORMAT_R8G8B8A8_UNORM;
            info.extent = {size, size, 1};
            info.mipLevels = 1;
            info.arrayLayers = layerCount;
            info.samples = VK_SAMPLE_COUNT_1_BIT;
            info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            check(vkCreateImage(handles.device, &info, nullptr, &images[i]), "create swapchain image");
            vkGetImageMemoryRequirements(handles.device, images[i], &requirements);
            memory[i] = allocate(requirements, 0);
            check(vkBindImageMemory(handles.device, images[i], memory[i], 0), "bind swapchain image");
            barrier(images[i], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layerCount};
            const VkClearColorValue blue{{0, 0, 1, 1}};
            vkCmdClearColorImage(command, images[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &blue, 1, &all);
            barrier(images[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
        }
        submit();
    }
    void begin() {
        check(vkResetCommandBuffer(command, 0), "reset command buffer");
        VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(command, &info), "begin command buffer");
    }
    void submit() {
        check(vkEndCommandBuffer(command), "end command buffer");
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        info.commandBufferCount = 1;
        info.pCommandBuffers = &command;
        check(vkQueueSubmit(handles.queue, 1, &info, VK_NULL_HANDLE), "submit host command");
        check(vkQueueWaitIdle(handles.queue), "wait for host command");
    }
    void barrier(VkImage image, VkImageLayout before, VkImageLayout after, VkAccessFlags src, VkAccessFlags dst,
                 VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = before;
        b.newLayout = after;
        b.srcAccessMask = src;
        b.dstAccessMask = dst;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layerCount};
        vkCmdPipelineBarrier(command, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    void cleanup() {
        if (pool) vkDestroyCommandPool(handles.device, pool, nullptr);
        if (buffer) vkDestroyBuffer(handles.device, buffer, nullptr);
        if (bufferMemory) vkFreeMemory(handles.device, bufferMemory, nullptr);
        for (unsigned i = 0; i < images.size(); ++i) {
            if (images[i]) vkDestroyImage(handles.device, images[i], nullptr);
            if (memory[i]) vkFreeMemory(handles.device, memory[i], nullptr);
        }
#ifdef _WIN32
        if (library) FreeLibrary(library);
#else
        if (library) dlclose(library);
#endif
    }
};
