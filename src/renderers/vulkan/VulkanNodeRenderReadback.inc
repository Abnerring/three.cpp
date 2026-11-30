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
        if (textureIndex >= entry->images.size())
            throw JSRangeError("RenderTarget readback attachment index is out of range");
        const auto stored = entry->textures[textureIndex].lock();
        if (!stored || !stored->strictEquals(attachment))
            throw std::invalid_argument("RenderTarget attachment has changed since its last render");
        const auto [binding, layers] = entry->colorShapes[textureIndex];
        if (faceIndex >= layers)
            throw JSRangeError("RenderTarget readback face or layer is out of range");

        VulkanTextureCommands::ReadPixels read;
        read.readBuffer = 0x8ce0 + textureIndex; // COLOR_ATTACHMENT0
        // readRenderTargetPixelsAsync always copies from mip level zero.
        read.read = managedTextureCommands->framebufferStorage(entry->framebuffer);
        if (faceIndex) {
            const auto image = managedTextureCommands->storage(entry->images[textureIndex]);
            auto view = std::make_shared<ManagedFramebufferStorage>(lifecycle);
            constexpr std::uint32_t texCube = 0x8513, firstCubeFace = 0x8515;
            view->texture(read.readBuffer, image, binding == texCube ? firstCubeFace + faceIndex : binding,
                          0, int(faceIndex));
            read.read = std::move(view);
        }
        if (!read.read) throw std::invalid_argument("RenderTarget framebuffer is unavailable");
        const auto color = managedReadColor(read.read, read.readBuffer);
        if (!color.image) throw std::invalid_argument("RenderTarget color attachment is unavailable");
        if (color.mip != 0) throw std::logic_error("Vulkan render target base framebuffer must use mip level zero");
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
        read.x = int(x);
        read.y = int(y);
        read.width = int(readWidth);
        read.height = int(readHeight);
        read.format = format.format;
        read.type = format.type;
        read.asynchronous = true;
        if (readManagedFramebuffer(read) != 0)
            throw std::invalid_argument("Vulkan render target pixel copy failed");
        if (const auto pending = std::static_pointer_cast<ManagedFramebufferReadback>(read.pending)) {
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
