// Included inside VulkanRenderer::Impl after the native texture/buffer helpers.
// Source GL draw commands supply already committed native program/fixed state.
// Node draw commands translate their material and MRT blend states here.
struct ManagedProgramGpu {
    std::weak_ptr<VulkanProgramCommands::LinkedProgram> owner;
    std::uint64_t generation = 0;
    std::unique_ptr<VulkanShaderModules> modules;
    std::unique_ptr<VulkanPipelineLayout> layout;
    std::unordered_map<std::string, VkPipeline> pipelines;
    struct Uniform {
        std::vector<std::byte> bytes;
        BufferRef resource;
    };
    std::map<VulkanProgramUniforms::Key, Uniform> uniforms;
};
struct ManagedProgramDrawSnapshot {
    struct StorageImage {
        TextureRef texture;
        VkImageView view = VK_NULL_HANDLE;
    };

    std::shared_ptr<VulkanProgramCommands::LinkedProgram> program;
    PipelineState state;
    int side = FrontSide;
    bool frontFaceCW = false, reversed = false, nodeCoordinates = false;
    bool invalidSampling = false;
    std::uint32_t firstInstance = 0;
    std::map<VulkanProgramUniforms::Key, std::vector<std::byte>> blocks;
    std::map<VulkanProgramUniforms::Key, std::vector<TextureRef>> samplers;
    std::map<VulkanProgramUniforms::Key, BufferRef> storage;
    std::map<VulkanProgramUniforms::Key, StorageImage> storageImages;
    std::vector<VkPipelineColorBlendAttachmentState> nodeBlends;
    std::optional<VkStencilOpState> nodeStencil;
};
struct ManagedProgramPrepared {
    std::shared_ptr<VulkanProgramCommands::LinkedProgram> program;
    std::shared_ptr<ManagedProgramGpu> gpu;
    std::vector<BufferRef> buffers;
    std::vector<TextureRef> textures;
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> descriptors;

    void retainNodeBuffers() {
        for (const auto& buffer : buffers) ++buffer->pendingNodeDrawUses;
        retainedNodeBuffers = true;
    }
    ~ManagedProgramPrepared() {
        if (retainedNodeBuffers)
            for (const auto& buffer : buffers) --buffer->pendingNodeDrawUses;
    }

private:
    bool retainedNodeBuffers = false;
};
std::vector<std::shared_ptr<ManagedProgramGpu>> managedProgramGpus;
std::vector<std::shared_ptr<ManagedProgramPrepared>> managedProgramPrepared;
struct NodeGraphicsPipeline {
    std::vector<std::uint32_t> vertex, fragment;
    std::string vertexEntry, fragmentEntry;
    std::shared_ptr<ManagedProgramGpu> gpu;
    RendererUsers users;
};
std::vector<NodeGraphicsPipeline> nodeGraphicsPipelines;
struct ManagedStencilClearGpu {
    std::unique_ptr<VulkanShaderModules> modules;
    std::unique_ptr<VulkanPipelineLayout> layout;
    std::unordered_map<VkRenderPass, VkPipeline> pipelines;
    PFN_vkCmdSetStencilWriteMask setWriteMask = nullptr;
    PFN_vkCmdSetStencilReference setReference = nullptr;
};
std::unique_ptr<ManagedStencilClearGpu> managedStencilClearGpu;

std::size_t managedColorOutputCount() const {
    return active->managedAttachment ? active->managedColors.size() : 1;
}

VkFormat managedColorOutputFormat(std::size_t location) const {
    if (active->managedAttachment) return active->managedColors[location].format;
    return managedFramebufferColorOutput ? active->colorFormat : VK_FORMAT_UNDEFINED;
}

void clearManagedProgramFrame() {
    // Only after every submission using these descriptors/resources has finished.
    managedProgramPrepared.clear();
    std::erase_if(managedProgramGpus, [](const auto& gpu) { return gpu->owner.expired(); });
}
void resetManagedProgramDraw() {
    // Impl must wait for the device, then call this before destroying the device.
    managedProgramPrepared.clear();
    managedProgramGpus.clear();
    nodeGraphicsPipelines.clear();
    if (managedStencilClearGpu) {
        for (const auto& [renderPass, pipeline] : managedStencilClearGpu->pipelines)
            api.vkDestroyPipeline(device, pipeline, nullptr);
        managedStencilClearGpu.reset();
    }
}
ManagedStencilClearGpu& stencilClearResources() {
    if (managedStencilClearGpu) return *managedStencilClearGpu;
    const auto vertWords = readShader("stencil_clear.vert.spv");
    const auto fragWords = readShader("stencil_clear.frag.spv");
    auto gpu = std::make_unique<ManagedStencilClearGpu>();
    gpu->setWriteMask = reinterpret_cast<PFN_vkCmdSetStencilWriteMask>(
        api.vkGetDeviceProcAddr(device, "vkCmdSetStencilWriteMask"));
    gpu->setReference = reinterpret_cast<PFN_vkCmdSetStencilReference>(
        api.vkGetDeviceProcAddr(device, "vkCmdSetStencilReference"));
    if (!gpu->setWriteMask || !gpu->setReference)
        throw std::logic_error("Vulkan stencil clear dynamic state is unavailable");
    const VulkanShaderModules::Stage stages[]{{vertWords, "main"}, {fragWords, "main"}};
    gpu->modules = std::make_unique<VulkanShaderModules>(device,
        VulkanShaderModules::Dispatch{api.vkCreateShaderModule, api.vkDestroyShaderModule}, stages);
    VkPhysicalDeviceProperties properties{};
    api.vkGetPhysicalDeviceProperties(physicalDevice, &properties);
    gpu->layout = std::make_unique<VulkanPipelineLayout>(device,
        VulkanPipelineLayout::Dispatch{api.vkCreateDescriptorSetLayout, api.vkDestroyDescriptorSetLayout,
            api.vkCreatePipelineLayout, api.vkDestroyPipelineLayout},
        gpu->modules->interfaces(), properties.limits, VulkanPipelineLayout::DescriptorCounts{}, 1);
    managedStencilClearGpu = std::move(gpu);
    return *managedStencilClearGpu;
}
VkPipeline stencilClearPipeline(ManagedStencilClearGpu& gpu) {
    const auto renderPass = activeRenderPass();
    if (const auto found = gpu.pipelines.find(renderPass); found != gpu.pipelines.end()) return found->second;
    const auto stages = gpu.modules->pipelineStages();
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = active->samples;
    VkPipelineDepthStencilStateCreateInfo depthStencil{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depthStencil.stencilTestEnable = VK_TRUE;
    depthStencil.front = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_ALWAYS, ~0u, 0, 0};
    depthStencil.back = depthStencil.front;
    const std::vector<VkPipelineColorBlendAttachmentState> blends(managedColorOutputCount());
    VkPipelineColorBlendStateCreateInfo color{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    color.attachmentCount = std::uint32_t(blends.size());
    color.pAttachments = blends.data();
    constexpr VkDynamicState states[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = std::size(states);
    dynamic.pDynamicStates = states;
    VkGraphicsPipelineCreateInfo create{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    create.stageCount = std::uint32_t(stages.size());
    create.pStages = stages.data();
    create.pVertexInputState = &vertex;
    create.pInputAssemblyState = &assembly;
    create.pViewportState = &viewport;
    create.pRasterizationState = &raster;
    create.pMultisampleState = &multisample;
    create.pDepthStencilState = &depthStencil;
    create.pColorBlendState = &color;
    create.pDynamicState = &dynamic;
    create.layout = gpu.layout->handle();
    create.renderPass = renderPass;
    VkPipeline pipeline = VK_NULL_HANDLE;
    check(api.vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &create, nullptr, &pipeline),
        "vkCreateGraphicsPipelines(masked stencil clear)");
    try { gpu.pipelines.emplace(renderPass, pipeline); }
    catch (...) { api.vkDestroyPipeline(device, pipeline, nullptr); throw; }
    return pipeline;
}
void clearManagedStencilMasked(std::uint32_t stencil, std::uint32_t writeMask) {
    if (!(activeDepthStencilAttachments() & VK_IMAGE_ASPECT_STENCIL_BIT)) return;
    const auto rectangle = scissorRectangle();
    if (!rectangle.extent.width || !rectangle.extent.height) return;
    auto& gpu = stencilClearResources();
    const auto pipeline = stencilClearPipeline(gpu);
    // Like an attachment clear, this uses the scissor and ignores the GL viewport.
    const VkViewport viewport{float(rectangle.offset.x), float(rectangle.offset.y),
        float(rectangle.extent.width), float(rectangle.extent.height), 0, 1};
    api.vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    api.vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
    api.vkCmdSetScissor(commandBuffer, 0, 1, &rectangle);
    gpu.setWriteMask(commandBuffer, VK_STENCIL_FACE_FRONT_AND_BACK, writeMask);
    gpu.setReference(commandBuffer, VK_STENCIL_FACE_FRONT_AND_BACK, stencil);
    api.vkCmdDraw(commandBuffer, 3, 1, 0, 0);
    applyViewportAndScissor();
}

static bool managedFragmentOutputMatches(const VulkanShaderInterface& fragment,
        std::size_t location, VkFormat format) {
    using Scalar = VulkanShaderInterface::Numeric::Scalar;
    const auto type = managedColorType(format);
    const auto expected = type == ManagedColorType::Signed ? Scalar::SignedInteger :
        type == ManagedColorType::Unsigned ? Scalar::UnsignedInteger : Scalar::FloatingPoint;
    return std::ranges::any_of(fragment.outputs, [&](const auto& output) {
        if (output.location == ~0u || output.location > location || output.numeric.scalar != expected)
            return false;
        // ESSL color outputs are scalars or vectors. Each array element consumes a location.
        std::uint64_t count = 1;
        for (const auto dimension : output.array.dimensions)
            count = std::min<std::uint64_t>(count * dimension, UINT32_MAX);
        return location - output.location < count;
    });
}

ManagedProgramDrawSnapshot captureManagedProgramDraw(const PipelineState& state, int side,
        bool frontFaceCW, bool reversed, std::uint32_t firstInstance = 0) {
    if (!managedProgramCommands) throw std::logic_error("Native managed program commands are unavailable");
    auto program = managedProgramCommands->current();
    if (!program || !program->result.linked || !program->uniforms)
        throw std::logic_error("A managed Vulkan draw requires a linked current native program");
    ManagedProgramDrawSnapshot result;
    result.program=program;result.state=state;result.side=side;
    result.frontFaceCW=frontFaceCW;result.reversed=reversed;result.firstInstance=firstInstance;
    if (state.nativeGL) {
        for (std::size_t location = 0; location < managedColorOutputCount(); ++location) {
            const auto format = managedColorOutputFormat(location);
            if (format == VK_FORMAT_UNDEFINED) continue;
            // WebGL 2 requires a matching output when any color channel is writable.
            const bool incompatibleOutput = state.nativeColorMask &&
                !managedFragmentOutputMatches(program->result.interfaces[1], location, format);
            // This context does not advertise EXT_float_blend.
            const bool float32Blend = state.nativeBlend && (format == VK_FORMAT_R32_SFLOAT ||
                format == VK_FORMAT_R32G32_SFLOAT || format == VK_FORMAT_R32G32B32A32_SFLOAT);
            if (incompatibleOutput || float32Blend) {
                result.invalidSampling = true;
                return result;
            }
        }
    }
    // Negative height selects the GL-oriented offscreen viewport in the ESSL adapter.
    program->uniforms->writeBackend(firstInstance, active->managedAttachment ? -float(height) : float(height));
    for (const auto& [key, block] : program->uniforms->blocks()) {
        // The native ESSL conversion owns binding zero for original standalone
        // uniforms. Explicit source UBOs require the actual bindBufferBase path.
        if (key.set != 0 || key.binding != 0)
            throw std::logic_error("Managed explicit uniform-buffer bindings are not implemented");
        const auto bytes = block.storage.bytes();
        result.blocks.emplace(key, std::vector<std::byte>(bytes.begin(), bytes.end()));
    }
    for (const auto& [name, sampler] : program->uniforms->samplers()) {
        const VulkanShaderInterface::Descriptor* descriptor = nullptr;
        for (const auto& stage : program->result.interfaces)
            for (const auto& candidate : stage.descriptors)
                if (candidate.set == sampler.key.set && candidate.binding == sampler.key.binding)
                    {
                        if (descriptor && (descriptor->imageDimension != candidate.imageDimension ||
                            descriptor->imageArray != candidate.imageArray || descriptor->imageDepth != candidate.imageDepth ||
                            descriptor->imageMultisampled != candidate.imageMultisampled || descriptor->count != candidate.count))
                            throw std::logic_error("Native sampler image shape differs between shader stages");
                        descriptor = &candidate;
                    }
        if (!descriptor || descriptor->type != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
            descriptor->imageMultisampled || descriptor->count != sampler.units.size())
            throw std::logic_error("Managed Vulkan multisample and separate image samplers are not implemented");
        const bool comparison=descriptor->imageDepth==1;
        // SPIR-V Dim and Arrayed describe the real image view. Original active
        // uniform types additionally distinguish ordinary from integer samplers.
        std::uint32_t target = 0;
        int glType = 0;
        if (descriptor->imageDimension == 1) {
            target = descriptor->imageArray ? 0x8c1a : 0x0de1;
            glType = comparison?(descriptor->imageArray?0x8dc4:0x8b62):(descriptor->imageArray?0x8dc1:0x8b5e);
        } else if (descriptor->imageDimension == 2 && !descriptor->imageArray) {
            target = 0x806f; glType = 0x8b5f;
        } else if (descriptor->imageDimension == 3 && !descriptor->imageArray) {
            target = 0x8513; glType = comparison?0x8dc5:0x8b60;
        } else {
            throw std::logic_error("Managed Vulkan sampler image dimension is not implemented");
        }
        bool originalType = false;
        for (const auto& uniform : program->result.activeUniforms)
            if (uniform.name == name || uniform.name.starts_with(name + "[")) {
                originalType = true;
                if (uniform.glType != glType)result.invalidSampling=true;
            }
        if (!originalType) throw std::logic_error("Native sampler lacks an original active uniform type");
        auto& textures = result.samplers[sampler.key];
        for (const auto unit : sampler.units) {
            if (unit < 0) throw std::invalid_argument("Negative native sampler texture unit");
            const auto handle=managedTextureCommands->boundTexture(std::uint32_t(unit),target);
            const auto storage=std::dynamic_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(handle));
            if(!storage)throw std::invalid_argument("Native Vulkan draw has no texture storage at its sampler unit");
            const bool depth=managedTextureAspect(storage->config.format)&VK_IMAGE_ASPECT_DEPTH_BIT;
            if(comparison?(!depth||!storage->sampler.compare):(depth&&storage->sampler.compare))result.invalidSampling=true;
            if(managedFeedbackLoop(std::uint32_t(unit),target))result.invalidSampling=true;
            if(result.invalidSampling)continue;
            auto texture=storage->sampled();
            if (!texture || !texture->sampler || !texture->image.view)
                throw std::logic_error("Native texture binding has no Vulkan sampled image");
            textures.push_back(std::move(texture));
        }
    }
    return result;
}

std::shared_ptr<ManagedProgramGpu> createManagedGraphicsGpu(std::span<const VulkanShaderModules::Stage> stages) {
    auto gpu = std::shared_ptr<ManagedProgramGpu>(new ManagedProgramGpu{}, [this](auto* value) {
        for (const auto& [key, pipeline] : value->pipelines)
            api.vkDestroyPipeline(device, pipeline, nullptr);
        delete value;
    });
    gpu->modules = std::make_unique<VulkanShaderModules>(device,
        VulkanShaderModules::Dispatch{api.vkCreateShaderModule, api.vkDestroyShaderModule}, stages);
    VkPhysicalDeviceProperties properties{}; api.vkGetPhysicalDeviceProperties(physicalDevice, &properties);
    gpu->layout = std::make_unique<VulkanPipelineLayout>(device,
        VulkanPipelineLayout::Dispatch{api.vkCreateDescriptorSetLayout, api.vkDestroyDescriptorSetLayout,
            api.vkCreatePipelineLayout, api.vkDestroyPipelineLayout},
        gpu->modules->interfaces(), properties.limits, VulkanPipelineLayout::DescriptorCounts{}, 1);
    if (!gpu->layout->description().pushConstants.empty())
        throw std::logic_error("Managed Vulkan graphics programs cannot use push constants");
    return gpu;
}

std::shared_ptr<ManagedProgramGpu> managedProgramGpu(
        const std::shared_ptr<VulkanProgramCommands::LinkedProgram>& program) {
    std::erase_if(managedProgramGpus, [](const auto& gpu) { return gpu->owner.expired(); });
    for (const auto& gpu : managedProgramGpus)
        if (gpu->generation == program->generation && gpu->owner.lock() == program) return gpu;
    const VulkanShaderModules::Stage stages[] = {
        {program->result.modules[0].words, "main"}, {program->result.modules[1].words, "main"}};
    auto gpu = createManagedGraphicsGpu(stages);
    gpu->owner = program;
    gpu->generation = program->generation;
    managedProgramGpus.push_back(gpu);
    return gpu;
}
static VkBlendFactor managedBlendFactor(std::uint32_t value) {
    switch (value) {
    case 0: return VK_BLEND_FACTOR_ZERO; case 1: return VK_BLEND_FACTOR_ONE;
    case 0x0300: return VK_BLEND_FACTOR_SRC_COLOR; case 0x0301: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 0x0302: return VK_BLEND_FACTOR_SRC_ALPHA; case 0x0303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 0x0304: return VK_BLEND_FACTOR_DST_ALPHA; case 0x0305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 0x0306: return VK_BLEND_FACTOR_DST_COLOR; case 0x0307: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 0x0308: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case 0x8001: return VK_BLEND_FACTOR_CONSTANT_COLOR; case 0x8002: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case 0x8003: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    default: throw std::invalid_argument("Unsupported native GL blend factor");
    }
}
static VkBlendOp managedBlendEquation(std::uint32_t value) {
    switch (value) {
    case 0x8006: return VK_BLEND_OP_ADD; case 0x8007: return VK_BLEND_OP_MIN; case 0x8008: return VK_BLEND_OP_MAX;
    case 0x800a: return VK_BLEND_OP_SUBTRACT; case 0x800b: return VK_BLEND_OP_REVERSE_SUBTRACT;
    default: throw std::invalid_argument("Unsupported native GL blend equation");
    }
}
static VkBlendFactor nodeBlendFactor(double value) {
    if (value >= ZeroFactor && value <= SrcAlphaSaturateFactor && std::trunc(value) == value) {
        static constexpr VkBlendFactor factors[] = {
            VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE,
            VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
            VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
            VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
            VK_BLEND_FACTOR_SRC_ALPHA_SATURATE
        };
        return factors[int(value) - ZeroFactor];
    }
    // WebGPU uses a single factor for both constant color and constant alpha.
    if (value == ConstantColorFactor || value == ConstantAlphaFactor) return VK_BLEND_FACTOR_CONSTANT_COLOR;
    if (value == OneMinusConstantColorFactor || value == OneMinusConstantAlphaFactor)
        return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    throw std::invalid_argument("Unsupported node blend factor");
}
static VkBlendOp nodeBlendEquation(double value) {
    if (value == AddEquation) return VK_BLEND_OP_ADD;
    if (value == SubtractEquation) return VK_BLEND_OP_SUBTRACT;
    if (value == ReverseSubtractEquation) return VK_BLEND_OP_REVERSE_SUBTRACT;
    if (value == MinEquation) return VK_BLEND_OP_MIN;
    if (value == MaxEquation) return VK_BLEND_OP_MAX;
    throw std::invalid_argument("Unsupported node blend equation");
}
static VkPipelineColorBlendAttachmentState nodeAttachmentBlend(const JSValue& settings, double mode,
        bool premultiplied, VkColorComponentFlags mask) {
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask = mask;
    if (mode == NoBlending) return blend;
    blend.blendEnable = VK_TRUE;
    if (mode == CustomBlending) {
        const auto option = [&](const char* name, double fallback) {
            const auto value = settings.get(name);
            return value.isNull() || value.isUndefined() ? fallback : value.toNumber();
        };
        const auto source = option("blendSrc", SrcAlphaFactor);
        const auto destination = option("blendDst", OneMinusSrcAlphaFactor);
        const auto equation = option("blendEquation", AddEquation);
        blend.srcColorBlendFactor = nodeBlendFactor(source);
        blend.dstColorBlendFactor = nodeBlendFactor(destination);
        blend.colorBlendOp = nodeBlendEquation(equation);
        blend.srcAlphaBlendFactor = nodeBlendFactor(option("blendSrcAlpha", source));
        blend.dstAlphaBlendFactor = nodeBlendFactor(option("blendDstAlpha", destination));
        blend.alphaBlendOp = nodeBlendEquation(option("blendEquationAlpha", equation));
        const auto valid = [](VkBlendOp op, VkBlendFactor src, VkBlendFactor dst) {
            return (op != VK_BLEND_OP_MIN && op != VK_BLEND_OP_MAX) ||
                (src == VK_BLEND_FACTOR_ONE && dst == VK_BLEND_FACTOR_ONE);
        };
        if (!valid(blend.colorBlendOp, blend.srcColorBlendFactor, blend.dstColorBlendFactor) ||
            !valid(blend.alphaBlendOp, blend.srcAlphaBlendFactor, blend.dstAlphaBlendFactor))
            throw std::invalid_argument("Minimum and maximum node blend equations require OneFactor");
    } else if (mode == NormalBlending || mode == AdditiveBlending) {
        blend.srcColorBlendFactor = premultiplied ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_SRC_ALPHA;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstColorBlendFactor = blend.dstAlphaBlendFactor =
            mode == NormalBlending ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
    } else if (mode == SubtractiveBlending || mode == MultiplyBlending) {
        if (!premultiplied) {
            ThreeUtils::error({"WebGPURenderer: Node subtractive and multiply blending require premultipliedAlpha = true."});
            blend.blendEnable = VK_FALSE;
            return blend;
        }
        blend.srcColorBlendFactor = mode == SubtractiveBlending ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_DST_COLOR;
        blend.dstColorBlendFactor = mode == SubtractiveBlending ?
            VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    } else {
        ThreeUtils::error({"WebGPURenderer: Invalid blending:", mode});
        blend.blendEnable = VK_FALSE;
    }
    return blend;
}
void populateNodeBlendState(ManagedProgramDrawSnapshot& draw, const JSValue& material,
                            std::span<const JSValue> attachmentModes) {
    const auto attachmentCount = managedColorOutputCount();
    if (!attachmentModes.empty() && attachmentModes.size() != attachmentCount)
        throw std::invalid_argument("Node blend state count does not match the Vulkan color attachments");

    const auto& state = draw.state;
    const VkColorComponentFlags mask = state.colorWrite ? 15 : 0;
    const auto mode = state.blending == NormalBlending && !state.transparent ? NoBlending : state.blending;
    const auto materialBlend = nodeAttachmentBlend(material, mode, state.premultipliedAlpha, mask);
    draw.nodeBlends.assign(attachmentCount, materialBlend);
    for (std::size_t i = 0; i < attachmentModes.size(); ++i) {
        const auto& settings = attachmentModes[i];
        if (settings.isUndefined()) continue;
        const auto attachmentMode = settings.get("blending").toNumber();
        if (attachmentMode != MaterialBlending)
            draw.nodeBlends[i] = nodeAttachmentBlend(settings, attachmentMode,
                settings.get("premultipliedAlpha").toBoolean(), mask);
    }
}
static std::array<std::uint32_t, 8> managedBlendStateKey(const VkPipelineColorBlendAttachmentState& blend) {
    return {blend.blendEnable, std::uint32_t(blend.srcColorBlendFactor), std::uint32_t(blend.dstColorBlendFactor),
        std::uint32_t(blend.colorBlendOp), std::uint32_t(blend.srcAlphaBlendFactor),
        std::uint32_t(blend.dstAlphaBlendFactor), std::uint32_t(blend.alphaBlendOp), blend.colorWriteMask};
}
static VkPrimitiveTopology managedTopology(std::uint32_t mode) {
    switch (mode) {
    case 0: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 1: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 2: case 3: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 4: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case 5: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 6: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    default: throw std::invalid_argument("Unsupported native GL draw mode");
    }
}
static VkFormat managedFloatVertexFormat(unsigned components) {
    switch (components) {
    case 1: return VK_FORMAT_R32_SFLOAT; case 2: return VK_FORMAT_R32G32_SFLOAT;
    case 3: return VK_FORMAT_R32G32B32_SFLOAT; case 4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    default: throw std::invalid_argument("Invalid managed floating vertex shape");
    }
}
static std::optional<VkStencilOp> managedStencilOperation(std::uint32_t operation) {
    switch (operation) {
    case 0: return VK_STENCIL_OP_ZERO;
    case 0x1e00: return VK_STENCIL_OP_KEEP;
    case 0x1e01: return VK_STENCIL_OP_REPLACE;
    case 0x1e02: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
    case 0x1e03: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
    case 0x150a: return VK_STENCIL_OP_INVERT;
    case 0x8507: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
    case 0x8508: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
    default: return std::nullopt;
    }
}
static VkStencilOpState managedStencilFace(const NativeStencilState& state) {
    const auto fail = managedStencilOperation(state.fail);
    const auto pass = managedStencilOperation(state.pass);
    const auto depthFail = managedStencilOperation(state.depthFail);
    if (!fail || !pass || !depthFail) throw std::logic_error("Invalid managed stencil operation");
    return {*fail, *pass, *depthFail, managedTextureCompare(state.func),
        state.compareMask & 0xffu, state.writeMask & 0xffu,
        std::uint32_t(std::clamp(state.reference, 0, 255))};
}
VkPipeline managedProgramPipeline(const ManagedProgramDrawSnapshot& draw, ManagedProgramGpu& gpu,
        std::uint32_t mode, const std::vector<VkVertexInputBindingDescription>& bindings,
        const std::vector<VkVertexInputAttributeDescription>& attributes) {
    const auto& state = draw.state;
    if (state.nativeGL && state.nativeLineWidth != 1)
        throw std::logic_error("Managed Vulkan wide line rasterization is not implemented");
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL; raster.lineWidth = 1;
    raster.depthBiasEnable = state.polygonOffset && (draw.nodeCoordinates ? mode == 4 : mode >= 4);
    raster.depthBiasConstantFactor = float(state.polygonOffsetUnits);
    raster.depthBiasSlopeFactor = float(state.polygonOffsetFactor);
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    const auto depthAspects = activeDepthStencilAttachments();
    const bool hasDepth = (depthAspects & VK_IMAGE_ASPECT_DEPTH_BIT) != 0;
    // WebGPU can write depth with an Always comparison when the material disables depth testing.
    depth.depthTestEnable = hasDepth && (state.depthTest || (draw.nodeCoordinates && state.depthWrite));
    depth.depthWriteEnable = hasDepth && state.depthWrite;
    VkPipelineColorBlendAttachmentState blend{};
    VkPipelineColorBlendStateCreateInfo color{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    if (state.nativeGL) {
        if (!state.nativeCull) raster.cullMode = VK_CULL_MODE_NONE;
        else if (state.nativeCullFace == 0x0404) raster.cullMode = VK_CULL_MODE_FRONT_BIT;
        else if (state.nativeCullFace == 0x0405) raster.cullMode = VK_CULL_MODE_BACK_BIT;
        else if (state.nativeCullFace == 0x0408) raster.cullMode = VK_CULL_MODE_FRONT_AND_BACK;
        else throw std::invalid_argument("Unsupported native GL cull face");
        if (state.nativeFrontFace != 0x0900 && state.nativeFrontFace != 0x0901)
            throw std::invalid_argument("Unsupported native GL front face");
        raster.frontFace = state.nativeFrontFace == 0x0900 ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
        if (state.nativeDepthFunc < 0x0200 || state.nativeDepthFunc > 0x0207)
            throw std::invalid_argument("Unsupported native GL depth function");
        static constexpr VkCompareOp compare[] = {VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL,
            VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL,
            VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
        depth.depthCompareOp = compare[state.nativeDepthFunc - 0x0200];
        if (state.nativeStencilTest && (depthAspects & VK_IMAGE_ASPECT_STENCIL_BIT)) {
            depth.stencilTestEnable = VK_TRUE;
            depth.front = managedStencilFace(state.nativeStencilFront);
            depth.back = managedStencilFace(state.nativeStencilBack);
        }
        blend.colorWriteMask = state.nativeColorMask & 15;
        blend.blendEnable = state.nativeBlend;
        blend.colorBlendOp = managedBlendEquation(state.nativeEquationRGB);
        blend.alphaBlendOp = managedBlendEquation(state.nativeEquationAlpha);
        blend.srcColorBlendFactor = managedBlendFactor(state.nativeSrcRGB);
        blend.dstColorBlendFactor = managedBlendFactor(state.nativeDstRGB);
        blend.srcAlphaBlendFactor = managedBlendFactor(state.nativeSrcAlpha);
        blend.dstAlphaBlendFactor = managedBlendFactor(state.nativeDstAlpha);
        std::copy(state.nativeBlendColor.begin(), state.nativeBlendColor.end(), color.blendConstants);
    } else {
        if (draw.side < 0 || draw.side > 2)
            throw std::invalid_argument("Unsupported managed material state");
        const bool backSide = draw.side == BackSide;
        raster.cullMode = draw.side == DoubleSide ? VK_CULL_MODE_NONE :
            backSide && !draw.nodeCoordinates ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
        const bool clockwise = draw.frontFaceCW != (backSide && draw.nodeCoordinates);
        raster.frontFace = clockwise ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
        if (draw.nodeCoordinates && state.depthFunc < 0) {
            if (hasDepth && (state.depthWrite || (draw.nodeStencil && draw.nodeStencil->depthFailOp != VK_STENCIL_OP_KEEP)))
                throw std::invalid_argument("Node render pipeline requires a valid depth comparison");
            depth.depthCompareOp = VK_COMPARE_OP_ALWAYS;
        } else {
            depth.depthCompareOp = depthCompare(state.depthFunc, draw.reversed);
        }
        if (draw.nodeStencil) {
            depth.stencilTestEnable = VK_TRUE;
            depth.front = depth.back = *draw.nodeStencil;
        }
    }
    auto blends = state.nativeGL ? std::vector(managedColorOutputCount(), blend) : draw.nodeBlends;
    bool hasBlendedAttachment = false;
    for (std::size_t location = 0; location < blends.size(); ++location) {
        auto& attachment = blends[location];
        if (!attachment.blendEnable || !attachment.colorWriteMask) continue;
        const auto format = managedColorOutputFormat(location);
        if (format == VK_FORMAT_UNDEFINED) continue;
        if (state.nativeGL && managedColorType(format) != ManagedColorType::NonInteger) {
            attachment.blendEnable = VK_FALSE;
        } else {
            requireColorFeatures(format, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT);
            hasBlendedAttachment = true;
        }
    }
    for (auto& attachment : blends) {
        if (!hasBlendedAttachment || !attachment.colorWriteMask) attachment.blendEnable = VK_FALSE;
        if (!attachment.blendEnable)
            attachment = VkPipelineColorBlendAttachmentState{.colorWriteMask = attachment.colorWriteMask};
    }
    if (!independentBlend && blends.size() > 1 && std::ranges::any_of(blends, [&](const auto& attachment) {
        return managedBlendStateKey(attachment) != managedBlendStateKey(blends.front());
    }))
        throw std::logic_error("Different blend states across color attachments require Vulkan independentBlend");
    color.attachmentCount = std::uint32_t(blends.size());
    color.pAttachments = blends.data();
    std::string key;
    const auto add = [&](auto value) { key.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
    if(active->managedAttachment && !draw.nodeCoordinates)
        raster.frontFace = raster.frontFace == VK_FRONT_FACE_CLOCKWISE ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
    add(mode); add(active->colorFormat); add(activeRenderPass()); add(raster.cullMode); add(raster.frontFace); add(raster.depthBiasEnable);
    add(raster.depthBiasConstantFactor); add(raster.depthBiasSlopeFactor); add(depth.depthTestEnable);
    add(depth.depthWriteEnable); add(depth.depthCompareOp);
    add(depth.stencilTestEnable);
    if (depth.stencilTestEnable) {
        for (const auto& stencil : {depth.front, depth.back}) {
            add(stencil.failOp); add(stencil.passOp); add(stencil.depthFailOp); add(stencil.compareOp);
            add(stencil.compareMask); add(stencil.writeMask);
            if (state.nativeGL) add(stencil.reference);
        }
    }
    add(color.attachmentCount);
    for (const auto& attachment : blends)
        for (const auto field : managedBlendStateKey(attachment)) add(field);
    add(state.nativeGL);
    if (state.nativeGL) for (const auto value : color.blendConstants) add(value);
    add(std::uint32_t(bindings.size())); add(std::uint32_t(attributes.size()));
    for (const auto& binding : bindings) { add(binding.binding); add(binding.stride); add(binding.inputRate); }
    for (const auto& attribute : attributes) { add(attribute.location); add(attribute.binding); add(attribute.format); add(attribute.offset); }
    if (const auto found = gpu.pipelines.find(key); found != gpu.pipelines.end()) return found->second;
    const auto stages = gpu.modules->pipelineStages();
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount = std::uint32_t(bindings.size()); vertex.pVertexBindingDescriptions = bindings.data();
    vertex.vertexAttributeDescriptionCount = std::uint32_t(attributes.size()); vertex.pVertexAttributeDescriptions = attributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = managedTopology(mode);
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = active->samples;
    constexpr VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = state.nativeGL ? 2 : draw.nodeStencil ? 4 : 3;
    dynamic.pDynamicStates = dynamicStates;
    VkGraphicsPipelineCreateInfo create{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    create.stageCount = std::uint32_t(stages.size()); create.pStages = stages.data();
    create.pVertexInputState = &vertex; create.pInputAssemblyState = &assembly; create.pViewportState = &viewport;
    create.pRasterizationState = &raster; create.pMultisampleState = &multisample;
    create.pDepthStencilState = &depth; create.pColorBlendState = &color; create.pDynamicState = &dynamic;
    create.layout = gpu.layout->handle(); create.renderPass = activeRenderPass();
    VkPipeline pipeline = VK_NULL_HANDLE;
    check(api.vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &create, nullptr, &pipeline), "vkCreateGraphicsPipelines(native program)");
    gpu.pipelines.emplace(std::move(key), pipeline);
    return pipeline;
}

BufferRef managedProgramUniform(ManagedProgramGpu& gpu, VulkanProgramUniforms::Key key,
        const std::vector<std::byte>& bytes) {
    if (bytes.empty()) throw std::logic_error("Empty reflected uniform block");
    auto& cached = gpu.uniforms[key];
    if (!cached.resource || cached.bytes != bytes) {
        if (!cached.resource || cached.resource->size != bytes.size() || cached.resource->pendingNodeDrawUses ||
            (recording && cached.resource->usedEpoch == recordingEpoch))
            cached.resource = sharedBuffer(bytes.size(), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, bytes.data());
        else {
            void* mapped = nullptr;
            check(api.vkMapMemory(device, cached.resource->memory, 0, bytes.size(), 0, &mapped), "vkMapMemory(native uniform)");
            std::memcpy(mapped, bytes.data(), bytes.size()); api.vkUnmapMemory(device, cached.resource->memory);
        }
        cached.bytes = bytes;
    }
    return cached.resource;
}
void managedProgramDescriptors(const ManagedProgramDrawSnapshot& snapshot, ManagedProgramPrepared& draw) {
    const auto layouts = draw.gpu->layout->setLayouts();
    if (layouts.empty()) return;
    std::map<VkDescriptorType, std::uint32_t> counts;
    for (const auto& set : draw.gpu->layout->description().sets)
        for (const auto& binding : set) counts[binding.descriptorType] += binding.descriptorCount;
    std::vector<VkDescriptorPoolSize> sizes;
    for (const auto& [type, count] : counts) sizes.push_back({type, count});
    VkDescriptorPoolCreateInfo create{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    create.maxSets = std::uint32_t(layouts.size()); create.poolSizeCount = std::uint32_t(sizes.size()); create.pPoolSizes = sizes.data();
    check(api.vkCreateDescriptorPool(device, &create, nullptr, &draw.descriptorPool), "vkCreateDescriptorPool(native program)");
    draw.descriptors.resize(layouts.size());
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = draw.descriptorPool; allocate.descriptorSetCount = std::uint32_t(layouts.size()); allocate.pSetLayouts = layouts.data();
    check(api.vkAllocateDescriptorSets(device, &allocate, draw.descriptors.data()), "vkAllocateDescriptorSets(native program)");
    for (std::size_t set = 0; set < draw.gpu->layout->description().sets.size(); ++set) {
        for (const auto& binding : draw.gpu->layout->description().sets[set]) {
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET}; write.dstSet = draw.descriptors[set];
            write.dstBinding = binding.binding; write.descriptorType = binding.descriptorType; write.descriptorCount = binding.descriptorCount;
            const VulkanProgramUniforms::Key key{std::uint32_t(set), binding.binding};
            if (binding.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && binding.descriptorCount == 1) {
                const auto found = snapshot.blocks.find(key);
                if (found == snapshot.blocks.end()) throw std::logic_error("Missing original uniform block snapshot");
                auto buffer = managedProgramUniform(*draw.gpu, key, found->second);
                const VkDescriptorBufferInfo info{buffer->buffer, 0, found->second.size()};
                write.pBufferInfo = &info; api.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
                draw.buffers.push_back(std::move(buffer));
            } else if (binding.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && binding.descriptorCount == 1) {
                const auto found = snapshot.storage.find(key);
                if (found == snapshot.storage.end()) throw std::logic_error("Missing storage buffer binding");
                const auto& buffer = found->second;
                const VkDescriptorBufferInfo info{buffer->buffer, 0, buffer->size};
                write.pBufferInfo = &info; api.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
                draw.buffers.push_back(buffer);
            } else if (binding.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && binding.descriptorCount == 1) {
                const auto found = snapshot.storageImages.find(key);
                if (found == snapshot.storageImages.end() || !found->second.texture || !found->second.view)
                    throw std::logic_error("Missing storage image binding");
                const auto& [texture, view] = found->second;
                const VkDescriptorImageInfo info{VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
                write.pImageInfo = &info;
                api.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
                draw.textures.push_back(texture);
            } else if (binding.descriptorType == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
                       binding.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                       binding.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER) {
                const auto found = snapshot.samplers.find(key);
                if (found == snapshot.samplers.end() || found->second.size() != binding.descriptorCount)
                    throw std::logic_error("Missing sampled texture or sampler binding");
                std::vector<VkDescriptorImageInfo> images;
                for (const auto& texture : found->second) {
                    const auto sampler = binding.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ? VK_NULL_HANDLE : texture->sampler;
                    const auto image = binding.descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER ? VK_NULL_HANDLE : texture->image.view;
                    images.push_back({sampler, image, texture->layout});
                    draw.textures.push_back(texture);
                }
                write.pImageInfo = images.data(); api.vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
            } else throw std::logic_error("Managed original shader resource kind is not implemented");
        }
    }
}

void recordManagedProgramDraw(ManagedProgramDrawSnapshot snapshot, std::uint32_t mode,
        std::uint32_t start, std::uint32_t count, std::uint32_t instanceCount, bool indexed, double indexType) {
    if (!recording) throw std::logic_error("Native managed draw has no recording frame");
    if (!count || !instanceCount) return;
    if (snapshot.firstInstance != 0)
        throw std::logic_error("Managed base-instance vertex input is not implemented");
    const auto bindings = bindingCommands->snapshot();
    const auto invalid = [&] { bindingCommands->invalidDraw(); };
    BufferRef indices;
    const std::vector<std::uint32_t>* indexValues = nullptr;
    std::uint64_t vertexRows = std::uint64_t(start) + count;
    if (indexed) {
        if (!attributeCommands->hasStorage(bindings.index)) { invalid(); return; }
        auto& cache = managedIndex(bindings.index, indexType); indexValues = &cache.values; indices = cache.resource;
        if (start > indexValues->size() || count > indexValues->size() - start) { invalid(); return; }
        vertexRows = 0;
        const auto restart = indexType == 0x1401 ? 0xffu : indexType == 0x1403 ? 0xffffu : UINT32_MAX;
        for (std::size_t i = start; i < std::size_t(start) + count; ++i) {
            if ((*indexValues)[i] == restart)
                throw std::logic_error("Managed fixed-index primitive restart is not implemented");
            vertexRows = std::max(vertexRows, std::uint64_t((*indexValues)[i]) + 1);
        }
    }
    auto draw = std::shared_ptr<ManagedProgramPrepared>(new ManagedProgramPrepared{}, [this](auto* value) {
        if (value->descriptorPool) api.vkDestroyDescriptorPool(device, value->descriptorPool, nullptr);
        delete value;
    });
    draw->program = snapshot.program; draw->gpu = managedProgramGpu(snapshot.program);
    std::vector<VkVertexInputBindingDescription> vertexBindings;
    std::vector<VkVertexInputAttributeDescription> vertexAttributes;
    std::vector<VkBuffer> vertexBuffers;
    std::vector<VkDeviceSize> offsets;
    VkPhysicalDeviceProperties properties{}; api.vkGetPhysicalDeviceProperties(physicalDevice, &properties);
    for (const auto& attribute : snapshot.program->result.attributeMappings) {
        if (attribute.builtIn >= 0) continue;
        const bool floating=attribute.numeric.scalar==VulkanShaderInterface::Numeric::Scalar::FloatingPoint;
        const bool signedInteger=attribute.numeric.scalar==VulkanShaderInterface::Numeric::Scalar::SignedInteger;
        const bool unsignedInteger=attribute.numeric.scalar==VulkanShaderInterface::Numeric::Scalar::UnsignedInteger;
        if(attribute.component!=0||attribute.numeric.width!=32||(!floating&&!signedInteger&&!unsignedInteger))
            throw std::logic_error("Managed shader requires an unsupported packed or non-32-bit vertex input: "+attribute.sourceName);
        const auto columns = std::max(attribute.numeric.columns, 1u);
        const auto components = attribute.numeric.columns ? attribute.numeric.rows : std::max(attribute.numeric.components, 1u);
        std::uint64_t locations = columns;
        for (const auto size : attribute.array.dimensions) {
            if (!size || locations > UINT32_MAX / size) throw std::invalid_argument("Managed shader attribute array is too large");
            locations *= size;
        }
        for (std::uint32_t column = 0; column < locations; ++column) {
            const auto location = std::uint64_t(attribute.location) + column;
            if (location >= bindings.attributes.size() || location >= properties.limits.maxVertexInputAttributes ||
                vertexBindings.size() >= properties.limits.maxVertexInputBindings)
                throw std::invalid_argument("Managed source shader exceeds native vertex input limits");
            const auto& pointer = bindings.attributes[std::size_t(location)];
            if(pointer.enabled&&!attributeCommands->hasStorage(pointer.buffer)){invalid();return;}
            const auto required=!pointer.enabled?1:pointer.divisor?
                (std::uint64_t(instanceCount)-1)/pointer.divisor+1:vertexRows;
            BufferRef buffer;
            VkFormat format;
            if(floating) {
                if((pointer.enabled&&pointer.integer)||(!pointer.enabled&&pointer.constantType!=VulkanBindingCommands::Attribute::ConstantType::FloatingPoint)){invalid();return;}
                const auto cache=boundInput(pointer,components);
                if(pointer.enabled&&double(required)>cache->snapshot->count){invalid();return;}
                buffer=cache->vertices[false];format=managedFloatVertexFormat(components);
                if(pointer.enabled&&pointer.divisor>1) {
                    if(std::uint64_t(instanceCount)*components>SIZE_MAX/sizeof(float))throw std::overflow_error("Managed instance data is too large");
                    std::vector<float> expanded(std::size_t(instanceCount)*components);
                    for(std::uint32_t row=0;row<instanceCount;++row)for(std::uint32_t component=0;component<components;++component)
                        expanded[std::size_t(row)*components+component]=float(cache->snapshot->getComponent(row/pointer.divisor,component));
                    buffer=sharedBuffer(expanded.size()*sizeof(float),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,expanded.data());
                }
            } else {
                // WebGL2 requires signedness and pointer/constant category to
                // match the active shader input, even for disabled arrays.
                const bool matches=pointer.enabled?pointer.integer&&(signedInteger?managedSignedPointer(pointer.type):managedUnsignedPointer(pointer.type)):
                    pointer.constantType==(signedInteger?VulkanBindingCommands::Attribute::ConstantType::SignedInteger:VulkanBindingCommands::Attribute::ConstantType::UnsignedInteger);
                if(!matches){invalid();return;}
                auto& input=managedIntegerInput(pointer,components);
                if(required>input.rows){invalid();return;}
                buffer=input.buffer;format=managedIntegerVertexFormat(components,signedInteger);
                if(pointer.enabled&&pointer.divisor>1) {
                    if(std::uint64_t(instanceCount)*components>SIZE_MAX/sizeof(std::uint32_t))throw std::overflow_error("Native integer instance data is too large");
                    std::vector<std::uint32_t> expanded(std::size_t(instanceCount)*components);
                    for(std::uint32_t row=0;row<instanceCount;++row)for(std::uint32_t component=0;component<components;++component)
                        expanded[std::size_t(row)*components+component]=input.values[std::size_t(row/pointer.divisor)*components+component];
                    buffer=sharedBuffer(expanded.size()*sizeof(std::uint32_t),VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,expanded.data());
                }
            }
            const auto instance=pointer.enabled&&pointer.divisor!=0;
            const auto binding = std::uint32_t(vertexBindings.size());
            vertexBindings.push_back({binding, pointer.enabled ? components * 4 : 0, instance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
            vertexAttributes.push_back({std::uint32_t(location), binding, format, 0});
            vertexBuffers.push_back(buffer->buffer); offsets.push_back(0); draw->buffers.push_back(std::move(buffer));
        }
    }
    // GL_LINE_LOOP has no Vulkan topology. Its closing index belongs to this
    // one GPU draw; source range/count/statistics remain in the source renderer.
    auto gpuStart = start, gpuCount = count;
    if (mode == 2) {
        if (count == UINT32_MAX) throw std::invalid_argument("Managed line loop index count is too large");
        std::vector<std::uint32_t> loop(std::size_t(count) + 1);
        for (std::uint32_t i = 0; i < count; ++i) loop[i] = indexValues ? (*indexValues)[std::size_t(start) + i] : start + i;
        loop[count] = loop[0];
        indices = sharedBuffer(loop.size() * sizeof(std::uint32_t), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, loop.data(), true);
        indexed = true; gpuStart = 0; gpuCount = count + 1;
    }
    if (indices) draw->buffers.push_back(indices);
    managedProgramDescriptors(snapshot, *draw);
    const auto pipeline = managedProgramPipeline(snapshot, *draw->gpu, mode, vertexBindings, vertexAttributes);
    // Commit retention before emitting any command which refers to these owners.
    managedProgramPrepared.push_back(draw);
    for (const auto& buffer : draw->buffers) buffer->usedEpoch = recordingEpoch;
    colorWrite = snapshot.state.nativeGL ? snapshot.state.nativeColorMask != 0 : snapshot.state.colorWrite;
    api.vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    if (!vertexBuffers.empty()) api.vkCmdBindVertexBuffers(commandBuffer, 0, std::uint32_t(vertexBuffers.size()), vertexBuffers.data(), offsets.data());
    if (!draw->descriptors.empty()) api.vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
        draw->gpu->layout->handle(), 0, std::uint32_t(draw->descriptors.size()), draw->descriptors.data(), 0, nullptr);
    if (indexed) {
        api.vkCmdBindIndexBuffer(commandBuffer, indices->buffer, 0, VK_INDEX_TYPE_UINT32);
        api.vkCmdDrawIndexed(commandBuffer, gpuCount, instanceCount, gpuStart, 0, snapshot.firstInstance);
    } else api.vkCmdDraw(commandBuffer, gpuCount, instanceCount, gpuStart, snapshot.firstInstance);
    // The actual WebGLBufferRenderer updates source statistics after gl.draw.
}
