// Included after the native framebuffer transfer helpers.
std::uint32_t copyManagedFramebufferToTexture(const VulkanTextureCommands::CopyTexSubImage& copy) {
    constexpr std::uint32_t invalidOperation = 0x0502;
    const auto storage = std::dynamic_pointer_cast<ManagedTextureStorage>(copy.destination);
    if (!storage || !storage->resource || managedTextureTarget(copy.target) != storage->shape.target ||
        managedTextureAspect(storage->config.format) != VK_IMAGE_ASPECT_COLOR_BIT)
        return invalidOperation;

    ManagedTransferColor destination;
    destination.texture = storage->resource;
    destination.image = destination.texture->image.image;
    destination.format = storage->config.format;
    destination.mip = std::uint32_t(copy.level);
    const bool destinationVolume = storage->shape.target == 0x806f;
    const int destinationZ = destinationVolume ? copy.zOffset : 0;
    if (storage->shape.target == 0x8513) destination.layer = copy.target - 0x8515;
    if (storage->shape.target == 0x8c1a) destination.layer = std::uint32_t(copy.zOffset);
    if (!storage->isDefined(destination.layer, destination.mip)) return invalidOperation;

    ManagedTransferColor source;
    int sourceZ = 0;
    std::shared_ptr<GpuTarget> screen;
    if (!copy.read) {
        if (copy.readBuffer != 0x0405) return invalidOperation; // GL_BACK
        screen = managedTransferScreen();
        if (screen) source = managedScreenColor(*screen);
    } else if (const auto framebuffer = std::dynamic_pointer_cast<ManagedFramebufferStorage>(copy.read)) {
        if (const auto* attachment = framebuffer->color(copy.readBuffer)) {
            const auto& texture = attachment->texture;
            if (texture && texture->shape.target == 0x806f) {
                // Vulkan addresses a 3D slice by z within a single mip subresource.
                source.texture = texture->resource;
                source.image = source.texture->image.image;
                source.format = texture->config.format;
                source.mip = std::uint32_t(attachment->level);
                source.width = std::max(1u, texture->config.width >> source.mip);
                source.height = std::max(1u, texture->config.height >> source.mip);
                sourceZ = attachment->layer;
            } else {
                source = managedTransferColor(*attachment);
            }
        }
    }
    if (!source.image || source.samples != VK_SAMPLE_COUNT_1_BIT ||
        managedColorType(source.format) != managedColorType(destination.format))
        return invalidOperation;

    const bool sameSubresource = source.image == destination.image &&
        source.mip == destination.mip && source.layer == destination.layer;
    if (sameSubresource && sourceZ == destinationZ) return invalidOperation;

    // Read coordinates may be outside the framebuffer. Corresponding
    // destination texels are left untouched, including with negative x or y.
    const std::int64_t left = std::max<std::int64_t>(0, copy.x);
    const std::int64_t bottom = std::max<std::int64_t>(0, copy.y);
    const std::int64_t right = std::min<std::int64_t>(source.width, std::int64_t(copy.x) + copy.width);
    const std::int64_t top = std::min<std::int64_t>(source.height, std::int64_t(copy.y) + copy.height);
    if (right <= left || top <= bottom) return 0;
    const auto width = std::uint32_t(right - left);
    const auto height = std::uint32_t(top - bottom);
    const VkOffset3D from{int(left), source.screen ? int(source.height - bottom) : int(bottom), sourceZ};
    const VkOffset3D to{int(copy.xOffset + left - copy.x), int(copy.yOffset + bottom - copy.y), destinationZ};
    const bool direct = !source.screen && source.format == destination.format;
    if (!direct) {
        VkFormatProperties sourceFeatures{}, destinationFeatures{};
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice, source.format, &sourceFeatures);
        api.vkGetPhysicalDeviceFormatProperties(physicalDevice, destination.format, &destinationFeatures);
        if (!(sourceFeatures.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
            !(destinationFeatures.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT))
            return invalidOperation;
    }

    if (recording) endFrame();
    const auto commands = textureCommandBuffer;
    check(api.vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer(framebuffer texture copy)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(framebuffer texture copy)");

    const auto readLayout = sameSubresource ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    const auto writeLayout = sameSubresource ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto transferRead = VK_ACCESS_TRANSFER_READ_BIT;
    constexpr auto transferWrite = VK_ACCESS_TRANSFER_WRITE_BIT;
    if (sameSubresource) {
        prepareManagedTransferColor(commands, source, readLayout, transferRead | transferWrite);
    } else {
        if (screen && !(screen->initializedLayers & 1u)) {
            // Materialize the default framebuffer's initial color for this read.
            // Leaving initializedLayers alone lets its first render initialize depth.
            managedTransferColorBarrier(commands, source, VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, transferWrite,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, managedTransferStage);
            VkClearColorValue zero{};
            zero.float32[3] = managedAlpha ? 0.f : 1.f;
            const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            api.vkCmdClearColorImage(commands, source.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
            managedTransferColorBarrier(commands, source, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                readLayout, transferWrite, transferRead, managedTransferStage, managedTransferStage);
        } else {
            prepareManagedTransferColor(commands, source, readLayout, transferRead);
        }
        prepareManagedTransferColor(commands, destination, writeLayout, transferWrite);
    }

    if (direct) {
        const VkImageCopy region{source.subresource(), from, destination.subresource(), to, {width, height, 1}};
        api.vkCmdCopyImage(commands, source.image, readLayout, destination.image, writeLayout, 1, &region);
    } else {
        VkImageBlit region{};
        region.srcSubresource = source.subresource();
        region.dstSubresource = destination.subresource();
        region.srcOffsets[0] = from;
        region.srcOffsets[1] = {int(right), source.screen ? int(source.height - top) : int(top), sourceZ + 1};
        region.dstOffsets[0] = to;
        region.dstOffsets[1] = {to.x + int(width), to.y + int(height), destinationZ + 1};
        api.vkCmdBlitImage(commands, source.image, readLayout, destination.image, writeLayout, 1, &region, VK_FILTER_NEAREST);
    }

    if (sameSubresource) {
        restoreManagedTransferColor(commands, source, readLayout, transferRead | transferWrite);
    } else {
        restoreManagedTransferColor(commands, destination, writeLayout, transferWrite);
        restoreManagedTransferColor(commands, source, readLayout, transferRead);
    }
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(framebuffer texture copy)");
    check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(framebuffer texture copy)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(framebuffer texture copy)");
    check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX),
        "vkWaitForFences(framebuffer texture copy)");
    if (source.renderbuffer) source.renderbuffer->initialized = true;
    return 0;
}
