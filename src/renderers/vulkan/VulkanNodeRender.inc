// Included inside VulkanRenderer::Impl, after the shared graphics and compute helpers.
std::shared_ptr<ManagedProgramGpu> nodeGraphicsProgram(const VulkanNodeRender::Draw& command) {
    for (const auto& program : nodeGraphicsPipelines) {
        if (program.vertexEntry == command.vertexEntry && program.fragmentEntry == command.fragmentEntry &&
            std::ranges::equal(program.vertex, command.vertex) && std::ranges::equal(program.fragment, command.fragment))
            return program.gpu;
    }
    const VulkanShaderModules::Stage stages[]{
        {command.vertex, command.vertexEntry}, {command.fragment, command.fragmentEntry}};
    auto gpu = createManagedGraphicsGpu(stages);
    const auto interfaces = gpu->modules->interfaces();
    if (interfaces[0].stage != VK_SHADER_STAGE_VERTEX_BIT || interfaces[1].stage != VK_SHADER_STAGE_FRAGMENT_BIT)
        throw std::invalid_argument("Node graphics requires a vertex and fragment entry point");
    nodeGraphicsPipelines.push_back({
        {command.vertex.begin(), command.vertex.end()}, {command.fragment.begin(), command.fragment.end()},
        command.vertexEntry, command.fragmentEntry, gpu});
    return gpu;
}

static std::uint32_t nodeInputInteger(const JSValue& value, const char* label) {
    const auto number = value.toNumber();
    if (!std::isfinite(number) || number < 0 || number > UINT32_MAX || std::trunc(number) != number)
        throw std::invalid_argument(std::string("Invalid node vertex ") + label);
    return std::uint32_t(number);
}

VulkanBindingCommands::Attribute nodeAttributePointer(const JSValue& attribute) {
    const auto update = managedAttributes.get("update");
    update.call(managedAttributes, {attribute, 0x8892});
    const auto data = attributes->get(attribute);
    if (data.isUndefined()) throw std::logic_error("Node vertex attribute upload did not retain its buffer");
    VulkanBindingCommands::Attribute pointer;
    pointer.enabled = true;
    pointer.buffer = data.get("buffer");
    pointer.type = nodeInputInteger(data.get("type"), "attribute type");
    pointer.size = nodeInputInteger(attribute.get("itemSize"), "attribute size");
    pointer.normalized = attribute.get("normalized").toBoolean();
    if (!pointer.size || pointer.size > 4)
        throw std::invalid_argument("Node vertex attribute requires one to four components");
    if (attribute.get("isInterleavedBufferAttribute").strictEquals(true)) {
        const auto interleaved = attribute.get("data");
        const auto bytes = nodeInputInteger(data.get("bytesPerElement"), "component size");
        pointer.stride = std::uint64_t(bytes) * nodeInputInteger(interleaved.get("stride"), "attribute stride");
        pointer.offset = std::uint64_t(bytes) * nodeInputInteger(attribute.get("offset"), "attribute offset");
        if (interleaved.get("isInstancedInterleavedBuffer").strictEquals(true))
            pointer.divisor = nodeInputInteger(interleaved.get("meshPerAttribute"), "instance divisor");
    } else if (attribute.get("isInstancedBufferAttribute").strictEquals(true)) {
        pointer.divisor = nodeInputInteger(attribute.get("meshPerAttribute"), "instance divisor");
    }
    if (pointer.divisor > 1) throw std::invalid_argument("Node vertex binding requires an instance divisor of one");
    return pointer;
}

ManagedProgramDrawSnapshot nodeGraphicsState(const VulkanNodeRender::Draw& command) {
    const auto& material = command.material;
    const auto flag = [&](const char* name, bool fallback) {
        const auto value = material.isObject() ? material.get(name) : JSValue{};
        return value.isUndefined() ? fallback : value.toBoolean();
    };
    const auto number = [&](const char* name, double fallback) {
        const auto value = material.isObject() ? material.get(name) : JSValue{};
        return value.isUndefined() ? fallback : value.toNumber();
    };
    ManagedProgramDrawSnapshot snapshot;
    snapshot.state = {
        .depthTest = flag("depthTest", true), .depthWrite = flag("depthWrite", true),
        .colorWrite = flag("colorWrite", true), .transparent = flag("transparent", false),
        .blending = int(number("blending", NormalBlending)),
        .premultipliedAlpha = flag("premultipliedAlpha", false),
        .depthFunc = int(number("depthFunc", LessEqualDepth)),
        .wireframe = flag("wireframe", false), .polygonOffset = flag("polygonOffset", false),
        .polygonOffsetFactor = number("polygonOffsetFactor", 0), .polygonOffsetUnits = number("polygonOffsetUnits", 0)
    };
    snapshot.side = int(number("side", FrontSide));
    snapshot.frontFaceCW = command.frontFaceCW;
    snapshot.reversed = reversedDepth;
    snapshot.nodeCoordinates = true;
    return snapshot;
}

TextureRef nodeGraphicsTexture(const JSValue& texture) {
    if (!texture.isHostObject("three.Texture"))
        throw std::invalid_argument("Node Vulkan texture binding requires a native texture");
    auto typed = std::static_pointer_cast<Texture>(texture.hostPayload("three.Texture"));
    std::shared_ptr<TextureEntry> binding;
    return updateTexture(typed, binding);
}

struct NodeDataTexture {
    JSWeakValue owner, disposeListener;
    TextureRef image, sampler;
    std::array<double, 6> samplerKey{};
    double version = -1;
    bool placeholder = true;
};
std::vector<std::shared_ptr<NodeDataTexture>> nodeDataTextures;
std::map<VkFormat, TextureRef> nodeDefaultImages;

auto findNodeDataTexture(const JSValue& texture) {
    std::erase_if(nodeDataTextures, [](const auto& entry) { return entry->owner.expired(); });
    return std::ranges::find_if(nodeDataTextures, [&](const auto& entry) {
        const auto owner = entry->owner.lock();
        return owner && owner->strictEquals(texture);
    });
}

std::shared_ptr<NodeDataTexture> nodeDataTexture(const JSValue& texture) {
    const auto found = findNodeDataTexture(texture);
    if (found != nodeDataTextures.end()) return *found;
    const auto token = JSValue::hostObject(lifecycle, lifecycle.get(), "VulkanRenderer.Lifecycle");
    const auto entry = std::make_shared<NodeDataTexture>();
    entry->owner = JSWeakValue(texture);
    auto listenerIdentity = JSValue::object(nullptr);
    const auto listener = JSValue::function(+[](const JSValue& texture, const auto&, const auto& captures) -> JSValue {
        const auto lifetime = std::static_pointer_cast<Lifecycle>(captures[0].hostPayload("VulkanRenderer.Lifecycle"));
        if (!lifetime || !lifetime->owner) return {};
        auto& renderer = *lifetime->owner;
        const auto found = renderer.findNodeDataTexture(texture);
        if (found == renderer.nodeDataTextures.end()) return {};
        const auto entry = *found;
        const auto listener = entry->disposeListener.lock();
        if (!listener || !listener->strictEquals(captures[1].get("listener"))) return {};
        renderer.nodeDataTextures.erase(found);
        texture.get("removeEventListener").call(texture, {"dispose", *listener});
        return {};
    }, {token, listenerIdentity});
    listenerIdentity.set("listener", listener);
    entry->disposeListener = JSWeakValue(listener);
    nodeDataTextures.push_back(entry);
    try {
        texture.get("addEventListener").call(texture, {"dispose", listener});
    } catch (...) {
        std::erase(nodeDataTextures, entry);
        throw;
    }
    return entry;
}

void clearNodeDataTextures() {
    for (const auto& entry : nodeDataTextures) {
        const auto texture = entry->owner.lock();
        const auto listener = entry->disposeListener.lock();
        if (texture && listener) {
            try { texture->get("removeEventListener").call(*texture, {"dispose", *listener}); } catch (...) {}
        }
    }
    nodeDataTextures.clear();
    nodeDefaultImages.clear();
}

TextureConfig nodeDataTextureFormat(const JSValue& texture) {
    const auto format = texture.get("format").toNumber();
    const auto type = texture.get("type").toNumber();
    const bool srgb = texture.get("colorSpace").strictEquals(SRGBColorSpace);
    if (format == RGBAFormat) {
        if (type == UnsignedByteType) return managedTextureFormat(srgb ? 0x8c43 : 0x8058);
        if (type == HalfFloatType) return managedTextureFormat(0x881a);
        if (type == FloatType) return managedTextureFormat(0x8814);
    } else if (format == RGFormat) {
        if (type == UnsignedByteType) return managedTextureFormat(0x822b);
        if (type == HalfFloatType) return managedTextureFormat(0x822f);
        if (type == FloatType) return managedTextureFormat(0x8230);
    } else if (format == RedFormat) {
        if (type == UnsignedByteType) return managedTextureFormat(0x8229);
        if (type == HalfFloatType) return managedTextureFormat(0x822d);
        if (type == FloatType) return managedTextureFormat(0x822e);
    }
    throw std::invalid_argument("Unsupported Vulkan node DataTexture format or type");
}

TextureRef nodeDataTextureSampler(const JSValue& texture, NodeDataTexture& entry) {
    const auto wrapR = texture.get("wrapR");
    const std::array key{texture.get("wrapS").toNumber(), texture.get("wrapT").toNumber(),
        texture.get("magFilter").toNumber(), texture.get("minFilter").toNumber(),
        texture.get("anisotropy").toNumber(), wrapR.isUndefined() ? double(ClampToEdgeWrapping) : wrapR.toNumber()};
    if (entry.sampler && key == entry.samplerKey) return entry.sampler;
    const auto address = [](double wrap) {
        if (wrap == RepeatWrapping) return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        if (wrap == MirroredRepeatWrapping) return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    };
    const auto filter = [](double value) {
        return value == NearestFilter || value == NearestMipmapNearestFilter || value == NearestMipmapLinearFilter
            ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    };
    TextureConfig config;
    config.wrapS = address(key[0]); config.wrapT = address(key[1]);
    config.wrapR = address(key[5]);
    config.mag = filter(key[2]); config.min = filter(key[3]);
    const bool linearMips = key[3] == LinearMipmapLinearFilter || key[3] == NearestMipmapLinearFilter;
    if (linearMips) config.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    if (linearMips && config.mag == VK_FILTER_LINEAR && config.min == VK_FILTER_LINEAR && samplerAnisotropy)
        config.anisotropy = float(std::clamp(key[4], 1.0, double(maxAnisotropy)));
    auto sampler = TextureRef(new TextureResource{}, [this](TextureResource* value) {
        if (value->sampler) api.vkDestroySampler(device, value->sampler, nullptr);
        delete value;
    });
    sampler->sampler = createTextureSampler(config, 32);
    entry.samplerKey = key;
    return entry.sampler = std::move(sampler);
}

static std::uint32_t nodeTextureDimension(const JSValue& value, std::uint32_t limit) {
    const auto number = value.toNumber();
    if (!std::isfinite(number) || number < 1 || number > limit || std::trunc(number) != number)
        throw std::invalid_argument("Vulkan node texture dimensions must be positive integers within the supported range");
    return std::uint32_t(number);
}

TextureUpload nodeDataUpload(const JSValue& image, const TextureConfig& config, std::uint32_t level, bool flipY) {
    const auto width = nodeTextureDimension(image.get("width"), maxTextureSize);
    const auto height = nodeTextureDimension(image.get("height"), maxTextureSize);
    if (level >= config.levels || width > std::max(1u, config.width >> level) ||
        height > std::max(1u, config.height >> level))
        throw std::out_of_range("Vulkan node DataTexture upload exceeds its allocated level");
    const auto rowBytes = std::size_t(width) * config.components * config.componentBytes;
    const auto bytes = NativeArray_detail::unwrap(image.get("data"));
    auto pixels = std::visit([&](const auto& values) -> std::vector<std::byte> {
        using T = std::decay_t<decltype(values)>;
        if constexpr (std::is_same_v<T, JSValue>) {
            throw JSTypeError("Vulkan node DataTexture requires a native ArrayBufferView");
        } else {
            if (std::size_t(values.byteLength) / rowBytes < height)
                throw std::out_of_range("Vulkan node DataTexture pixel view is too short");
            const Uint8Array raw(values.buffer, double(std::size_t(values.byteOffset)), double(std::size_t(values.byteLength)));
            std::vector<std::byte> data(height * rowBytes);
            for (std::size_t row = 0; row < height; ++row) {
                const std::size_t source = (flipY ? height - row - 1 : row) * rowBytes;
                for (std::size_t column = 0; column < rowBytes; ++column)
                    data[row * rowBytes + column] = std::byte(std::uint8_t(raw[source + column]));
            }
            return data;
        }
    }, bytes.storage());
    return {level, width, height, std::move(pixels)};
}

TextureRef nodeDataTextureImage(const JSValue& texture, NodeDataTexture& entry) {
    const auto version = texture.get("version").toNumber();
    if (entry.image && entry.version == version) return entry.image;
    const auto image = texture.get("image");
    if (version <= 0 || image.isUndefined() || image.get("complete").strictEquals(false)) {
        if (!entry.image) {
            const auto config = nodeDataTextureFormat(texture);
            auto& fallback = nodeDefaultImages[config.format];
            if (!fallback) fallback = createTextureResource(config, {}, {}, false, false);
            entry.image = fallback;
        }
        entry.version = version;
        return entry.image;
    }
    const auto mipmaps = texture.get("mipmaps");
    const auto mipCount = nodeInputInteger(mipmaps.get("length"), "DataTexture mip count");
    const bool generate = texture.get("generateMipmaps").strictEquals(true);
    auto config = entry.placeholder ? nodeDataTextureFormat(texture) : entry.image->config;
    if (entry.placeholder) {
        config.width = nodeTextureDimension(image.get("width"), maxTextureSize);
        config.height = nodeTextureDimension(image.get("height"), maxTextureSize);
        const auto limit = std::uint32_t(std::floor(std::log2(std::max(config.width, config.height)))) + 1;
        if (mipCount > limit) throw std::out_of_range("Vulkan node DataTexture has too many mip levels");
        config.levels = mipCount ? mipCount : generate ? limit : 1;
    }
    config.generateMipmaps = config.levels > 1 && !mipCount && generate &&
        texture.get("mipmapsAutoUpdate").strictEquals(true);
    validateManagedTexture(config, {}, config.generateMipmaps, false);
    const bool ready = texture.get("source").get("dataReady").strictEquals(true);
    std::vector<TextureUpload> uploads;
    if (ready) {
        const bool flipY = texture.get("flipY").strictEquals(true);
        if (!mipCount) uploads.push_back(nodeDataUpload(image, config, 0, flipY));
        for (std::uint32_t level = 0; level < mipCount; ++level)
            uploads.push_back(nodeDataUpload(mipmaps.get(JSValue(double(level))), config, level, flipY));
    }
    if (entry.placeholder || ready || config.generateMipmaps) {
        const bool fullyWritten = std::ranges::all_of(uploads, [&](const auto& upload) {
            return upload.width == std::max(1u, config.width >> upload.level) &&
                upload.height == std::max(1u, config.height >> upload.level);
        }) && (uploads.size() == config.levels || (config.generateMipmaps && !uploads.empty()));
        const auto previous = entry.placeholder || fullyWritten ? TextureRef{} : entry.image;
        entry.image = createTextureResource(config, uploads, previous, true, false);
        entry.placeholder = false;
        if (ready) ++info.textureUploads;
    }
    if (ready) texture.get("clearUpdateRanges").call(texture);
    const auto onUpdate = texture.get("onUpdate");
    if (onUpdate.toBoolean()) onUpdate.call(texture, {texture});
    entry.version = texture.get("version").toNumber();
    return entry.image;
}

VkPipelineStageFlags nodeTextureShaderStages() const {
    return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
        (queueSupportsCompute ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : 0);
}

ManagedTextureShape nodeStorageTextureShape(const TextureConfig& config) {
    if (config.viewType == VK_IMAGE_VIEW_TYPE_3D) return {0x806f, config.imageDepth};
    if (config.viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY) return {0x8c1a, config.arrayLayers};
    return {};
}

VkImageViewType nodeImageViewType(const VulkanShaderInterface::Descriptor& descriptor) {
    if (!descriptor.imageMultisampled && descriptor.imageDepth != 1) {
        if (descriptor.imageDimension == SpvDim2D)
            return descriptor.imageArray ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        if (descriptor.imageDimension == SpvDim3D && !descriptor.imageArray)
            return VK_IMAGE_VIEW_TYPE_3D;
    }
    throw std::invalid_argument("Vulkan node textures require non-depth, single-sample 2D, 2D array, or 3D images");
}

void generateNodeStorageMipmaps(TextureResource& texture) {
    if (texture.config.viewType == VK_IMAGE_VIEW_TYPE_3D)
        throw std::invalid_argument("Automatic mipmap generation is unsupported for Storage3DTexture");
    validateManagedTexture(texture.config, nodeStorageTextureShape(texture.config), true, false, VK_IMAGE_USAGE_STORAGE_BIT);
    const auto layers = texture.config.arrayLayers;
    const auto commands = textureCommandBuffer;
    check(api.vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer(storage texture mipmaps)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(storage texture mipmaps)");
    const auto layout = texture.layout;
    const auto shaderStages = nodeTextureShaderStages();
    const auto shaderAccess = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    const auto transition = [&](std::uint32_t level, VkImageLayout oldLayout, VkImageLayout newLayout,
                                VkAccessFlags srcAccess, VkAccessFlags dstAccess,
                                VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage) {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.srcAccessMask = srcAccess;
        barrier.dstAccessMask = dstAccess;
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture.image.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, layers};
        api.vkCmdPipelineBarrier(commands, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    };
    auto width = texture.config.width;
    auto height = texture.config.height;
    constexpr auto source = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto destination = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    transition(0, layout, source, shaderAccess, VK_ACCESS_TRANSFER_READ_BIT, shaderStages, transfer);
    for (std::uint32_t level = 1; level < texture.config.levels; ++level) {
        transition(level, layout, destination, shaderAccess, VK_ACCESS_TRANSFER_WRITE_BIT, shaderStages, transfer);
        const auto nextWidth = std::max(1u, width / 2);
        const auto nextHeight = std::max(1u, height / 2);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, layers};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, layers};
        blit.srcOffsets[1] = {int(width), int(height), 1};
        blit.dstOffsets[1] = {int(nextWidth), int(nextHeight), 1};
        api.vkCmdBlitImage(commands, texture.image.image, source, texture.image.image, destination, 1, &blit, VK_FILTER_LINEAR);
        transition(level - 1, source, layout, VK_ACCESS_TRANSFER_READ_BIT | (level > 1 ? VK_ACCESS_TRANSFER_WRITE_BIT : 0),
            shaderAccess, transfer, shaderStages);
        if (level + 1 < texture.config.levels) {
            transition(level, destination, source, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                transfer, transfer);
        } else {
            transition(level, destination, layout, VK_ACCESS_TRANSFER_WRITE_BIT, shaderAccess, transfer, shaderStages);
        }
        width = nextWidth;
        height = nextHeight;
    }
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(storage texture mipmaps)");
    check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(storage texture mipmaps)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(storage texture mipmaps)");
    check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(storage texture mipmaps)");
    texture.storageMipmapsDirty = false;
}

TextureRef nodeStorageTextureImage(const JSValue& texture, NodeDataTexture& entry, bool sampled) {
    const auto version = texture.get("version").toNumber();
    if (entry.image && entry.version != version)
        throw std::invalid_argument("Dispose an allocated Vulkan StorageTexture before changing its version");
    if (!entry.image) {
        const auto& imageFormat = webGPUStorageTextureImageFormat(texture);
        const auto format = std::ranges::find(storageImageFormats, imageFormat.name, &VulkanStorageImageFormat::name);
        if (format == storageImageFormats.end()) throw std::invalid_argument("Unsupported Vulkan storage texture image format");
        TextureConfig config;
        config.format = format->format;
        config.type = imageFormat.type;
        config.components = imageFormat.components;
        config.componentBytes = imageFormat.componentBytes;
        const auto image = texture.get("image");
        config.width = nodeTextureDimension(image.get("width"), UINT32_MAX);
        config.height = nodeTextureDimension(image.get("height"), UINT32_MAX);
        if (texture.get("is3DTexture").strictEquals(true)) {
            config.imageDepth = nodeTextureDimension(image.get("depth"), UINT32_MAX);
            config.viewType = VK_IMAGE_VIEW_TYPE_3D;
        } else if (texture.get("isArrayTexture").strictEquals(true)) {
            config.arrayLayers = nodeTextureDimension(image.get("depth"), UINT32_MAX);
            config.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        }
        const auto mipmaps = texture.get("mipmaps").get("length");
        const auto mipCount = nodeInputInteger(mipmaps, "StorageTexture mip count");
        const auto limit = std::bit_width(std::max({config.width, config.height, config.imageDepth}));
        if (mipCount > limit) throw std::out_of_range("Vulkan node StorageTexture has too many mip levels");
        // Three.js Textures.getMipLevels uses the width and height for inferred levels.
        const auto inferredLevels = std::bit_width(std::max(config.width, config.height));
        config.levels = mipCount ? mipCount : texture.get("generateMipmaps").strictEquals(true) ? inferredLevels : 1;
        validateManagedTexture(config, nodeStorageTextureShape(config), false, false, VK_IMAGE_USAGE_STORAGE_BIT);
        entry.image = createTextureResource(config, {}, {}, true, false, true);
        entry.version = version;
    }
    if (sampled) {
        const auto type = texture.get("type");
        const auto imageType = entry.image->config.type;
        if (type.strictEquals(IntType) != (imageType == IntType) ||
            type.strictEquals(UnsignedIntType) != (imageType == UnsignedIntType))
            throw std::invalid_argument("Storage texture image format does not match the sampled component type");
        if (entry.image->storageMipmapsDirty && texture.get("mipmapsAutoUpdate").strictEquals(true) &&
            (texture.get("generateMipmaps").strictEquals(true) || texture.get("mipmaps").get("length").toBoolean()))
            generateNodeStorageMipmaps(*entry.image);
    }
    return entry.image;
}

bool isNodeStorageTexture(const JSValue& texture) {
    return texture.isObject() && texture.get("isStorageTexture").strictEquals(true);
}

struct NodeTextureSnapshot {
    JSValue texture;
    std::shared_ptr<NodeDataTexture> entry;
    TextureRef image, sampler;
    bool storage = false, sampled = false;
};

TextureRef nodeTextureBinding(const JSValue& texture, VkDescriptorType kind, std::vector<NodeTextureSnapshot>& snapshots) {
    auto found = std::ranges::find_if(snapshots, [&](const auto& item) { return item.texture.strictEquals(texture); });
    if (found == snapshots.end()) {
        const bool storage = isNodeStorageTexture(texture);
        if (!storage && (!texture.isObject() || !texture.get("isDataTexture").strictEquals(true)))
            throw std::invalid_argument("Vulkan node texture binding requires a managed DataTexture or storage texture");
        snapshots.push_back({texture, nodeDataTexture(texture), {}, {}, storage});
        found = std::prev(snapshots.end());
    }
    auto& state = *found;
    if (kind == VK_DESCRIPTOR_TYPE_SAMPLER) {
        if (!state.sampler) state.sampler = nodeDataTextureSampler(texture, *state.entry);
        return state.sampler;
    }
    if (kind == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
        if (!state.sampled) {
            state.image = state.storage ? nodeStorageTextureImage(texture, *state.entry, true)
                                        : nodeDataTextureImage(texture, *state.entry);
            state.sampled = true;
        }
        return state.image;
    }
    if (kind == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && state.storage) {
        if (!state.image) state.image = nodeStorageTextureImage(texture, *state.entry, false);
        return state.image;
    }
    throw std::invalid_argument("Vulkan node texture does not match its reflected descriptor kind");
}

void drawNodeGraphics(const VulkanNodeRender::Draw& command) {
    if (!command.count || !command.instanceCount) return;
    if (rendering || recording || computing || disposing)
        throw std::logic_error("Cannot interrupt a Vulkan pass to draw a node program");
    requireTypedFramebuffer();
    struct ResetRendering {
        bool& value;
        ~ResetRendering() { value = false; }
    } reset{rendering};
    rendering = true;

    auto snapshot = nodeGraphicsState(command);
    auto draw = std::shared_ptr<ManagedProgramPrepared>(new ManagedProgramPrepared{}, [this](auto* value) {
        if (value->descriptorPool) api.vkDestroyDescriptorPool(device, value->descriptorPool, nullptr);
        delete value;
    });
    draw->gpu = nodeGraphicsProgram(command);
    const auto interfaces = draw->gpu->modules->interfaces();
    const auto geometry = command.geometry;
    const auto index = geometry.isObject() ? geometry.get("index") : JSValue{};
    BufferRef indexBuffer;
    std::uint64_t vertexRows = std::uint64_t(command.start) + command.count;
    if (!index.isNull() && !index.isUndefined()) {
        managedAttributes.get("update").call(managedAttributes, {index, 0x8893});
        const auto data = attributes->get(index);
        if (data.isUndefined()) throw std::logic_error("Node index upload did not retain its buffer");
        auto& cached = managedIndex(data.get("buffer"), data.get("type").toNumber());
        if (command.start > cached.values.size() || command.count > cached.values.size() - command.start)
            throw std::out_of_range("Node graphics index draw range exceeds the geometry");
        const auto selected = std::span<const std::uint32_t>(cached.values).subspan(command.start, command.count);
        vertexRows = std::uint64_t(*std::ranges::max_element(selected)) + 1;
        indexBuffer = cached.resource;
        draw->buffers.push_back(indexBuffer);
    }

    std::vector<VkVertexInputBindingDescription> vertexBindings;
    std::vector<VkVertexInputAttributeDescription> vertexAttributes;
    std::vector<VkBuffer> vertexBuffers;
    std::vector<VkDeviceSize> offsets;
    for (const auto& input : interfaces[0].inputs) {
        if (input.builtIn >= 0 || input.location == UINT32_MAX) continue;
        const auto mapped = std::ranges::find(command.attributes, input.location, &VulkanNodeRender::Attribute::location);
        if (mapped == command.attributes.end()) throw std::invalid_argument("Missing node vertex attribute at location " +
            std::to_string(input.location));
        const auto attribute = (mapped->attribute.isNull() || mapped->attribute.isUndefined()) ?
            geometry.get("attributes").get(mapped->name) : mapped->attribute;
        if (attribute.isNull() || attribute.isUndefined())
            throw std::invalid_argument("Missing node geometry attribute: " + mapped->name);
        auto pointer = nodeAttributePointer(attribute);
        using Scalar = VulkanShaderInterface::Numeric::Scalar;
        const auto scalar = input.numeric.scalar;
        const auto components = std::max(input.numeric.components, 1u);
        if (input.component || input.numeric.width != 32 || input.numeric.columns ||
            !input.array.dimensions.empty() || components > 4 ||
            (scalar != Scalar::FloatingPoint && scalar != Scalar::SignedInteger && scalar != Scalar::UnsignedInteger))
            throw std::invalid_argument("Unsupported node vertex interface at " + mapped->name);
        const auto required = pointer.divisor ? std::uint64_t(command.instanceCount) : vertexRows;
        VkFormat format;
        BufferRef buffer;
        if (scalar == Scalar::FloatingPoint) {
            const auto bound = boundInput(pointer, components);
            if (double(required) > bound->snapshot->count) throw std::out_of_range("Node vertex attribute is too short");
            buffer = bound->vertices[false];
            format = managedFloatVertexFormat(components);
        } else {
            const bool isSigned = scalar == Scalar::SignedInteger;
            if (pointer.normalized || !(isSigned ? managedSignedPointer(pointer.type) : managedUnsignedPointer(pointer.type)))
                throw std::invalid_argument("Node vertex attribute signedness differs from WGSL input");
            pointer.integer = true;
            auto& bound = managedIntegerInput(pointer, components);
            if (required > bound.rows) throw std::out_of_range("Node integer vertex attribute is too short");
            buffer = bound.buffer;
            format = managedIntegerVertexFormat(components, isSigned);
        }
        const auto binding = std::uint32_t(vertexBindings.size());
        if (input.location >= computeLimits.maxVertexInputAttributes || binding >= computeLimits.maxVertexInputBindings)
            throw std::invalid_argument("Node graphics exceeds Vulkan vertex input limits");
        vertexBindings.push_back({binding, 4 * components,
            pointer.divisor ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
        vertexAttributes.push_back({input.location, binding, format, 0});
        vertexBuffers.push_back(buffer->buffer);
        offsets.push_back(0);
        draw->buffers.push_back(std::move(buffer));
    }
    for (const auto& uniform : command.uniforms) {
        if (uniform.bytes.size() > computeLimits.maxUniformBufferRange)
            throw std::out_of_range("Node graphics uniform exceeds maxUniformBufferRange");
        if (!snapshot.blocks.emplace(VulkanProgramUniforms::Key{uniform.set, uniform.binding},
                std::vector<std::byte>(uniform.bytes.begin(), uniform.bytes.end())).second)
            throw std::invalid_argument("Duplicate node graphics uniform binding");
    }
    for (const auto& storage : command.storage) {
        if (!snapshot.storage.emplace(VulkanProgramUniforms::Key{storage.set, storage.binding},
                uploadComputeStorage(storage.attribute)).second)
            throw std::invalid_argument("Duplicate node graphics storage binding");
    }

    std::vector<NodeTextureSnapshot> textureResources;
    const auto addTexture = [&](const VulkanNodeRender::TextureBinding& texture, TextureRef resource) {
        for (const auto& stage : interfaces) {
            for (const auto& descriptor : stage.descriptors) {
                if (descriptor.set == texture.set && descriptor.binding == texture.binding &&
                    descriptor.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE &&
                    resource->config.viewType != nodeImageViewType(descriptor))
                    throw std::invalid_argument("Texture image dimension does not match the graphics shader");
            }
        }
        if (resource->target.get() == active.get())
            throw std::invalid_argument("A node cannot sample its active color attachment");
        if (!snapshot.samplers.emplace(VulkanProgramUniforms::Key{texture.set, texture.binding},
                std::vector<TextureRef>{std::move(resource)}).second)
            throw std::invalid_argument("Duplicate node graphics texture binding");
    };
    const auto addStorageImage = [&](const VulkanNodeRender::TextureBinding& texture, TextureRef resource) {
        for (const auto& stage : interfaces) {
            for (const auto& descriptor : stage.descriptors) {
                if (descriptor.set != texture.set || descriptor.binding != texture.binding) continue;
                if (!descriptor.imageReadOnly)
                    throw std::invalid_argument("Storage texture bindings are read-only in graphics shaders");
                if (descriptor.count != 1 || !descriptor.arrayDimensions.empty())
                    throw std::invalid_argument("Node graphics requires individual storage image descriptors");
                if (resource->config.viewType != nodeImageViewType(descriptor))
                    throw std::invalid_argument("Texture image dimension does not match the graphics shader");
                if (resource->config.format != nodeStorageImageFormat(descriptor.imageFormat))
                    throw std::invalid_argument("Storage texture image format does not match the graphics shader");
            }
        }
        const auto view = storageTextureView(*resource, texture.mipLevel);
        if (!snapshot.storageImages.emplace(VulkanProgramUniforms::Key{texture.set, texture.binding},
                ManagedProgramDrawSnapshot::StorageImage{resource, view}).second)
            throw std::invalid_argument("Duplicate node graphics storage image binding");
        // Three.js Bindings marks mipmaps dirty for read-only storage bindings, too.
        if (resource->config.levels > 1 && texture.texture.get("mipmapsAutoUpdate").strictEquals(true))
            resource->storageMipmapsDirty = true;
    };
    const auto& sets = draw->gpu->layout->description().sets;
    for (const auto& texture : command.textures) {
        // Tint can remove a sampler when the graph only reads explicit texels.
        if (texture.set >= sets.size()) continue;
        const auto& bindings = sets[texture.set];
        const auto binding = std::ranges::find_if(bindings, [&](const auto& entry) { return entry.binding == texture.binding; });
        if (binding == bindings.end()) continue;
        if (texture.texture.isHostObject("three.Texture")) {
            if (binding->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
                throw std::invalid_argument("A host texture cannot bind as a storage image");
            continue;
        }
        if (binding->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
            addStorageImage(texture, nodeTextureBinding(texture.texture, binding->descriptorType, textureResources));
        } else if (binding->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER ||
                   binding->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
            addTexture(texture, nodeTextureBinding(texture.texture, binding->descriptorType, textureResources));
        } else {
            throw std::invalid_argument("Node Vulkan textures require separate image and sampler bindings");
        }
    }
    try {
        beginFrame(false, false, activeClearColor, activeClearAlpha, false, nullptr,
                   !snapshot.storage.empty() || !snapshot.storageImages.empty());
        for (const auto& texture : command.textures) {
            if (texture.texture.isHostObject("three.Texture")) addTexture(texture, nodeGraphicsTexture(texture.texture));
        }
        if (command.mode == 2) throw std::invalid_argument("WebGPU node graphics has no line-loop topology");
        managedProgramDescriptors(snapshot, *draw);
        const auto pipeline = managedProgramPipeline(snapshot, *draw->gpu, command.mode, vertexBindings, vertexAttributes);
        managedProgramPrepared.push_back(draw);
        for (const auto& buffer : draw->buffers) buffer->usedEpoch = recordingEpoch;
        applyViewportAndScissor(true);
        api.vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        if (!vertexBuffers.empty()) api.vkCmdBindVertexBuffers(commandBuffer, 0, std::uint32_t(vertexBuffers.size()),
            vertexBuffers.data(), offsets.data());
        if (!draw->descriptors.empty()) api.vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
            draw->gpu->layout->handle(), 0, std::uint32_t(draw->descriptors.size()), draw->descriptors.data(), 0, nullptr);
        if (indexBuffer) {
            api.vkCmdBindIndexBuffer(commandBuffer, indexBuffer->buffer, 0, VK_INDEX_TYPE_UINT32);
            api.vkCmdDrawIndexed(commandBuffer, command.count, command.instanceCount, command.start, 0, 0);
        } else api.vkCmdDraw(commandBuffer, command.count, command.instanceCount, command.start, 0);
        endFrame();
        clearManagedProgramFrame();
    } catch (...) {
        abortFrame();
        clearManagedProgramFrame();
        throw;
    }
}
