struct ManagedDepthResolveAttachment {
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageAspectFlags aspects = 0;
    VkExtent2D extent{};
};

struct ManagedDepthResolvePass {
    VkRenderPass renderPass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkExtent2D extent{};
};

// Fixed-function resolve accesses use the color output stage even for depth/stencil.
static constexpr VkPipelineStageFlags managedDepthResolveStages = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
    VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
static constexpr VkAccessFlags managedDepthResolveReadAccess = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
static constexpr VkAccessFlags managedDepthResolveWriteAccess = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
    VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

// Both views stay in DEPTH_STENCIL_ATTACHMENT_OPTIMAL during the pass.
// Keep their owners and the returned pass alive through the submission fence.
std::shared_ptr<ManagedDepthResolvePass> createManagedDepthResolve(
    const ManagedDepthResolveAttachment& source,
    const ManagedDepthResolveAttachment& destination,
    VkImageAspectFlags aspects) {
    constexpr auto depth = VK_IMAGE_ASPECT_DEPTH_BIT;
    constexpr auto stencil = VK_IMAGE_ASPECT_STENCIL_BIT;
    constexpr VkImageAspectFlags depthStencil = depth | stencil;
    constexpr auto sampleZero = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
    const auto sourceSamples = static_cast<std::uint32_t>(source.samples);

    if (!vkCreateRenderPass2 || !source.view || !destination.view || source.view == destination.view ||
        source.format != destination.format || sourceSamples <= 1 || (sourceSamples & (sourceSamples - 1)) ||
        destination.samples != VK_SAMPLE_COUNT_1_BIT ||
        !aspects || (aspects & ~depthStencil) || (source.aspects & aspects) != aspects ||
        (destination.aspects & aspects) != aspects)
        return {};

    VkImageAspectFlags formatAspects;
    switch (source.format) {
    case VK_FORMAT_D16_UNORM:
    case VK_FORMAT_X8_D24_UNORM_PACK32:
    case VK_FORMAT_D32_SFLOAT:
        formatAspects = depth;
        break;
    case VK_FORMAT_S8_UINT:
        formatAspects = stencil;
        break;
    case VK_FORMAT_D16_UNORM_S8_UINT:
    case VK_FORMAT_D24_UNORM_S8_UINT:
    case VK_FORMAT_D32_SFLOAT_S8_UINT:
        formatAspects = depthStencil;
        break;
    default:
        return {};
    }
    if ((aspects & formatAspects) != aspects) return {};

    const auto& properties = depthStencilResolveProperties;
    const bool resolveDepth = (aspects & depth) != 0;
    const bool resolveStencil = (aspects & stencil) != 0;
    if ((resolveDepth && !(properties.supportedDepthResolveModes & sampleZero)) ||
        (resolveStencil && !(properties.supportedStencilResolveModes & sampleZero)))
        return {};

    if (formatAspects == depthStencil && resolveDepth != resolveStencil &&
        !properties.independentResolve && !properties.independentResolveNone)
        return {};

    const VkExtent2D extent{std::min(source.extent.width, destination.extent.width),
                            std::min(source.extent.height, destination.extent.height)};
    if (!extent.width || !extent.height) return {};

    constexpr auto layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const auto describe = [&](const ManagedDepthResolveAttachment& attachment) {
        VkAttachmentDescription2 description{VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2};
        description.format = attachment.format;
        description.samples = attachment.samples;
        description.loadOp = formatAspects & depth ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        description.storeOp = formatAspects & depth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        description.stencilLoadOp = formatAspects & stencil ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        description.stencilStoreOp = formatAspects & stencil ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        description.initialLayout = description.finalLayout = layout;
        return description;
    };
    const VkAttachmentDescription2 attachments[]{describe(source), describe(destination)};
    const VkAttachmentReference2 sourceReference{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, nullptr, 0, layout, formatAspects};
    const VkAttachmentReference2 destinationReference{VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2, nullptr, 1, layout, formatAspects};
    VkSubpassDescriptionDepthStencilResolve resolve{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE};
    resolve.depthResolveMode = resolveDepth ? sampleZero : VK_RESOLVE_MODE_NONE;
    resolve.stencilResolveMode = resolveStencil ? sampleZero : VK_RESOLVE_MODE_NONE;
    resolve.pDepthStencilResolveAttachment = &destinationReference;

    VkSubpassDescription2 subpass{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2};
    subpass.pNext = &resolve;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.pDepthStencilAttachment = &sourceReference;

    VkSubpassDependency2 dependencies[2]{{VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2}, {VK_STRUCTURE_TYPE_SUBPASS_DEPENDENCY_2}};
    dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[0].dstSubpass = 0;
    dependencies[0].srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dependencies[0].dstStageMask = managedDepthResolveStages;
    dependencies[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dependencies[0].dstAccessMask = managedDepthResolveReadAccess | managedDepthResolveWriteAccess;
    dependencies[1].srcSubpass = 0;
    dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dependencies[1].srcStageMask = managedDepthResolveStages;
    dependencies[1].dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dependencies[1].srcAccessMask = managedDepthResolveWriteAccess;
    dependencies[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;

    auto pass = std::shared_ptr<ManagedDepthResolvePass>(new ManagedDepthResolvePass{}, [this](ManagedDepthResolvePass* value) {
        if (value->framebuffer) api.vkDestroyFramebuffer(device, value->framebuffer, nullptr);
        if (value->renderPass) api.vkDestroyRenderPass(device, value->renderPass, nullptr);
        delete value;
    });
    pass->extent = extent;

    VkRenderPassCreateInfo2 create{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2};
    create.attachmentCount = 2;
    create.pAttachments = attachments;
    create.subpassCount = 1;
    create.pSubpasses = &subpass;
    create.dependencyCount = 2;
    create.pDependencies = dependencies;
    check(vkCreateRenderPass2(device, &create, nullptr, &pass->renderPass), "vkCreateRenderPass2KHR(depth resolve)");

    const VkImageView views[]{source.view, destination.view};
    VkFramebufferCreateInfo framebuffer{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    framebuffer.renderPass = pass->renderPass;
    framebuffer.attachmentCount = 2;
    framebuffer.pAttachments = views;
    framebuffer.width = extent.width;
    framebuffer.height = extent.height;
    framebuffer.layers = 1;
    check(api.vkCreateFramebuffer(device, &framebuffer, nullptr, &pass->framebuffer), "vkCreateFramebuffer(depth resolve)");
    return pass;
}

void recordManagedDepthResolve(VkCommandBuffer commands, const ManagedDepthResolvePass& pass, VkRect2D area) {
    if (!area.extent.width || !area.extent.height) return;
    if (area.offset.x < 0 || area.offset.y < 0 ||
        std::uint64_t(area.offset.x) + area.extent.width > pass.extent.width ||
        std::uint64_t(area.offset.y) + area.extent.height > pass.extent.height)
        throw std::invalid_argument("Vulkan depth resolve area exceeds the framebuffer");

    VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    begin.renderPass = pass.renderPass;
    begin.framebuffer = pass.framebuffer;
    begin.renderArea = area;
    api.vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    api.vkCmdEndRenderPass(commands);
}

void recordManagedDepthCopy(VkCommandBuffer commands, const GpuTarget& source, const GpuTarget& destination,
    VkImageAspectFlags aspects, const std::array<int, 4>& sourceRect, const std::array<int, 4>& destinationRect,
    bool directCopy) {
    constexpr auto sourceLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto destinationLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto transferStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    constexpr auto shaderStages = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    constexpr auto attachmentStages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    constexpr auto attachmentAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    const auto barrier = [&](const GpuTarget& target, VkImageLayout from, VkImageLayout to,
        VkAccessFlags fromAccess, VkAccessFlags toAccess, VkPipelineStageFlags fromStage, VkPipelineStageFlags toStage) {
        managedFramebufferBarrier(target.depth.image, target.managedDepthAspects, from, to, fromAccess, toAccess,
            fromStage, toStage, target.managedDepthMip, target.managedDepthLayer, commands);
    };
    const auto idleLayout = [](const GpuTarget& target) {
        return target.managedDepthTexture ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    };
    const auto idleStage = [&](const GpuTarget& target) {
        return target.managedDepthTexture ? shaderStages : attachmentStages;
    };
    const auto idleAccess = [&](const GpuTarget& target) {
        return target.managedDepthTexture ? VkAccessFlags(VK_ACCESS_SHADER_READ_BIT) : attachmentAccess;
    };
    const auto prepare = [&](const GpuTarget& target, VkImageLayout layout, VkAccessFlags access) {
        if (target.managedDepthRenderbuffer && !target.managedDepthRenderbuffer->initialized) {
            barrier(target, VK_IMAGE_LAYOUT_UNDEFINED, destinationLayout, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, transferStage);
            const VkClearDepthStencilValue clear{reversedDepth ? 0.f : 1.f, 0};
            const VkImageSubresourceRange range{target.managedDepthAspects, 0, 1, 0, 1};
            api.vkCmdClearDepthStencilImage(commands, target.depth.image, destinationLayout, &clear, 1, &range);
            barrier(target, destinationLayout, layout, VK_ACCESS_TRANSFER_WRITE_BIT, access, transferStage, transferStage);
        } else {
            barrier(target, idleLayout(target), layout, idleAccess(target), access, idleStage(target), transferStage);
        }
    };
    prepare(source, sourceLayout, VK_ACCESS_TRANSFER_READ_BIT);
    prepare(destination, destinationLayout, VK_ACCESS_TRANSFER_WRITE_BIT);
    for (const auto aspect : {VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
        if (!(aspects & aspect)) continue;
        const VkImageSubresourceLayers src{aspect, source.managedDepthMip, source.managedDepthLayer, 1};
        const VkImageSubresourceLayers dst{aspect, destination.managedDepthMip, destination.managedDepthLayer, 1};
        if (directCopy) {
            VkImageCopy copy{};
            copy.srcSubresource = src;
            copy.dstSubresource = dst;
            copy.srcOffset = {std::min(sourceRect[0], sourceRect[2]), std::min(sourceRect[1], sourceRect[3]), 0};
            copy.dstOffset = {std::min(destinationRect[0], destinationRect[2]), std::min(destinationRect[1], destinationRect[3]), 0};
            copy.extent = {std::uint32_t(std::abs(sourceRect[2] - sourceRect[0])),
                std::uint32_t(std::abs(sourceRect[3] - sourceRect[1])), 1};
            api.vkCmdCopyImage(commands, source.depth.image, sourceLayout, destination.depth.image, destinationLayout, 1, &copy);
        } else {
            VkImageBlit blit{};
            blit.srcSubresource = src;
            blit.dstSubresource = dst;
            blit.srcOffsets[0] = {sourceRect[0], sourceRect[1], 0};
            blit.srcOffsets[1] = {sourceRect[2], sourceRect[3], 1};
            blit.dstOffsets[0] = {destinationRect[0], destinationRect[1], 0};
            blit.dstOffsets[1] = {destinationRect[2], destinationRect[3], 1};
            api.vkCmdBlitImage(commands, source.depth.image, sourceLayout, destination.depth.image, destinationLayout, 1, &blit, VK_FILTER_NEAREST);
        }
    }
    barrier(source, sourceLayout, idleLayout(source), VK_ACCESS_TRANSFER_READ_BIT,
        idleAccess(source), transferStage, idleStage(source));
    barrier(destination, destinationLayout, idleLayout(destination), VK_ACCESS_TRANSFER_WRITE_BIT,
        idleAccess(destination), transferStage, idleStage(destination));
}
