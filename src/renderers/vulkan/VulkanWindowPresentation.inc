static bool hasExtension(const std::vector<VkExtensionProperties>& extensions, const char* name) {
    return std::ranges::any_of(extensions, [&](const auto& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

template <typename T, typename Enumerate>
static std::vector<T> enumerateVulkanList(Enumerate enumerate, const char* operation) {
    std::vector<T> values;
    for (;;) {
        std::uint32_t count = 0;
        check(enumerate(&count, nullptr), operation);
        if (!count) return {};
        values.resize(count);
        const auto result = enumerate(&count, values.data());
        if (result == VK_INCOMPLETE) continue;
        check(result, operation);
        values.resize(count);
        return values;
    }
}

std::vector<VkExtensionProperties> enumerateDeviceExtensions(VkPhysicalDevice candidate) {
    return enumerateVulkanList<VkExtensionProperties>([&](auto count, auto properties) {
        return api.vkEnumerateDeviceExtensionProperties(candidate, nullptr, count, properties);
    }, "vkEnumerateDeviceExtensionProperties");
}

#ifdef _WIN32
void configureWindow(void* handle, std::vector<const char*>& extensions) {
    if (!handle) return;
    presentation.window = static_cast<HWND>(handle);
    if (!IsWindow(presentation.window)) throw std::invalid_argument("Vulkan presentation requires a valid HWND");
    const auto available = enumerateVulkanList<VkExtensionProperties>([&](auto count, auto properties) {
        return api.vkEnumerateInstanceExtensionProperties(nullptr, count, properties);
    }, "vkEnumerateInstanceExtensionProperties");
    for (const auto* name : {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME}) {
        if (!hasExtension(available, name)) throw std::runtime_error(std::string("Missing ") + name);
        extensions.push_back(name);
    }
    if (hasExtension(available, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) {
        presentation.maintenanceKHR = hasExtension(available, VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        presentation.maintenanceEXT = hasExtension(available, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        if (presentation.maintenanceKHR || presentation.maintenanceEXT) {
            extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
            if (presentation.maintenanceKHR) extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
            if (presentation.maintenanceEXT) extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        }
    }
}

void createWindowSurface() {
    auto& window = presentation;
    const auto load = [&](auto& entry, const char* name) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(api.vkGetInstanceProcAddr(instance, name));
        if (!entry) throw std::runtime_error(std::string("Missing ") + name);
    };
    load(window.createSurface, "vkCreateWin32SurfaceKHR");
    load(window.destroySurface, "vkDestroySurfaceKHR");
    load(window.getSupport, "vkGetPhysicalDeviceSurfaceSupportKHR");
    load(window.getCapabilities, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    load(window.getFormats, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    VkWin32SurfaceCreateInfoKHR create{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    create.hwnd = window.window;
    create.hinstance = reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(window.window, GWLP_HINSTANCE));
    check(window.createSurface(instance, &create, nullptr, &window.surface), "vkCreateWin32SurfaceKHR");
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> windowQueueFamilies(
    VkPhysicalDevice candidate, const std::vector<VkQueueFamilyProperties>& families) {
    if (!hasExtension(enumerateDeviceExtensions(candidate), VK_KHR_SWAPCHAIN_EXTENSION_NAME)) return {};
    std::optional<std::uint32_t> graphics, computeGraphics, present, combined;
    for (std::uint32_t i = 0; i < families.size(); ++i) {
        if (!families[i].queueCount) continue;
        VkBool32 supported = VK_FALSE;
        check(presentation.getSupport(candidate, i, presentation.surface, &supported),
            "vkGetPhysicalDeviceSurfaceSupportKHR");
        const bool draws = (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
        const bool computes = (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0;
        if (draws && computes && supported) return std::pair{i, i};
        if (draws && computes && !computeGraphics) computeGraphics = i;
        if (draws && supported && !combined) combined = i;
        if (draws && !graphics) graphics = i;
        if (supported && !present) present = i;
    }
    if (computeGraphics && present) return std::pair{*computeGraphics, *present};
    if (combined) return std::pair{*combined, *combined};
    if (graphics && present) return std::pair{*graphics, *present};
    return {};
}

void initializeWindowDevice(const VkCommandBufferAllocateInfo& commandAllocate) {
    auto& window = presentation;
    const auto load = [&](auto& entry, const char* name) {
        entry = reinterpret_cast<std::remove_reference_t<decltype(entry)>>(api.vkGetDeviceProcAddr(device, name));
        if (!entry) throw std::runtime_error(std::string("Missing ") + name);
    };
    load(window.createSwapchain, "vkCreateSwapchainKHR");
    load(window.destroySwapchain, "vkDestroySwapchainKHR");
    load(window.getImages, "vkGetSwapchainImagesKHR");
    load(window.acquireNextImage, "vkAcquireNextImageKHR");
    load(window.queuePresent, "vkQueuePresentKHR");
    api.vkGetDeviceQueue(device, window.queueFamily, 0, &window.queue);
    check(api.vkAllocateCommandBuffers(device, &commandAllocate, &window.commands),
        "vkAllocateCommandBuffers(present)");
    const VkFenceCreateInfo fenceCreate{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    check(api.vkCreateFence(device, &fenceCreate, nullptr, &window.copyFence), "vkCreateFence(present copy)");
    const VkSemaphoreCreateInfo semaphoreCreate{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    check(api.vkCreateSemaphore(device, &semaphoreCreate, nullptr, &window.acquired), "vkCreateSemaphore(acquire)");
}

void destroyWindowSwapchain() {
    auto& window = presentation;
    for (auto& image : window.images) {
        // A present fence covers use of the image's wait semaphore by the window system.
        if (image.presented && image.presentFence)
            api.vkWaitForFences(device, 1, &image.presentFence, VK_TRUE, UINT64_MAX);
        if (image.presentFence) api.vkDestroyFence(device, image.presentFence, nullptr);
        if (image.ready) api.vkDestroySemaphore(device, image.ready, nullptr);
    }
    window.images.clear();
    destroyImage(presentConversionImage);
    if (window.swapchain) window.destroySwapchain(device, window.swapchain, nullptr);
    window.swapchain = VK_NULL_HANDLE;
}

static VkFormat windowTransferFormat(VkFormat format) {
    if (format == VK_FORMAT_R8G8B8A8_SRGB) return VK_FORMAT_R8G8B8A8_UNORM;
    if (format == VK_FORMAT_B8G8R8A8_SRGB) return VK_FORMAT_B8G8R8A8_UNORM;
    return format;
}

VkSurfaceFormatKHR chooseWindowFormat() {
    const auto& window = presentation;
    const auto formats = enumerateVulkanList<VkSurfaceFormatKHR>([&](auto count, auto available) {
        return window.getFormats(physicalDevice, window.surface, count, available);
    }, "vkGetPhysicalDeviceSurfaceFormatsKHR");
    for (const auto preferred : {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8A8_UNORM,
                                 VK_FORMAT_R8G8B8A8_SRGB, VK_FORMAT_B8G8R8A8_SRGB}) {
        const auto match = std::ranges::find_if(formats, [&](const auto& format) {
            return (format.format == preferred || format.format == VK_FORMAT_UNDEFINED) &&
                   format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        });
        if (match != formats.end()) return {preferred, match->colorSpace};
    }
    throw std::runtime_error("No sRGB nonlinear RGBA8 or BGRA8 format for the Win32 surface");
}

void createWindowSwapchain(const VkSurfaceCapabilitiesKHR& capabilities, VkExtent2D extent) {
    auto& window = presentation;
    if (window.swapchain) {
        check(api.vkDeviceWaitIdle(device), "vkDeviceWaitIdle(swapchain recreation)");
        destroyWindowSwapchain();
    }
    if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        throw std::runtime_error("The Win32 swapchain does not support transfer destinations");
    const auto format = chooseWindowFormat();
    VkSwapchainCreateInfoKHR create{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    create.surface = window.surface;
    create.minImageCount = capabilities.minImageCount;
    if (!capabilities.maxImageCount || create.minImageCount < capabilities.maxImageCount) ++create.minImageCount;
    create.imageFormat = format.format;
    create.imageColorSpace = format.colorSpace;
    create.imageExtent = extent;
    create.imageArrayLayers = 1;
    create.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const std::uint32_t queueFamilies[] = {queueFamily, window.queueFamily};
    create.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (queueFamily != window.queueFamily) {
        create.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        create.queueFamilyIndexCount = 2;
        create.pQueueFamilyIndices = queueFamilies;
    }
    create.preTransform = capabilities.currentTransform;
    for (const auto alpha : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                             VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR}) {
        if (capabilities.supportedCompositeAlpha & alpha) {
            create.compositeAlpha = alpha;
            break;
        }
    }
    create.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    create.clipped = VK_TRUE;
    check(window.createSwapchain(device, &create, nullptr, &window.swapchain), "vkCreateSwapchainKHR");
    try {
        const auto images = enumerateVulkanList<VkImage>([&](auto count, auto available) {
            return window.getImages(device, window.swapchain, count, available);
        }, "vkGetSwapchainImagesKHR");
        if (images.empty()) throw std::runtime_error("The Win32 swapchain returned no images");
        window.images.resize(images.size());
        const VkSemaphoreCreateInfo semaphoreCreate{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        const VkFenceCreateInfo fenceCreate{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (std::size_t i = 0; i < images.size(); ++i) {
            auto& image = window.images[i];
            image.image = images[i];
            check(api.vkCreateSemaphore(device, &semaphoreCreate, nullptr, &image.ready), "vkCreateSemaphore(present)");
            if (window.presentFences)
                check(api.vkCreateFence(device, &fenceCreate, nullptr, &image.presentFence), "vkCreateFence(present)");
        }
    } catch (...) {
        destroyWindowSwapchain();
        throw;
    }
    window.format = format;
    window.extent = extent;
    window.needsRecreation = false;
}

bool updateWindowSwapchain() {
    auto& window = presentation;
    RECT rect{};
    if (IsIconic(window.window) || !GetClientRect(window.window, &rect) ||
        rect.right <= rect.left || rect.bottom <= rect.top) return false;
    VkSurfaceCapabilitiesKHR capabilities{};
    const auto result = window.getCapabilities(physicalDevice, window.surface, &capabilities);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) return false;
    check(result, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    auto extent = capabilities.currentExtent;
    if (extent.width == std::numeric_limits<std::uint32_t>::max()) {
        extent.width = std::clamp(static_cast<std::uint32_t>(rect.right - rect.left),
            capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(static_cast<std::uint32_t>(rect.bottom - rect.top),
            capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }
    if (!extent.width || !extent.height) return false;
    if (window.swapchain && !window.needsRecreation &&
        window.extent.width == extent.width && window.extent.height == extent.height) return true;
    createWindowSwapchain(capabilities, extent);
    return true;
}

void prepareWindowCopy(const GpuTarget& source) {
    const auto& window = presentation;
    const auto transferFormat = windowTransferFormat(window.format.format);
    const bool needsBlit = source.colorFormat != transferFormat ||
        source.width != window.extent.width || source.height != window.extent.height;
    if (!needsBlit) return;
    VkFormatProperties srcProperties{}, dstProperties{};
    api.vkGetPhysicalDeviceFormatProperties(physicalDevice, source.colorFormat, &srcProperties);
    api.vkGetPhysicalDeviceFormatProperties(physicalDevice, transferFormat, &dstProperties);
    if (!(srcProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
        !(dstProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
        throw std::runtime_error("Vulkan cannot blit the default color buffer to the Win32 swapchain format");
    if (transferFormat != window.format.format && !presentConversionImage.image) {
        createImage(presentConversionImage, transferFormat,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
            1, window.extent.width, window.extent.height, VK_SAMPLE_COUNT_1_BIT, false);
    }
}

void recordWindowCopy(const GpuTarget& source, VkImage destination) {
    const auto& window = presentation;
    const auto commands = window.commands;
    constexpr auto aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    constexpr auto srcLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto dstLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    constexpr auto read = VK_ACCESS_TRANSFER_READ_BIT;
    constexpr auto write = VK_ACCESS_TRANSFER_WRITE_BIT;
    constexpr auto attachmentLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    constexpr auto attachmentAccess = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
    constexpr auto attachmentStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const auto barrier = [&](VkImage image, VkImageLayout before, VkImageLayout after, VkAccessFlags fromAccess,
                             VkAccessFlags toAccess, VkPipelineStageFlags fromStage, VkPipelineStageFlags toStage) {
        managedFramebufferBarrier(image, aspect, before, after, fromAccess, toAccess,
            fromStage, toStage, 0, 0, commands);
    };
    barrier(destination, VK_IMAGE_LAYOUT_UNDEFINED, dstLayout, 0, write, transfer, transfer);
    barrier(source.color.image, attachmentLayout, srcLayout, attachmentAccess, read, attachmentStage, transfer);
    constexpr VkImageSubresourceLayers layers{aspect, 0, 0, 1};
    const VkImageCopy copy{layers, {}, layers, {}, {window.extent.width, window.extent.height, 1}};
    const auto transferFormat = windowTransferFormat(window.format.format);
    if (source.colorFormat == transferFormat && source.width == window.extent.width &&
        source.height == window.extent.height) {
        api.vkCmdCopyImage(commands, source.color.image, srcLayout, destination, dstLayout, 1, &copy);
    } else {
        // The default framebuffer contains the renderer's final encoded bytes.
        // Blit to UNORM first if the swapchain format would apply sRGB encoding.
        const auto conversion = transferFormat != window.format.format ? presentConversionImage.image : VK_NULL_HANDLE;
        if (conversion) barrier(conversion, VK_IMAGE_LAYOUT_UNDEFINED, dstLayout, 0, write, transfer, transfer);
        VkImageBlit blit{};
        blit.srcSubresource = blit.dstSubresource = layers;
        blit.srcOffsets[1] = {std::int32_t(source.width), std::int32_t(source.height), 1};
        blit.dstOffsets[1] = {std::int32_t(window.extent.width), std::int32_t(window.extent.height), 1};
        api.vkCmdBlitImage(commands, source.color.image, srcLayout, conversion ? conversion : destination,
            dstLayout, 1, &blit, VK_FILTER_NEAREST);
        if (conversion) {
            barrier(conversion, dstLayout, srcLayout, write, read, transfer, transfer);
            api.vkCmdCopyImage(commands, conversion, srcLayout, destination, dstLayout, 1, &copy);
        }
    }
    barrier(source.color.image, srcLayout, attachmentLayout, read, attachmentAccess, transfer, attachmentStage);
    barrier(destination, dstLayout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, write, 0, transfer,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
}

bool presentWindowFrame() {
    auto& window = presentation;
    if (!window.window) return false;
    if (rendering || recording) throw std::logic_error("Present after completing all draw calls");
    if (GetCurrentThreadId() != GetWindowThreadProcessId(window.window, nullptr)) {
        if (!IsWindow(window.window)) return false;
        throw std::logic_error("Vulkan presentation must run on the Win32 window thread");
    }
    auto source = active;
    if (source && source->managedAttachment) source = managedScreenTarget;
    else if (activeKey) source = screenTarget;
    if (!source || (!(source->initializedLayers & 1u) && !source->screenColorInitialized)) return false;

    if (!updateWindowSwapchain()) return false;
    prepareWindowCopy(*source);
    std::uint32_t index = 0;
    // A bounded acquire also covers a minimization race with another window event.
    constexpr std::uint64_t acquireTimeoutNs = 100'000'000;
    const auto acquired = window.acquireNextImage(device, window.swapchain, acquireTimeoutNs,
        window.acquired, VK_NULL_HANDLE, &index);
    if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
        window.needsRecreation = true;
        return false;
    }
    if (acquired == VK_TIMEOUT || acquired == VK_NOT_READY) return false;
    if (acquired != VK_SUBOPTIMAL_KHR) check(acquired, "vkAcquireNextImageKHR");
    auto& image = window.images.at(index);
    if (image.presented && image.presentFence) {
        check(api.vkWaitForFences(device, 1, &image.presentFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(present)");
        check(api.vkResetFences(device, 1, &image.presentFence), "vkResetFences(present)");
        image.presented = false;
    }
    check(api.vkResetCommandBuffer(window.commands, 0), "vkResetCommandBuffer(present)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(window.commands, &begin), "vkBeginCommandBuffer(present)");
    recordWindowCopy(*source, image.image);
    check(api.vkEndCommandBuffer(window.commands), "vkEndCommandBuffer(present)");
    check(api.vkResetFences(device, 1, &window.copyFence), "vkResetFences(present copy)");
    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &window.acquired;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &window.commands;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &image.ready;
    check(api.vkQueueSubmit(queue, 1, &submit, window.copyFence), "vkQueueSubmit(present copy)");
    // Completion of this wait allows the next frame to reuse the acquire semaphore,
    // the copy command buffer, and the default framebuffer.
    check(api.vkWaitForFences(device, 1, &window.copyFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(present copy)");
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &image.ready;
    present.swapchainCount = 1;
    present.pSwapchains = &window.swapchain;
    present.pImageIndices = &index;
    VkSwapchainPresentFenceInfoKHR fences{VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR};
    if (image.presentFence) {
        fences.swapchainCount = 1;
        fences.pFences = &image.presentFence;
        present.pNext = &fences;
    }
    const auto result = window.queuePresent(window.queue, &present);
    // WSI still enqueues synchronization when it rejects a presentation for an outdated or lost surface.
    image.presented = result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR ||
        result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_SURFACE_LOST_KHR;
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        window.needsRecreation = true;
        return false;
    }
    if (result != VK_SUBOPTIMAL_KHR) check(result, "vkQueuePresentKHR");
    window.needsRecreation = acquired == VK_SUBOPTIMAL_KHR || result == VK_SUBOPTIMAL_KHR;
    return true;
}
#else
bool presentWindowFrame() { return false; }
#endif
