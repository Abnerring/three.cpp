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

    try {
        beginFrame(false, false, activeClearColor, activeClearAlpha, false, nullptr, !snapshot.storage.empty());
        for (const auto& texture : command.textures) {
            auto resource = nodeGraphicsTexture(texture.texture);
            if (resource->target.get() == active.get())
                throw std::invalid_argument("A node cannot sample its active color attachment");
            if (!snapshot.samplers.emplace(VulkanProgramUniforms::Key{texture.set, texture.binding},
                    std::vector<TextureRef>{std::move(resource)}).second)
                throw std::invalid_argument("Duplicate node graphics texture binding");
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
