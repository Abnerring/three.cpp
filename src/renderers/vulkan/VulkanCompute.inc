void clearComputeResources() {
    // Renderer teardown has already waited for its queue to finish.
    computeReads.clear();
    computeReadbackBuffers.clear();
    for (const auto& program : computePrograms)
        if (program->pipeline) api.vkDestroyPipeline(device, program->pipeline, nullptr);
    computePrograms.clear();
    auto storage = std::move(computeStorage);
    for (const auto& entry : storage) {
        try {
            const auto attribute = entry.attribute.lock();
            const auto listener = entry.listener.lock();
            if (attribute && listener && listener->isCallable())
                attribute->get("removeEventListener").call(*attribute, {"dispose", *listener});
        } catch (...) {} // Destruction also retires listeners whose removal callback throws.
    }
}

ComputeProgram& computeProgram(std::span<const std::uint32_t> words) {
    for (const auto& program : computePrograms) {
        if (!std::ranges::equal(program->words, words)) continue;
        program->users.retain();
        return *program;
    }

    const VulkanShaderModules::Stage source{words};
    VulkanShaderModules module(device, {api.vkCreateShaderModule, api.vkDestroyShaderModule},
                               std::span(&source, 1));
    const auto& reflected = module.interfaces().front();
    if (reflected.stage != VK_SHADER_STAGE_COMPUTE_BIT || !reflected.pushConstants.empty())
        throw std::invalid_argument("Expected a compute shader without push constants");
    std::uint64_t invocations = 1;
    for (std::size_t i = 0; i < reflected.localSize.size(); ++i) {
        const auto dimension = reflected.localSize[i];
        if (dimension == 0 || dimension > computeLimits.maxComputeWorkGroupSize[i] ||
            invocations > computeLimits.maxComputeWorkGroupInvocations / dimension)
            throw std::out_of_range("Unsupported compute local workgroup size");
        invocations *= dimension;
    }
    auto program = std::make_unique<ComputeProgram>();
    for (const auto& binding : reflected.descriptors) {
        const bool image = binding.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || binding.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        const bool supported = image || binding.type == VK_DESCRIPTOR_TYPE_SAMPLER ||
            binding.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || binding.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        if (!supported || binding.count != 1 || !binding.arrayDimensions.empty())
            throw std::invalid_argument("Compute pipeline requires individual buffer, image, or sampler descriptors");
        if (!image) continue;
        const auto viewType = nodeImageViewType(binding);
        const auto imageFormat = binding.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
            ? nodeStorageImageFormat(binding.imageFormat) : VK_FORMAT_UNDEFINED;
        program->images.push_back({binding.set, binding.binding, viewType, imageFormat,
                                   binding.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && !binding.imageReadOnly,
                                   binding.imageMultisampled});
    }

    const auto stage = module.pipelineStages().front();
    program->words.assign(words.begin(), words.end());
    program->localSize = reflected.localSize;
    program->layout = std::make_unique<VulkanPipelineLayout>(device,
        VulkanPipelineLayout::Dispatch{api.vkCreateDescriptorSetLayout, api.vkDestroyDescriptorSetLayout,
                                       api.vkCreatePipelineLayout, api.vkDestroyPipelineLayout},
        module.interfaces(), computeLimits);
    computePrograms.reserve(computePrograms.size() + 1);
    VkComputePipelineCreateInfo create{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    create.stage = stage;
    create.layout = program->layout->handle();
    const auto result = api.vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &create, nullptr, &program->pipeline);
    if (result != VK_SUCCESS && program->pipeline) api.vkDestroyPipeline(device, program->pipeline, nullptr);
    check(result, "vkCreateComputePipelines");
    return *computePrograms.emplace_back(std::move(program));
}

auto findComputeStorage(const JSValue& attribute) {
    std::erase_if(computeStorage, [](const auto& storage) { return storage.attribute.expired(); });
    return std::ranges::find_if(computeStorage, [&](const auto& storage) {
        const auto owner = storage.attribute.lock();
        return owner && owner->strictEquals(attribute);
    });
}

JSValue computeStorageDisposeListener() {
    auto self = JSValue::object(nullptr);
    const auto token = JSValue::hostObject(lifecycle, lifecycle.get(), "VulkanRenderer.Lifecycle");
    const auto listener = JSValue::function(+[](const JSValue& attribute, const auto&, const auto& captures) -> JSValue {
        const auto lifetime = std::static_pointer_cast<Lifecycle>(captures[0].hostPayload("VulkanRenderer.Lifecycle"));
        if (!lifetime || !lifetime->owner) return {};
        auto& owner = *lifetime->owner;
        const auto position = owner.findComputeStorage(attribute);
        const auto fn = captures[1].get("listener");
        if (position != owner.computeStorage.end()) {
            const auto installed = position->listener.lock();
            if (installed && installed->strictEquals(fn)) owner.computeStorage.erase(position);
        }
        attribute.get("removeEventListener").call(attribute, {"dispose", fn});
        return {};
    }, {token, self});
    self.set("listener", listener);
    return listener;
}

static std::size_t computeComponentIndex(const JSValue& value, std::size_t max) {
    const double n = value.toNumber();
    if (!std::isfinite(n) || n < 0 || std::trunc(n) != n || n > static_cast<double>(max))
        throw std::out_of_range("Storage attribute update range exceeds the array");
    return static_cast<std::size_t>(n);
}

BufferRef uploadComputeStorage(const JSValue& attribute) {
    const auto version = attribute.get("version").toNumber();
    const auto dynamic = attribute.get("usage").strictEquals(DynamicDrawUsage);
    auto storage = findComputeStorage(attribute);
    const bool creating = storage == computeStorage.end();
    if (!creating) storage->users.retain();
    if (storage != computeStorage.end() && !(storage->version < version) &&
        !dynamic) return storage->buffer;
    const auto existing = creating ? BufferRef{} : storage->buffer;
    const auto previousSize = creating ? 0 : storage->byteLength;

    const auto array = NativeArray_detail::unwrap(attribute.get("array"));
    const auto bytes = std::visit([](const auto& values) -> Uint8Array {
        using T = std::decay_t<decltype(values)>;
        if constexpr (std::is_same_v<T, JSValue>) {
            throw JSTypeError("Compute storage requires a native typed array");
        } else {
            if (T::BYTES_PER_ELEMENT != 4)
                throw JSTypeError("Compute storage requires 32-bit array elements");
            return Uint8Array(values.buffer, double(std::size_t(values.byteOffset)),
                              double(std::size_t(values.byteLength)));
        }
    }, array.storage());
    const auto byteLength = bytes.size();
    if (byteLength > computeLimits.maxStorageBufferRange)
        throw std::out_of_range("Storage attribute exceeds maxStorageBufferRange");

    using Range = std::pair<std::size_t, std::size_t>;
    std::vector<Range> uploads;
    if (!creating && previousSize != byteLength)
        throw std::invalid_argument("Cannot resize an uploaded compute storage attribute");
    const auto ranges = attribute.get("updateRanges");
    if (creating || ranges.get("length").strictEquals(0)) {
        uploads.emplace_back(0, byteLength);
    } else {
        const auto arrayLength = byteLength / 4;
        const auto rangeCount = ranges.get("length").toNumber();
        for (double i = 0; i < rangeCount; ++i) {
            const auto range = ranges.get(JSValue(i));
            const auto first = computeComponentIndex(range.get("start"), arrayLength);
            const auto count = computeComponentIndex(range.get("count"), arrayLength - first);
            uploads.emplace_back(first * 4, count * 4);
        }
    }

    const std::uint32_t empty = 0;
    const bool indirect = attribute.get("isIndirectStorageBufferAttribute").strictEquals(true);
    const VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
        (indirect ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0);
    auto buffer = creating ? sharedBuffer(std::max<std::size_t>(4, byteLength), usage,
        byteLength ? nullptr : &empty) : existing;
    if (byteLength) {
        waitForComputeReads(buffer);
        void* mapped = nullptr;
        check(api.vkMapMemory(device, buffer->memory, 0, buffer->size, 0, &mapped), "vkMapMemory(compute upload)");
        for (const auto& [first, count] : uploads)
            for (std::size_t i = first; i < first + count; ++i) static_cast<std::byte*>(mapped)[i] = std::byte(bytes[i]);
        api.vkUnmapMemory(device, buffer->memory);
    }

    if (creating) {
        const auto listener = (attribute.get("isStorageBufferAttribute").strictEquals(true) ||
            attribute.get("isStorageInstancedBufferAttribute").strictEquals(true)) ? computeStorageDisposeListener() : JSValue{};
        computeStorage.push_back({JSWeakValue(attribute), buffer, version, byteLength, JSWeakValue(listener)});
        if (listener.isCallable()) {
            try {
                attribute.get("addEventListener").call(attribute, {"dispose", listener});
            } catch (...) {
                std::erase_if(computeStorage, [&](const auto& entry) { return entry.buffer == buffer; });
                throw;
            }
        }
    } else {
        if (!ranges.get("length").strictEquals(0)) attribute.get("clearUpdateRanges").call(attribute);
        storage = findComputeStorage(attribute);
        if (storage != computeStorage.end() && storage->buffer == buffer) storage->version = version;
    }
    return buffer;
}

void dispatchCompute(std::span<const std::uint32_t> words, std::span<const VulkanCompute::StorageBinding> bindings,
                     std::span<const VulkanCompute::UniformBinding> uniforms,
                     std::span<const VulkanCompute::TextureBinding> textures,
                     std::array<std::uint32_t, 3> groups, std::optional<std::uint64_t> count,
                     const JSValue& indirect = {}, bool updateIndirectAttribute = false) {
    if (!queueSupportsCompute) throw std::runtime_error("The Vulkan renderer queue does not support compute");
    if (computing || disposing) throw std::logic_error("Cannot reenter Vulkan compute submission");
    if (recording && !textures.empty())
        throw std::logic_error("Cannot dispatch Vulkan texture compute during frame recording");
    const struct ResetComputing {
        bool& flag;
        ~ResetComputing() { flag = false; }
    } reset{computing};
    computing = true;

    const auto& program = computeProgram(words);
    const auto limits = std::to_array(computeLimits.maxComputeWorkGroupCount);
    if (count) groups = VulkanComputeDispatchSize::fromCount(*count, program.localSize, limits);
    for (std::size_t i = 0; i < groups.size(); ++i)
        if (groups[i] > limits[i]) throw std::out_of_range("Compute workgroup count exceeds device limit");

    const auto layouts = program.layout->setLayouts();
    const auto& descriptions = program.layout->description().sets;
    struct Binding {
        std::uint32_t set;
        std::uint32_t binding;
        VkDescriptorType type;
        const VulkanCompute::StorageBinding* storage = nullptr;
        const VulkanCompute::UniformBinding* uniform = nullptr;
        const VulkanCompute::TextureBinding* texture = nullptr;
        VkImageViewType viewType = VK_IMAGE_VIEW_TYPE_MAX_ENUM;
        VkFormat storageFormat = VK_FORMAT_UNDEFINED;
        bool writesImage = false;
        bool multisampled = false;
    };
    std::vector<Binding> ordered;
    std::map<VkDescriptorType, std::uint32_t> descriptorCounts;
    std::size_t textureCount = 0;
    for (std::size_t set = 0; set < descriptions.size(); ++set) {
        for (const auto& entry : descriptions[set]) {
            Binding binding{static_cast<std::uint32_t>(set), entry.binding, entry.descriptorType};
            const auto matches = [&](const auto& input) {
                return input.set == set && input.binding == entry.binding;
            };
            if (entry.descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
                const auto match = std::ranges::find_if(bindings, matches);
                if (match == bindings.end()) throw std::invalid_argument("Missing compute storage binding");
                binding.storage = &*match;
            } else if (entry.descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
                const auto match = std::ranges::find_if(uniforms, matches);
                if (match == uniforms.end()) throw std::invalid_argument("Missing compute uniform binding");
                if (match->bytes.empty() || match->bytes.size() > computeLimits.maxUniformBufferRange)
                    throw std::out_of_range("Compute uniform buffer size is outside device limits");
                binding.uniform = &*match;
            } else {
                const auto match = std::ranges::find_if(textures, matches);
                if (match == textures.end()) throw std::invalid_argument("Missing compute texture or sampler binding");
                binding.texture = &*match;
                if (entry.descriptorType != VK_DESCRIPTOR_TYPE_SAMPLER) {
                    const auto image = std::ranges::find_if(program.images, matches);
                    if (image == program.images.end()) throw std::logic_error("Missing reflected compute image");
                    binding.viewType = image->viewType;
                    binding.storageFormat = image->format;
                    binding.writesImage = image->writable;
                    binding.multisampled = image->multisampled;
                }
                ++textureCount;
            }
            ++descriptorCounts[entry.descriptorType];
            ordered.push_back(binding);
        }
    }
    if (descriptorCounts[VK_DESCRIPTOR_TYPE_STORAGE_BUFFER] != bindings.size() ||
        descriptorCounts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER] != uniforms.size() || textureCount != textures.size())
        throw std::invalid_argument("Unexpected or duplicate compute descriptor binding");
    for (const auto& writer : ordered) {
        if (!writer.writesImage) continue;
        for (const auto& sampled : ordered) {
            if (sampled.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE && sampled.texture &&
                sampled.texture->texture.strictEquals(writer.texture->texture))
                throw std::invalid_argument("A compute dispatch cannot sample a texture bound for storage writes");
        }
    }

    struct DescriptorPool {
        Impl& impl;
        VkDescriptorPool handle = VK_NULL_HANDLE;
        ~DescriptorPool() {
            if (handle) impl.api.vkDestroyDescriptorPool(impl.device, handle, nullptr);
        }
    } pool{*this};
    std::vector<VkDescriptorSet> sets(layouts.size());
    if (!layouts.empty()) {
        std::vector<VkDescriptorPoolSize> sizes;
        for (const auto& [type, count] : descriptorCounts)
            if (count) sizes.push_back({type, count});
        VkDescriptorPoolCreateInfo create{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        create.maxSets = static_cast<std::uint32_t>(layouts.size());
        create.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
        create.pPoolSizes = sizes.data();
        check(api.vkCreateDescriptorPool(device, &create, nullptr, &pool.handle), "vkCreateDescriptorPool(compute)");
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool.handle;
        allocate.descriptorSetCount = create.maxSets;
        allocate.pSetLayouts = layouts.data();
        check(api.vkAllocateDescriptorSets(device, &allocate, sets.data()), "vkAllocateDescriptorSets(compute)");
    }
    std::vector<VkDescriptorBufferInfo> buffers(ordered.size());
    std::vector<VkDescriptorImageInfo> images(ordered.size());
    std::vector<VkWriteDescriptorSet> writes(ordered.size());
    std::vector<BufferRef> uniformBuffers;
    uniformBuffers.reserve(uniforms.size());
    std::vector<TextureRef> dirtyMipmaps;
    std::vector<NodeTextureSnapshot> textureResources;
    // Keep each descriptor's resource alive even if a later binding replaces its cached sampler.
    std::vector<TextureRef> boundTextures;
    boundTextures.reserve(textures.size());
    // The same attribute may be bound multiple times. Upload once per dispatch and retain it until completion.
    std::vector<std::pair<JSValue, BufferRef>> uploaded;
    const auto acquireStorage = [&](const JSValue& attribute) {
        const auto found = std::ranges::find_if(uploaded, [&](const auto& item) {
            return item.first.strictEquals(attribute);
        });
        return found == uploaded.end() ?
            uploaded.emplace_back(attribute, uploadComputeStorage(attribute)).second : found->second;
    };
    BufferRef indirectBuffer;
    if (!indirect.isUndefined() && !indirect.get("isIndirectStorageBufferAttribute").strictEquals(true))
        throw JSTypeError("Expected an IndirectStorageBufferAttribute");
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        const auto& entry = ordered[i];
        auto& write = writes[i];
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = sets[entry.set];
        write.dstBinding = entry.binding;
        write.descriptorCount = 1;
        write.descriptorType = entry.type;
        if (entry.texture) {
            const auto& texture = entry.texture->texture;
            const auto& resource = boundTextures.emplace_back(
                nodeTextureBinding(texture, entry.type, textureResources, entry.texture->comparisonSampler));
            if (entry.type == VK_DESCRIPTOR_TYPE_SAMPLER) {
                images[i] = {resource->sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            } else {
                if (resource->config.viewType != entry.viewType ||
                    entry.multisampled != (resource->samples > VK_SAMPLE_COUNT_1_BIT))
                    throw std::invalid_argument("Texture image dimension or sample count does not match the compute shader");
                VkImageView view = resource->image.view;
                if (entry.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                    if (entry.storageFormat != resource->config.format)
                        throw std::invalid_argument("Storage texture image format does not match the compute shader");
                    // Three.js Bindings marks mipmaps dirty for every storage access, including read-only.
                    if (resource->config.levels > 1 && texture.get("mipmapsAutoUpdate").strictEquals(true))
                        dirtyMipmaps.push_back(resource);
                    view = storageTextureView(*resource, entry.texture->mipLevel);
                }
                images[i] = {VK_NULL_HANDLE, view, resource->layout};
            }
            write.pImageInfo = &images[i];
        } else {
            const auto buffer = entry.storage ? acquireStorage(entry.storage->attribute) :
                uniformBuffers.emplace_back(sharedBuffer(entry.uniform->bytes.size(), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                                          entry.uniform->bytes.data()));
            buffers[i] = {buffer->buffer, 0, buffer->size};
            write.pBufferInfo = &buffers[i];
        }
    }
    if (!indirect.isUndefined()) {
        if (updateIndirectAttribute) {
            // Renderer._updateDispatchSize updates the indirect attribute before dispatch.
            indirectBuffer = acquireStorage(indirect);
        } else {
            const auto storage = findComputeStorage(indirect);
            if (storage != computeStorage.end()) storage->users.retain();
            indirectBuffer = storage == computeStorage.end() ? uploadComputeStorage(indirect) : storage->buffer;
        }
        if (indirectBuffer->size < sizeof(VkDispatchIndirectCommand))
            throw std::out_of_range("Indirect storage requires three workgroup counts");
    }
    if (!writes.empty()) api.vkUpdateDescriptorSets(device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);

    // Share the synchronous transfer command buffer and fence. Neither remains in use after a call.
    const auto commands = textureCommandBuffer;
    check(api.vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer(compute)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(compute)");
    VkMemoryBarrier shader{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    shader.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    shader.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    VkPipelineStageFlags stages = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    if (indirectBuffer) {
        shader.dstAccessMask |= VK_ACCESS_INDIRECT_COMMAND_READ_BIT;
        stages |= VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT;
    }
    const bool writesImages = std::ranges::any_of(program.images, &ComputeProgram::ImageBinding::writable);
    if (writesImages) shader.srcAccessMask |= VK_ACCESS_SHADER_READ_BIT;
    VkPipelineStageFlags producers = writesImages ? nodeTextureShaderStages() : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    // Order earlier readback copies before this dispatch can overwrite their
    // source buffers. The stage dependency alone covers this read-before-write hazard.
    producers |= VK_PIPELINE_STAGE_TRANSFER_BIT;
    api.vkCmdPipelineBarrier(commands, producers, stages,
                             0, 1, &shader, 0, nullptr, 0, nullptr);
    api.vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, program.pipeline);
    if (!sets.empty()) api.vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, program.layout->handle(),
        0, static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    if (indirectBuffer) api.vkCmdDispatchIndirect(commands, indirectBuffer->buffer, 0);
    else api.vkCmdDispatch(commands, groups[0], groups[1], groups[2]);
    VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    host.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    VkPipelineStageFlags consumers = VK_PIPELINE_STAGE_HOST_BIT;
    if (writesImages) {
        consumers |= nodeTextureShaderStages();
        host.dstAccessMask |= VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    }
    api.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, consumers,
                             0, 1, &host, 0, nullptr, 0, nullptr);
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(compute)");
    check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(compute)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(compute)");
    check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(compute)");
    for (const auto& texture : dirtyMipmaps) texture->storageMipmapsDirty = true;
}

struct ComputeReadSubmission {
    Impl& owner;
    const void* user = currentCommonRenderer;
    JSWeakValue target;
    BufferRef source, staging;
    std::size_t count = 0;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    bool canceled = false;

    explicit ComputeReadSubmission(Impl& renderer) : owner(renderer) {}
    ~ComputeReadSubmission() {
        if (commands) owner.api.vkFreeCommandBuffers(owner.device, owner.commandPool, 1, &commands);
        if (fence) owner.api.vkDestroyFence(owner.device, fence, nullptr);
    }
};

void pruneCanceledComputeReads() {
    std::erase_if(computeReads, [&](const auto& item) {
        const auto& read = item.second;
        return read->canceled && (!read->fence || api.vkGetFenceStatus(device, read->fence) == VK_SUCCESS);
    });
}

void waitForComputeReads(const BufferRef& buffer) {
    for (const auto& [id, read] : computeReads) {
        if (read->source == buffer && read->fence)
            check(api.vkWaitForFences(device, 1, &read->fence, VK_TRUE, UINT64_MAX), "vkWaitForFences(compute storage upload)");
    }
    pruneCanceledComputeReads();
}

BufferRef computeReadbackStaging(const JSValue& target, std::size_t count, std::size_t capacity) {
    if (target.isUndefined() || target.isNull())
        return count ? sharedBuffer(count, VK_BUFFER_USAGE_TRANSFER_DST_BIT, nullptr) : BufferRef{};
    std::erase_if(computeReadbackBuffers, [](const auto& entry) { return entry.target.expired(); });
    auto entry = std::ranges::find_if(computeReadbackBuffers, [&](const auto& buffer) {
        const auto owner = buffer.target.lock();
        return owner && owner->strictEquals(target);
    });
    if (entry == computeReadbackBuffers.end()) {
        if (count > capacity) throw std::out_of_range("Vulkan ReadbackBuffer is too small");
        auto staging = sharedBuffer(std::max<std::size_t>(1, capacity), VK_BUFFER_USAGE_TRANSFER_DST_BIT, nullptr);
        computeReadbackBuffers.push_back({JSWeakValue(target), std::move(staging), capacity});
        return computeReadbackBuffers.back().staging;
    }
    if (count > entry->capacity) throw std::out_of_range("Vulkan ReadbackBuffer is too small");
    entry->users.retain();
    // A canceled copy may still be executing when the target is used again.
    if (count && entry->staging.use_count() != 1)
        entry->staging = sharedBuffer(std::max<std::size_t>(1, entry->capacity), VK_BUFFER_USAGE_TRANSFER_DST_BIT, nullptr);
    return entry->staging;
}

std::uint64_t beginComputeRead(const JSValue& attribute, std::size_t offset, std::size_t count,
                               const JSValue& target, std::size_t capacity) {
    if (computing || disposing) throw std::logic_error("Cannot read storage during Vulkan compute submission");
    const auto storage = findComputeStorage(attribute);
    if (storage == computeStorage.end()) throw std::invalid_argument("Compute storage attribute has not been uploaded");
    if (offset > storage->byteLength) throw std::out_of_range("Storage read offset exceeds the buffer");
    if (count == std::dynamic_extent) count = storage->byteLength - offset;
    if (count > storage->byteLength - offset || offset % 4 || count % 4)
        throw std::out_of_range("Storage read must be four-byte aligned and fit the buffer");
    if (currentCommonRenderer) storage->users.retain();
    auto read = std::make_unique<ComputeReadSubmission>(*this);
    read->target = JSWeakValue(target);
    read->source = storage->buffer;
    read->count = count;
    pruneCanceledComputeReads();
    read->staging = computeReadbackStaging(target, count, capacity);
    if (count) {
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = commandPool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        check(api.vkAllocateCommandBuffers(device, &allocate, &read->commands), "vkAllocateCommandBuffers(compute readback)");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(api.vkBeginCommandBuffer(read->commands, &begin), "vkBeginCommandBuffer(compute readback)");

        VkBufferMemoryBarrier ready{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        ready.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
        ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        ready.srcQueueFamilyIndex = ready.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ready.buffer = read->source->buffer;
        ready.offset = offset;
        ready.size = count;
        api.vkCmdPipelineBarrier(read->commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0, 0, nullptr, 1, &ready, 0, nullptr);
        const VkBufferCopy copy{offset, 0, count};
        api.vkCmdCopyBuffer(read->commands, read->source->buffer, read->staging->buffer, 1, &copy);
        ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        ready.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        ready.buffer = read->staging->buffer;
        ready.offset = 0;
        api.vkCmdPipelineBarrier(read->commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                                 0, 0, nullptr, 1, &ready, 0, nullptr);
        check(api.vkEndCommandBuffer(read->commands), "vkEndCommandBuffer(compute readback)");
        const VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        check(api.vkCreateFence(device, &fence, nullptr, &read->fence), "vkCreateFence(compute readback)");
    }
    const auto id = nextComputeRead++;
    const auto entry = computeReads.emplace(id, std::move(read)).first;
    const auto& request = entry->second;
    if (request->fence) {
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &request->commands;
        const auto status = api.vkQueueSubmit(queue, 1, &submit, request->fence);
        if (status != VK_SUCCESS) computeReads.erase(entry);
        check(status, "vkQueueSubmit(compute readback)");
    }
    return id;
}

std::optional<std::vector<std::byte>> pollComputeRead(std::uint64_t id) {
    pruneCanceledComputeReads();
    const auto entry = computeReads.find(id);
    if (entry == computeReads.end() || entry->second->canceled)
        throw std::invalid_argument("Unknown Vulkan compute readback");
    const auto& read = entry->second;
    if (read->fence) {
        const auto status = api.vkGetFenceStatus(device, read->fence);
        if (status == VK_NOT_READY) return std::nullopt;
        check(status, "vkGetFenceStatus(compute readback)");
    }
    std::vector<std::byte> bytes(read->count);
    if (!bytes.empty()) {
        void* mapped = nullptr;
        check(api.vkMapMemory(device, read->staging->memory, 0, read->count, 0, &mapped), "vkMapMemory(compute readback)");
        std::memcpy(bytes.data(), mapped, bytes.size());
        api.vkUnmapMemory(device, read->staging->memory);
    }
    computeReads.erase(entry);
    return bytes;
}

void cancelComputeRead(std::uint64_t id) {
    const auto entry = computeReads.find(id);
    if (entry != computeReads.end()) entry->second->canceled = true;
    pruneCanceledComputeReads();
}

void disposeComputeReadback(const JSValue& target) {
    for (auto& [id, read] : computeReads) {
        const auto owner = read->target.lock();
        if (owner && owner->strictEquals(target)) read->canceled = true;
    }
    std::erase_if(computeReadbackBuffers, [&](const auto& entry) {
        const auto owner = entry.target.lock();
        return !owner || owner->strictEquals(target);
    });
    pruneCanceledComputeReads();
}

std::vector<std::byte> readComputeStorage(const JSValue& attribute, std::size_t offset, std::size_t count) {
    const auto id = beginComputeRead(attribute, offset, count, {}, 0);
    try {
        const auto fence = computeReads.at(id)->fence;
        if (fence) check(api.vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX), "vkWaitForFences(compute readback)");
        return std::move(pollComputeRead(id).value());
    } catch (...) {
        cancelComputeRead(id);
        throw;
    }
}
