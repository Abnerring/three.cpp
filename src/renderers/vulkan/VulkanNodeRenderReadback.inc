static JSValue nodeRenderReadbackArray(const JSValue& constructor, const std::vector<std::byte>& bytes) {
    const ArrayBuffer buffer(bytes.size());
    Uint8Array view(buffer);
    for (std::size_t i = 0; i < bytes.size(); ++i) view[i] = std::to_integer<std::uint8_t>(bytes[i]);
    return constructor.construct({nativeArrayBuffer(buffer)});
}

static JSValue finishNodeRenderReadback(const JSValue&, const std::vector<JSValue>&,
                                        const std::vector<JSValue>& captures) {
    const auto pending = std::static_pointer_cast<ManagedFramebufferReadback>(
        captures[0].hostPayload("VulkanNodeRender.Readback"));
    JSValue result;
    try {
        const auto status = pending->submission->clientWait(0);
        if (status == 0x911b) { // TIMEOUT_EXPIRED
            queueHostTask(JSValue::function(finishNodeRenderReadback, captures), 1);
            return {};
        }
        if (status != 0x911a && status != 0x911c)
            throw std::runtime_error("Vulkan render target readback fence failed");
        result = nodeRenderReadbackArray(captures[1], pending->takePixels());
    } catch (...) {
        captures[3].call({}, {nativeExceptionValue(std::current_exception())});
        return {};
    }
    captures[2].call({}, {result});
    return {};
}

JSValue readNodeRenderTargetPixelsAsync(const JSValue& target, std::uint32_t x, std::uint32_t y,
                                       std::uint32_t readWidth, std::uint32_t readHeight,
                                       std::uint32_t textureIndex, std::uint32_t faceIndex) {
    const auto capability = createNativePromiseCapability();
    try {
        if (!target.isObject() || !target.get("isRenderTarget").strictEquals(true))
            throw JSTypeError("Expected a RenderTarget for pixel readback");
        const auto attachment = target.get("textures").get(JSValue(textureIndex));
        const auto entry = std::ranges::find_if(nodeRenderTargets, [&](const auto& cached) {
            const auto owner = cached.owner.lock();
            return owner && owner->strictEquals(target);
        });
        if (entry == nodeRenderTargets.end())
            throw std::invalid_argument("RenderTarget has no allocated Vulkan color attachments");
        if (currentCommonRenderer) entry->users.retain();
        if (textureIndex >= entry->images.size())
            throw JSRangeError("RenderTarget readback attachment index is out of range");
        const auto stored = entry->textures[textureIndex].lock();
        if (!stored || !stored->strictEquals(attachment))
            throw std::invalid_argument("RenderTarget attachment has changed since its last render");
        const auto storage = std::dynamic_pointer_cast<ManagedTextureStorage>(
            managedTextureCommands->storage(entry->images[textureIndex]));
        if (!storage) throw std::invalid_argument("RenderTarget color attachment is unavailable");
        const auto& shape = storage->shape;
        const auto slices = shape.type() == VK_IMAGE_TYPE_3D ? shape.mipDepth(0) : shape.layers();
        if (faceIndex >= slices)
            throw JSRangeError("RenderTarget readback face, layer or depth slice is out of range");

        // The selected texture is copied from mip zero using its array layer or z offset.
        const auto color = managedTransferTextureColor(*storage, 0, faceIndex);
        if (!color.image) throw std::invalid_argument("RenderTarget color attachment is unavailable");
        if (!color.allowsTransfer(VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
            throw std::invalid_argument("Reading an external XR color image requires TRANSFER_SRC usage");
        // Node rendering maps the viewport directly to top-left Vulkan image coordinates.
        if (x > color.width || y > color.height || readWidth > color.width - x || readHeight > color.height - y)
            throw JSRangeError("RenderTarget readback rectangle is out of range");
        const auto format = managedReadFormat(color.format);
        const char* arrayType;
        switch (format.type) {
            case 0x1401: arrayType = "Uint8Array"; break;
            case 0x140b: arrayType = "Uint16Array"; break; // IEEE 754 half-float bits
            case 0x1406: arrayType = "Float32Array"; break;
            default: throw std::invalid_argument("Unsupported Vulkan render target readback format");
        }
        const auto constructor = nativeGlobalBinding(arrayType);
        VulkanTextureCommands::ReadPixels read;
        read.x = int(x);
        read.y = int(y);
        read.width = int(readWidth);
        read.height = int(readHeight);
        read.format = format.format;
        read.type = format.type;
        read.asynchronous = true;
        if (readManagedColorPixels(read, color) != 0)
            throw std::invalid_argument("Vulkan render target pixel copy failed");
        if (const auto pending = std::static_pointer_cast<ManagedFramebufferReadback>(read.pending)) {
            pending->submission->user = currentCommonRenderer;
            const auto token = JSValue::hostObject(pending, pending.get(), "VulkanNodeRender.Readback");
            queueHostTask(JSValue::function(finishNodeRenderReadback,
                {token, constructor, capability.resolve, capability.reject}));
        } else {
            capability.resolve.call({}, {nodeRenderReadbackArray(constructor, {})});
        }
    } catch (...) {
        capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
    }
    return capability.promise;
}
