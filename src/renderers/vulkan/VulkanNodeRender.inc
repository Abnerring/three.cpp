// Included inside VulkanRenderer::Impl, after the shared graphics and compute helpers.
std::shared_ptr<ManagedProgramGpu> nodeGraphicsProgram(const VulkanNodeRender::Draw& command) {
    for (auto& program : nodeGraphicsPipelines) {
        if (program.vertexEntry == command.vertexEntry && program.fragmentEntry == command.fragmentEntry &&
            std::ranges::equal(program.vertex, command.vertex) && std::ranges::equal(program.fragment, command.fragment)) {
            program.users.retain();
            return program.gpu;
        }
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

// The classic renderer owns its own WebGLAttributes cache. Keep modern uploads
// independent so deleting one leaves classic VAOs and their buffers intact.
struct NodeAttributes {
    explicit NodeAttributes(const JSValue& gl) : buffers(gl) {}
    WebGLAttributes buffers;
    JSWeakMap calls;
};
std::unique_ptr<NodeAttributes> nodeAttributes;
struct NodeAttributeUpload {
    JSWeakValue key;
    JSValue buffer;
    RendererUsers users;
    std::weak_ptr<BufferAttribute> native;
    EventDispatcher::Listener listener;
};
std::unordered_map<const void*, NodeAttributeUpload> nodeAttributeUploads;
std::size_t nextNodeAttributePrune = 64;

void removeNodeAttribute(const void* id) {
    auto found = nodeAttributeUploads.find(id);
    if (found == nodeAttributeUploads.end()) return;
    auto entry = std::move(found->second);
    nodeAttributeUploads.erase(found);
    if (auto native = entry.native.lock()) native->removeEventListener("dispose", entry.listener);
    if (auto key = entry.key.lock()) nodeAttributes->buffers.remove(*key);
    else managedGL.get("deleteBuffer").call(managedGL, {entry.buffer});
}

void releaseNodeAttributes(const void* user) {
    std::vector<const void*> retired;
    for (auto& [id, upload] : nodeAttributeUploads)
        if (upload.users.release(user)) retired.push_back(id);
    for (const auto id : retired) removeNodeAttribute(id);
    pruneBoundInputs();
    const auto gone = [&](const JSWeakValue& weak) {
        const auto key = weak.lock();
        return !key || !attributeCommands->hasStorage(*key);
    };
    std::erase_if(managedIndices, [&](const auto& entry) { return gone(entry.buffer); });
    std::erase_if(managedIntegerInputs, [&](const auto& entry) {
        return entry.pointer.enabled && gone(entry.owner);
    });
}

JSValue uploadNodeAttribute(const JSValue& attribute, std::uint32_t target, const JSValue& info) {
    if (!nodeAttributes) nodeAttributes = std::make_unique<NodeAttributes>(managedGL);
    const auto callId = info.get("render").get("calls");
    const auto key = attribute.get("isInterleavedBufferAttribute").toBoolean() ? attribute.get("data") : attribute;
    // Geometries.updateAttribute shares a call ID across all views of the same buffer.
    if (!nodeAttributes->calls.get(key).strictEquals(callId)) {
        nodeAttributes->buffers.update(key, target);
        nodeAttributes->calls.set(key, callId);
    }
    const auto data = nodeAttributes->buffers.get(key);
    if (data.isUndefined()) return data;
    const auto buffer = data.get("buffer");
    // GLBufferAttribute wraps caller-provided storage and keeps its original lifetime.
    if (key.get("isGLBufferAttribute").toBoolean()) return data;
    const auto id = buffer.hostPayload("VulkanBufferCommands.Buffer").get();
    if (nodeAttributeUploads.size() >= nextNodeAttributePrune) {
        std::vector<const void*> expired;
        for (const auto& [handle, upload] : nodeAttributeUploads)
            if (upload.key.expired()) expired.push_back(handle);
        for (const auto handle : expired) removeNodeAttribute(handle);
        nextNodeAttributePrune = std::max<std::size_t>(64, nodeAttributeUploads.size() * 2);
    }
    auto [it, fresh] = nodeAttributeUploads.try_emplace(id);
    auto& entry = it->second;
    if (fresh) {
        entry.key = JSWeakValue(key);
        entry.buffer = buffer;
        if (key.isHostObject("three.BufferAttribute")) {
            const auto native = std::dynamic_pointer_cast<BufferAttribute>(::vertexAttribute(key));
            entry.native = native;
            entry.listener = native->addEventListener("dispose", [weak = std::weak_ptr<Lifecycle>(lifecycle), id](auto&) {
                if (const auto lifetime = weak.lock(); lifetime && lifetime->owner)
                    lifetime->owner->removeNodeAttribute(id);
            });
        }
    } else entry.users.retain();
    return data;
}

VulkanBindingCommands::Attribute nodeAttributePointer(const JSValue& attribute, const JSValue& info) {
    const auto data = uploadNodeAttribute(attribute, 0x8892, info);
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
    const bool depthTest = !material.isObject() || !material.get("depthTest").strictEquals(false);
    int depthFunction = AlwaysDepth;
    if (depthTest) {
        auto value = material.isObject() ? material.get("depthFunc") : JSValue(LessEqualDepth);
        if (nodeReversedDepthBuffer) value = ThreeUtils::nativeReversedDepthFuncs().get(value);
        const double function = value.type() == JSValue::Type::Number ? value.toNumber() : -1;
        if (function >= NeverDepth && function <= NotEqualDepth && std::trunc(function) == function) {
            depthFunction = int(function);
        } else {
            ThreeUtils::error({"WebGPUPipelineUtils: Invalid depth function.", value});
            depthFunction = -1;
        }
    }
    ManagedProgramDrawSnapshot snapshot;
    snapshot.state = {
        .depthTest = depthTest, .depthWrite = flag("depthWrite", true),
        .colorWrite = flag("colorWrite", true), .transparent = flag("transparent", false),
        .blending = int(number("blending", NormalBlending)),
        .premultipliedAlpha = flag("premultipliedAlpha", false),
        .depthFunc = depthFunction,
        .wireframe = flag("wireframe", false), .polygonOffset = material.isObject() && material.get("polygonOffset").strictEquals(true),
        .polygonOffsetFactor = number("polygonOffsetFactor", 0), .polygonOffsetUnits = number("polygonOffsetUnits", 0)
    };
    snapshot.side = int(number("side", FrontSide));
    snapshot.frontFaceCW = command.frontFaceCW;
    if (nodeReversedDepthBuffer) {
        snapshot.state.polygonOffsetFactor = -snapshot.state.polygonOffsetFactor;
        snapshot.state.polygonOffsetUnits = -snapshot.state.polygonOffsetUnits;
    }
    snapshot.nodeCoordinates = true;
    populateNodeBlendState(snapshot, material, command.attachmentBlendModes);
    return snapshot;
}

JSValue nodeTextureValue(const JSValue& texture) {
    if (texture.isHostObject("three.Texture")) {
        const auto typed = std::static_pointer_cast<Texture>(texture.hostPayload("three.Texture"));
        const auto publicTexture = TextureRuntime::numericDataTextureValue(*typed);
        if (!publicTexture.isUndefined()) return publicTexture;
    }
    return texture;
}

TextureRef nodeGraphicsTexture(const JSValue& texture) {
    if (!texture.isHostObject("three.Texture"))
        throw std::invalid_argument("Node Vulkan texture binding requires a native texture");
    auto typed = std::static_pointer_cast<Texture>(texture.hostPayload("three.Texture"));
    if (typed->isRenderTargetTexture) return renderTargetTexture(typed, true);
    std::shared_ptr<TextureEntry> binding;
    return updateTexture(typed, binding, currentCommonRenderer);
}

struct NodeDataTexture {
    struct Sampler {
        TextureRef resource;
        std::array<double, 7> key{};
    };
    JSWeakValue owner, disposeListener;
    std::weak_ptr<EventDispatcher> typedDisposals;
    EventDispatcher::Listener typedDisposeListener;
    RendererUsers users;
    TextureRef image;
    std::array<Sampler, 2> samplers;
    JSValue depthImage, multisampleDepthImage;
    std::optional<double> version;
    // The color texture has been sampled but does not belong to a framebuffer yet.
    std::optional<double> unattachedColorVersion;
    bool placeholder = true;
    bool initialized = false;
    bool skipDepthVersionUpdates = false;

    ~NodeDataTexture() {
        if (const auto dispatcher = typedDisposals.lock())
            dispatcher->removeEventListener("dispose", typedDisposeListener);
    }
};
std::vector<std::shared_ptr<NodeDataTexture>> nodeDataTextures;
std::map<std::pair<VkFormat, VkImageViewType>, TextureRef> nodeDefaultImages;

struct NodeRenderTarget {
    using Subresource = std::pair<std::uint32_t, std::uint32_t>;
    // Color layers from the XR host can use a different order from the depth and MSAA layers.
    using ViewKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;

    struct SubresourceFramebuffer {
        JSValue framebuffer, resolveFramebuffer;
    };
    JSWeakValue owner, disposeListener;
    RendererUsers users;
    JSValue framebuffer, multisampleFramebuffer;
    JSValue depthImage, multisampleDepthImage;
    JSWeakValue depthTexture, implicitDepthMips;
    std::vector<JSValue> images;
    // Color storage survives framebuffer rebuilds when only depth changes.
    std::map<Subresource, std::vector<JSValue>> multisampleColors;
    std::vector<JSWeakValue> textures;
    std::vector<std::uint32_t> formats, mipLevels;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> colorShapes;
    std::map<ViewKey, SubresourceFramebuffer> subresourceFramebuffers;
    std::shared_ptr<const VulkanXRImage> xrImage;
    std::uint32_t width = 0, height = 0, depthFormat = 0, samples = 1;
    std::uint32_t requestedSamples = 0;
    std::size_t xrViewCount = 0;
    bool resolveColor = true, depthAttached = false, stencilAttached = false;
    bool useArrayDepth = false;
    bool simpleExplicitDepth = false, depthViewCached = false;
    bool passOpen = false;

    JSValue drawFramebuffer() const {
        return samples > 1 ? multisampleFramebuffer : framebuffer;
    }

    bool ownsDrawFramebuffer(const JSValue& value) const {
        return drawFramebuffer().strictEquals(value) || std::ranges::any_of(subresourceFramebuffers, [&](const auto& item) {
            return item.second.framebuffer.strictEquals(value);
        });
    }

    JSValue colorResolveFramebuffer(const JSValue& draw) const {
        if (drawFramebuffer().strictEquals(draw)) return framebuffer;
        const auto selected = std::ranges::find_if(subresourceFramebuffers, [&](const auto& item) {
            return item.second.framebuffer.strictEquals(draw);
        });
        return selected == subresourceFramebuffers.end() ? JSValue{} : selected->second.resolveFramebuffer;
    }
};
std::vector<NodeRenderTarget> nodeRenderTargets;
JSValue nodeRenderFramebuffer = nullptr;
Vector4 nodeRenderSavedViewport, nodeRenderSavedScissor;
bool nodeRenderSavedScissorTest = false;

static JSValue nodeFramebufferCall(const JSValue& gl, const char* name, const std::vector<JSValue>& args = {}) {
    return gl.get(name).call(gl, args);
}

void releaseNodeSubresourceFramebuffer(const JSValue& gl, const NodeRenderTarget::SubresourceFramebuffer& level) {
    if (!level.framebuffer.isUndefined()) nodeFramebufferCall(gl, "deleteFramebuffer", {level.framebuffer});
    if (!level.resolveFramebuffer.isUndefined()) nodeFramebufferCall(gl, "deleteFramebuffer", {level.resolveFramebuffer});
}

void releaseNodeRenderTarget(const JSValue& gl, const NodeRenderTarget& entry, bool releaseColors = true,
                             bool keepMSAA = false) {
    for (const auto& item : entry.subresourceFramebuffers) releaseNodeSubresourceFramebuffer(gl, item.second);
    nodeFramebufferCall(gl, "deleteFramebuffer", {entry.framebuffer});
    if (!entry.multisampleFramebuffer.isUndefined())
        nodeFramebufferCall(gl, "deleteFramebuffer", {entry.multisampleFramebuffer});
    if (!keepMSAA)
        for (const auto& [subresource, colors] : entry.multisampleColors)
            for (const auto& attachment : colors)
                nodeFramebufferCall(gl, "deleteRenderbuffer", {attachment});
    if (releaseColors)
        for (const auto& image : entry.images) nodeFramebufferCall(gl, "deleteTexture", {image});
}

auto findNodeDataTexture(const JSValue& texture) {
    std::erase_if(nodeDataTextures, [](const auto& entry) { return entry->owner.expired(); });
    return std::ranges::find_if(nodeDataTextures, [&](const auto& entry) {
        const auto owner = entry->owner.lock();
        return owner && owner->strictEquals(texture);
    });
}

using RetiredTextureListeners = std::vector<std::pair<JSValue, JSValue>>;

void forgetNodeTargetColors(const NodeRenderTarget& target, RetiredTextureListeners& listeners) {
    for (const auto& weak : target.textures) {
        const auto texture = weak.lock();
        if (!texture) continue;
        const auto found = findNodeDataTexture(*texture);
        if (found == nodeDataTextures.end()) continue;
        if (const auto listener = (*found)->disposeListener.lock()) listeners.emplace_back(*texture, *listener);
        nodeDataTextures.erase(found);
    }
}

// A WebGPU pass descriptor retains its original view after the texture is
// recreated. Keep Vulkan's backing resource alive and reject the same submit.
bool nodeDepthViewWasDestroyed(const NodeRenderTarget& target) {
    if (!target.depthViewCached) return false;
    const auto texture = target.depthTexture.lock();
    if (!texture) return true;
    const auto found = findNodeDataTexture(*texture);
    return found == nodeDataTextures.end() || !target.depthImage.strictEquals((*found)->depthImage);
}

void reportDestroyedNodeDepthView() {
    ThreeUtils::error({"WebGPURenderer: Destroyed depth texture used in a render target submission."});
}

void retireNodeDataTexture(const JSValue& texture, const std::shared_ptr<NodeDataTexture>& entry) {
    const auto found = findNodeDataTexture(texture);
    if (found == nodeDataTextures.end() || *found != entry) return;
    const auto listener = entry->disposeListener.lock();
    nodeDataTextures.erase(found);
    if (listener) texture.get("removeEventListener").call(texture, {"dispose", *listener});
}

void listenNodeDataTexture(const JSValue& texture, const std::shared_ptr<NodeDataTexture>& entry) {
    const auto token = JSValue::hostObject(lifecycle, lifecycle.get(), "VulkanRenderer.Lifecycle");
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
        renderer.retireNodeDataTexture(texture, entry);
        return {};
    }, {token, listenerIdentity});
    listenerIdentity.set("listener", listener);
    entry->disposeListener = JSWeakValue(listener);
    texture.get("addEventListener").call(texture, {"dispose", listener});
    if (const auto dispatcher = TextureRuntime::numericDataTextureDisposals(texture)) {
        entry->typedDisposals = dispatcher;
        entry->typedDisposeListener = dispatcher->addEventListener("dispose",
            [lifetime = std::weak_ptr(lifecycle), weakEntry = std::weak_ptr(entry)](Event&) {
                const auto state = lifetime.lock();
                const auto cached = weakEntry.lock();
                if (!state || !state->owner || !cached) return;
                if (const auto owner = cached->owner.lock()) state->owner->retireNodeDataTexture(*owner, cached);
            });
    }
    entry->initialized = true;
}

std::shared_ptr<NodeDataTexture> nodeDataTexture(const JSValue& texture, bool listenImmediately = true) {
    const auto found = findNodeDataTexture(texture);
    if (found != nodeDataTextures.end()) {
        const auto entry = *found;
        entry->users.retain();
        if (listenImmediately && !entry->initialized) listenNodeDataTexture(texture, entry);
        return entry;
    }
    const auto entry = std::make_shared<NodeDataTexture>();
    entry->owner = JSWeakValue(texture);
    nodeDataTextures.push_back(entry);
    if (listenImmediately) {
        try {
            listenNodeDataTexture(texture, entry);
        } catch (...) {
            std::erase(nodeDataTextures, entry);
            throw;
        }
    }
    return entry;
}

void releaseOwnedNodeDepthTexture(const JSValue& owner, const JSValue& texture) {
    if (!texture.isObject() || !texture.get("renderTarget").strictEquals(owner)) return;
    const auto found = findNodeDataTexture(texture);
    if (found == nodeDataTextures.end()) return;
    const auto listener = (*found)->disposeListener.lock();
    nodeDataTextures.erase(found);
    if (listener) texture.get("removeEventListener").call(texture, {"dispose", *listener});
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
    for (auto& target : nodeRenderTargets) {
        const auto owner = target.owner.lock();
        const auto listener = target.disposeListener.lock();
        if (owner && listener) {
            try { owner->get("removeEventListener").call(*owner, {"dispose", *listener}); } catch (...) {}
        }
    }
    nodeRenderTargets.clear();
    nodeRenderFramebuffer = nullptr;
}

void releaseRendererResources(const void* user) {
    if (rendering || recording || computing)
        throw std::logic_error("Cannot release Vulkan renderer resources during a submission");

    // Each asynchronous transfer owns its command buffer and fence. Wait only
    // for transfers belonging to the renderer that is going away.
    std::erase_if(computeReads, [&](const auto& item) {
        const auto& read = item.second;
        if (read->user != user) return false;
        if (read->fence)
            check(api.vkWaitForFences(device, 1, &read->fence, VK_TRUE, UINT64_MAX), "vkWaitForFences(compute release)");
        return true;
    });
    std::erase_if(pendingManagedReads, [&](const auto& read) {
        if (!read->owner) return true; // takePixels() already released its fence.
        if (read->user != user) return false;
        if (read->fence)
            check(api.vkWaitForFences(device, 1, &read->fence, VK_TRUE, UINT64_MAX), "vkWaitForFences(framebuffer release)");
        read->release();
        return true;
    });
    std::erase_if(computeReadbackBuffers, [&](auto& entry) { return entry.users.release(user); });
    std::erase_if(computePrograms, [&](auto& program) {
        if (!program->users.release(user)) return false;
        api.vkDestroyPipeline(device, program->pipeline, nullptr);
        return true;
    });
    std::erase_if(nodeGraphicsPipelines, [&](auto& program) { return program.users.release(user); });

    // Unlink caches before invoking user-overridable removeEventListener.
    std::vector<std::pair<JSValue, JSValue>> listeners;
    const auto retireListener = [&](const JSWeakValue& owner, const JSWeakValue& callback) {
        const auto object = owner.lock(), listener = callback.lock();
        if (object && listener) listeners.emplace_back(*object, *listener);
    };
    std::erase_if(computeStorage, [&](auto& entry) {
        if (!entry.users.release(user)) return false;
        retireListener(entry.attribute, entry.listener);
        return true;
    });
    for (auto it = nodeRenderTargets.begin(); it != nodeRenderTargets.end();) {
        if (it->users.release(user)) {
            if (it->ownsDrawFramebuffer(nodeRenderFramebuffer)) setNodeRenderTarget(nullptr, 0, 0);
            releaseNodeRenderTarget(managedTextureCommands->object(), *it);
            retireListener(it->owner, it->disposeListener);
            it = nodeRenderTargets.erase(it);
            continue;
        }
        // The color and depth caches also serve texture bindings. Retain all
        // attachments still reachable through another renderer's target.
        const auto retainAttachment = [&](const JSValue& texture) {
            const auto data = findNodeDataTexture(texture);
            if (data == nodeDataTextures.end()) return;
            (*data)->users.retain(it->users.first);
            for (auto owner : it->users.others) (*data)->users.retain(owner);
        };
        for (const auto& weak : it->textures)
            if (const auto texture = weak.lock()) retainAttachment(*texture);
        if (const auto depth = it->depthTexture.lock()) retainAttachment(*depth);
        if (const auto mips = it->implicitDepthMips.lock())
            for (const auto& mip : mips->keys()) retainAttachment(mips->get(mip));
        ++it;
    }
    std::erase_if(nodeDataTextures, [&](auto& entry) {
        if (!entry->users.release(user)) return false;
        retireListener(entry->owner, entry->disposeListener);
        return true;
    });
    std::erase_if(nodeDefaultImages, [](const auto& item) { return item.second.use_count() == 1; });
    for (auto it = textureCache.begin(); it != textureCache.end();) {
        const auto entry = it++;
        if (entry->second->users.release(user)) removeTexture(entry->first);
    }
    releaseNodeAttributes(user);
    for (const auto& [owner, listener] : listeners)
        owner.get("removeEventListener").call(owner, {"dispose", listener});
}

std::uint32_t nodeColorTextureFormat(const JSValue& texture) {
    const auto format = texture.get("format").toNumber();
    const auto type = texture.get("type").toNumber();
    if (format == RGBAFormat) {
        if (type == UnsignedByteType) return texture.get("colorSpace").strictEquals(SRGBColorSpace) ? 0x8c43 : 0x8058;
        if (type == HalfFloatType) return 0x881a;
        if (type == FloatType) return 0x8814;
    } else if (format == RGFormat) {
        if (type == UnsignedByteType) return 0x822b;
        if (type == HalfFloatType) return 0x822f;
        if (type == FloatType) return 0x8230;
    } else if (format == RedFormat) {
        if (type == UnsignedByteType) return 0x8229;
        if (type == HalfFloatType) return 0x822d;
        if (type == FloatType) return 0x822e;
    }
    throw std::invalid_argument("Unsupported Vulkan node color texture format or type");
}

std::uint32_t nodeColorTextureMipLevels(const JSValue& texture, std::uint32_t width, std::uint32_t height) {
    const auto explicitLevels = nodeInputInteger(texture.get("mipmaps").get("length"), "render target mip count");
    if (explicitLevels) return explicitLevels;
    return texture.get("generateMipmaps").strictEquals(true) ? std::bit_width(std::max(width, height)) : 1u;
}

// The managed texture's logical format carries its component type. The native
// attachment uses the exact VkFormat of the supplied image, including BGRA.
static std::uint32_t nodeXRColorFormat(VkFormat format) {
    switch (format) {
    case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_R8G8B8A8_UNORM: return 0x8058;
    case VK_FORMAT_B8G8R8A8_SRGB: case VK_FORMAT_R8G8B8A8_SRGB: return 0x8c43;
    case VK_FORMAT_R16G16B16A16_SFLOAT: return 0x881a;
    default: throw std::invalid_argument("Unsupported Vulkan XR color attachment format");
    }
}

JSValue createNodeDepthTexture(const TextureConfig& config, VkSampleCountFlagBits samples,
                               const ManagedTextureShape& shape) {
    initializeManagedTextureCommands();
    const auto gl = managedTextureCommands->object();
    const auto handle = nodeFramebufferCall(gl, "createTexture");
    const auto storage = std::dynamic_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(handle));
    if (!storage) throw std::logic_error("Vulkan node depth texture storage is unavailable");

    // Establish the handle's target for framebufferTexture2D/Layer without
    // changing the current framebuffer or any texture bindings.
    const auto activeUnit = nodeFramebufferCall(gl, "getParameter", {0x84e0});
    const auto binding = managedTextureCommands->boundTexture(
        std::uint32_t(activeUnit.toNumber()) - 0x84c0, shape.target);
    nodeFramebufferCall(gl, "bindTexture", {shape.target, handle});
    nodeFramebufferCall(gl, "bindTexture", {shape.target, binding});
    storage->allocateNodeDepth(config, samples, shape);
    return handle;
}

static std::uint32_t nodeDepthAttachmentFormat(const JSValue& texture) {
    const auto format = texture.get("format").toNumber(), type = texture.get("type").toNumber();
    if (format == DepthFormat) {
        if (type == UnsignedShortType) return 0x81a5;
        if (type == UnsignedIntType) return 0x81a6;
        if (type == FloatType) return 0x8cac;
    } else if (format == DepthStencilFormat) {
        if (type == UnsignedInt248Type) return 0x88f0;
        if (type == FloatType) return 0x8cad;
    }
    throw std::invalid_argument("Unsupported Vulkan node depth texture format or type");
}

std::uint32_t nodeDepthStorageFormat(std::uint32_t format) const {
    if (format == 0x8cac && !nodeDepth32FloatSupported)
        throw std::invalid_argument("Float depth textures require Vulkan D32_SFLOAT");
    if (format == 0x8cad && !nodeDepth32FloatStencil8Supported)
        throw std::invalid_argument("Float depth-stencil textures require Vulkan D32_SFLOAT_S8_UINT");
    if (format == 0x88f0 && packedNodeDepthFormat == VK_FORMAT_D32_SFLOAT_S8_UINT) return 0x8cad;
    return format == 0x81a6 && depthFormat == VK_FORMAT_D32_SFLOAT ? 0x8cacu : format;
}

static std::uint32_t nodeImplicitDepthFormat(bool stencil, bool reversed) {
    if (stencil) return reversed ? 0x8cadu : 0x88f0u;
    return reversed ? 0x8cacu : 0x81a6u;
}

void publishNodeDepthImage(NodeDataTexture& data, const JSValue& image, const JSValue& multisampleImage) {
    const auto storage = std::static_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(image));
    data.depthImage = image;
    data.multisampleDepthImage = multisampleImage;
    data.image = storage->resource;
    data.placeholder = false;
}

// Keep the logical depth type when depth24plus uses the screen's 32-bit backing format.
TextureConfig nodeDepthTextureConfig(std::uint32_t format) const {
    auto config = managedTextureFormat(format);
    config.format = managedTextureFormat(nodeDepthStorageFormat(format)).format;
    return config;
}

void updateNodeScreenDepth(bool stencil, bool reversedDepth, std::uint32_t samples, bool copyingDepth) {
    ensureBoundTarget();
    auto& screen = *active;
    // Rendering caches the canvas pass descriptor. A depth copy calls getDepthBuffer directly.
    const bool sampleChange = screen.nodeScreenDepthFormat && screen.nodeScreenDepthSamples != samples;
    if (screen.nodeScreenDepthFormat && !sampleChange && !copyingDepth) return;
    const auto logical = nodeImplicitDepthFormat(stencil, reversedDepth);
    const bool initialStencil = depthStencilAspects(screen.depthAttachmentFormat) & VK_IMAGE_ASPECT_STENCIL_BIT;
    const auto previous = screen.nodeScreenDepthFormat ? screen.nodeScreenDepthFormat :
        nodeImplicitDepthFormat(initialStencil, nodeReversedDepthBuffer);
    if (previous != logical || sampleChange) {
        const auto format = reversedDepth ? nodeDepthTextureConfig(logical).format :
            (stencil ? packedNodeDepthFormat : depthFormat);
        if (format == VK_FORMAT_UNDEFINED) throw std::invalid_argument("Unsupported Vulkan screen depth format");
        // A new logical depth format is a new WebGPU texture, even if its VkFormat is unchanged.
        // Preserve the canvas color image and replace only its companion depth image and framebuffer.
        Image depth;
        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        try {
            createImage(depth, format, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                VK_IMAGE_USAGE_TRANSFER_DST_BIT, depthStencilAspects(format), 1, screen.width, screen.height);
            const VkImageView views[] = {screen.color.view, depth.view};
            VkFramebufferCreateInfo create{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            create.renderPass = renderPassFor(screen.colorFormat, format);
            create.attachmentCount = 2;
            create.pAttachments = views;
            create.width = screen.width;
            create.height = screen.height;
            create.layers = 1;
            check(api.vkCreateFramebuffer(device, &create, nullptr, &framebuffer), "vkCreateFramebuffer(node screen depth)");
        } catch (...) {
            destroyImage(depth);
            throw;
        }
        api.vkDestroyFramebuffer(device, screen.framebuffer, nullptr);
        destroyImage(screen.depth);
        screen.framebuffer = framebuffer;
        screen.depth = depth;
        screen.depthAttachmentFormat = format;
        screen.screenColorInitialized |= (screen.initializedLayers & 1u) != 0;
        screen.screenDepthInitialized = false;
        screen.initializedLayers = 0;
    }
    screen.nodeScreenDepthFormat = logical;
    screen.nodeScreenDepthSamples = samples;
}

JSValue nodeTargetDepthTexture(const JSValue& target, std::uint32_t mip) const {
    if (!target.isObject()) return nullptr;
    const auto explicitTexture = target.get("depthTexture");
    if (explicitTexture.toBoolean()) return explicitTexture;
    const auto cached = std::ranges::find_if(nodeRenderTargets, [&](const auto& entry) {
        const auto owner = entry.owner.lock();
        return owner && owner->strictEquals(target);
    });
    if (cached != nodeRenderTargets.end()) {
        if (const auto mips = cached->implicitDepthMips.lock()) {
            const auto texture = mips->get(JSValue(mip));
            if (texture.isObject()) return texture;
        }
    }
    return nullptr;
}

void setNodeRenderTarget(const JSValue& target, std::uint32_t face, std::uint32_t mip, bool reversedDepth = false,
                         bool bindForDrawing = true, const std::shared_ptr<const VulkanXRImage>& xrImage = {},
                         std::uint32_t xrLayer = 0, std::size_t xrViewCount = 0) {
    if (rendering || recording || computing || disposing)
        throw std::logic_error("Cannot switch a Vulkan node target during a pass");
    const bool defaultTarget = target.isNull() || target.isUndefined();
    if (defaultTarget && !bindForDrawing) throw JSTypeError("Expected a RenderTarget");
    if (defaultTarget && nodeRenderFramebuffer.isNull()) return;
    initializeManagedTextureCommands();
    const auto gl = managedTextureCommands->object();
    constexpr std::uint32_t framebuffer = 0x8d40, color0 = 0x8ce0, renderbuffer = 0x8d41;
    constexpr std::uint32_t tex2D = 0x0de1, tex3D = 0x806f, texCube = 0x8513, firstCubeFace = 0x8515, texArray = 0x8c1a;
    const auto setRectangles = [&](const Vector4& view, const Vector4& scissor, bool test) {
        currentViewport.copy(view);
        currentScissor.copy(scissor);
        currentScissorTest = test;
        retainValidRectangle(currentViewport, gpuViewport);
        retainValidRectangle(currentScissor, gpuScissor);
    };
    if (defaultTarget) {
        nodeFramebufferCall(gl, "bindFramebuffer", {framebuffer, nullptr});
        selectManagedFramebuffer();
        nodeRenderFramebuffer = nullptr;
        setRectangles(nodeRenderSavedViewport, nodeRenderSavedScissor, nodeRenderSavedScissorTest);
        return;
    }
    if (!target.isObject() || !target.get("isRenderTarget").strictEquals(true))
        throw std::invalid_argument("Expected a node RenderTarget");
    if (target.get("multiview").toBoolean())
        throw std::invalid_argument("Vulkan node render targets do not yet support multiview attachments");
    const bool volumeTarget = target.get("isRenderTarget3D").toBoolean();
    auto depthTexture = target.get("depthTexture");
    const bool explicitDepth = depthTexture.isObject();
    // WebGPUUtils.getSampleCount selects between single-sample and four-sample images.
    const auto requestedSamples = nodeInputInteger(target.get("samples"), "render target sample count");
    const auto samples = requestedSamples >= 4 ? 4u : 1u;
    if (volumeTarget && samples > 1)
        throw std::invalid_argument("Vulkan node 3D render targets require a single sample");
    if (depthTexture.toBoolean() && (!depthTexture.get("isDepthTexture").strictEquals(true) ||
                          depthTexture.get("isCubeTexture").toBoolean()))
        throw std::invalid_argument("Vulkan node explicit depth attachments require a DepthTexture");
    const auto resolveColor = target.get("resolveColorBuffer").strictEquals(true);
    const auto attachments = target.get("textures");
    const auto count = nodeInputInteger(attachments.get("length"), "render target attachment count");
    const auto size = VulkanNodeRender::getTextureSize(count ? attachments.get(JSValue(0)) : depthTexture);
    const auto targetWidth = nodeInputInteger(size.width, "render target width");
    const auto targetHeight = nodeInputInteger(size.height, "render target height");
    if (xrImage && (count != 1 || targetWidth != xrImage->width || targetHeight != xrImage->height))
        throw std::invalid_argument("A Vulkan XR image must match the render target's sole color attachment and extent");
    const auto maxColors = nodeFramebufferCall(gl, "getParameter", {0x8cdf}).toNumber();
    const auto maxOutputs = nodeFramebufferCall(gl, "getParameter", {0x8824}).toNumber();
    if (!targetWidth || !targetHeight || count > maxColors || count > maxOutputs ||
        (!count && !depthTexture.isObject()))
        throw std::invalid_argument("Invalid Vulkan node render target dimensions or attachment count");
    if (mip && samples > 1)
        throw std::invalid_argument("Multisampled Vulkan node render targets require mip level zero");
    const bool stencil = target.get("stencilBuffer").toBoolean();
    const bool depth = target.get("depthBuffer").toBoolean();
    const bool useDepth = depth || stencil;
    std::vector<JSValue> textures;
    std::vector<std::uint32_t> formats, mipLevels;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> colorShapes;
    textures.reserve(count);
    formats.reserve(count);
    mipLevels.reserve(count);
    colorShapes.reserve(count);
    const auto maxPlaneExtent = std::max(targetWidth, targetHeight);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto texture = attachments.get(JSValue(i));
        if (!texture.isObject() || !texture.get("isRenderTargetTexture").strictEquals(true) ||
            std::ranges::any_of(textures, [&](const auto& other) { return texture.strictEquals(other); }))
            throw std::invalid_argument("Vulkan node render target attachments must be distinct render target textures");
        const bool cube = texture.get("isCubeTexture").strictEquals(true);
        const bool volume = texture.get("isData3DTexture").strictEquals(true) || texture.get("is3DTexture").strictEquals(true);
        const bool array = !cube && !volume && (texture.get("isArrayTexture").strictEquals(true) ||
                                               texture.get("isDataArrayTexture").strictEquals(true));
        if (volume != volumeTarget || (volume && cube))
            throw std::invalid_argument("Vulkan node 3D color attachments require a RenderTarget3D");
        if (xrImage && (cube || volume))
            throw std::invalid_argument("A Vulkan XR color attachment must be a 2D image or array");
        const auto layers = cube ? 6u : (array || volume) ?
            nodeInputInteger(i ? VulkanNodeRender::getTextureSize(texture).depth : size.depth, "render target depth") : 1u;
        if (!layers || (!volume && face >= layers))
            throw std::out_of_range("Vulkan node render target face or layer is out of range");
        if (cube && targetWidth != targetHeight)
            throw std::invalid_argument("Vulkan node cube render targets must be square");
        const bool arrayImage = array || (xrImage && xrImage->arrayLayers > 1);
        colorShapes.emplace_back(volume ? tex3D : cube ? texCube : arrayImage ? texArray : tex2D, layers);
        formats.push_back(xrImage ? nodeXRColorFormat(xrImage->format) : nodeColorTextureFormat(texture));
        const auto levels = nodeColorTextureMipLevels(texture, targetWidth, targetHeight);
        const auto maxExtent = volume ? std::max(maxPlaneExtent, layers) : maxPlaneExtent;
        const auto maxLevels = std::uint32_t(std::bit_width(maxExtent));
        if ((xrImage && levels != 1) || levels > maxLevels || mip >= levels)
            throw std::out_of_range("Vulkan node render target mip level exceeds the allocated texture chain");
        if (volume && face >= std::max(1u, layers >> mip))
            throw std::out_of_range("Vulkan node render target slice is out of range for its mip level");
        mipLevels.push_back(levels);
        textures.push_back(std::move(texture));
    }
    const auto targetRect = [&](const char* name) {
        const auto value = target.get(name);
        return Vector4(std::floor(value.get("x").toNumber()), std::floor(value.get("y").toNumber()),
                       std::floor(std::ldexp(value.get("z").toNumber(), -int(mip))),
                       std::floor(std::ldexp(value.get("w").toNumber(), -int(mip))));
    };
    const auto targetViewport = targetRect("viewport"), targetScissor = targetRect("scissor");
    const auto targetScissorTest = target.get("scissorTest").toBoolean();
    const auto colorLayers = nodeInputInteger(size.depth, "render target layers");
    auto current = std::ranges::find_if(nodeRenderTargets, [&](const auto& entry) {
        const auto owner = entry.owner.lock();
        return owner && owner->strictEquals(target);
    });
    // The target's dispose listener retains these textures. The backend keeps a weak
    // reference, so the texture.renderTarget back-reference does not root a dead target.
    const auto oldMips = current != nodeRenderTargets.end() ? current->implicitDepthMips.lock() : std::nullopt;
    auto implicitMips = oldMips ? *oldMips : JSValue::object(nullptr);
    if (!depthTexture.toBoolean()) depthTexture = implicitMips.get(JSValue(mip));
    bool hasArrayDepth = depthTexture.isObject() && depthTexture.get("image").get("depth").toNumber() > 1;
    // The native draw path rebinds its framebuffer between commands of one pass.
    // A mip created after the base may already report the full image depth. Keep
    // its selected view until the next pass updates the target, just as WebGPU does.
    if (hasArrayDepth && current != nodeRenderTargets.end() && current->passOpen) {
        const auto activeDepth = current->depthTexture.lock();
        if (activeDepth && activeDepth->strictEquals(depthTexture)) hasArrayDepth = current->useArrayDepth;
    }
    const bool useArrayDepth = (useDepth || depthTexture.isObject()) && colorLayers > 1 &&
        (target.get("useArrayDepthTexture").toBoolean() || hasArrayDepth);
    const bool createImplicit = !depthTexture.isObject() && useDepth;
    if (createImplicit) {
        depthTexture = nativeDepthTextureConstructor().construct();
        depthTexture.set("format", stencil ? DepthStencilFormat : DepthFormat);
        depthTexture.set("type", reversedDepth ? FloatType : stencil ? UnsignedInt248Type : UnsignedIntType);
        auto image = depthTexture.get("image");
        image.set("width", targetWidth >> mip);
        image.set("height", targetHeight >> mip);
        image.set("depth", colorLayers);
        depthTexture.set("renderTarget", target);
    }
    const bool requestedSamplesChanged = current == nodeRenderTargets.end() || current->requestedSamples != requestedSamples;
    // Texture allocation normalizes zero to one; the pass descriptor uses the raw value.
    const bool sampleCountChanged = requestedSamplesChanged && (current == nodeRenderTargets.end() ||
        std::max(1u, current->requestedSamples) != std::max(1u, requestedSamples));
    const bool hasDepthTexture = depthTexture.isObject();
    // Layered MSAA renders to separate attachments and samples the primary array.
    const bool splitDepth = useArrayDepth && samples > 1;
    const auto depthTarget = useArrayDepth ? texArray : tex2D;
    const auto depthFormat = hasDepthTexture ? nodeDepthAttachmentFormat(depthTexture) : 0u;
    const bool packedDepth = depthFormat == 0x88f0 || depthFormat == 0x8cad;
    if (useDepth && stencil && !packedDepth)
        throw std::invalid_argument("A Vulkan node stencil attachment needs a depth-stencil texture");
    std::shared_ptr<NodeDataTexture> depthData;
    std::uint32_t depthWidth = 0, depthHeight = 0, depthLayers = 1;
    if (hasDepthTexture) {
        auto image = depthTexture.get("image");
        auto texture = depthTexture;
        texture.set("isArrayTexture", useArrayDepth);
        const auto depthOwner = depthTexture.get("renderTarget");
        const auto mipWidth = targetWidth >> mip, mipHeight = targetHeight >> mip;
        if (depthOwner.strictEquals(target)) {
            if (current == nodeRenderTargets.end() || current->width != targetWidth || current->height != targetHeight) {
                texture.set("needsUpdate", true);
                image.set("width", mipWidth);
                image.set("height", mipHeight);
                image.set("depth", useArrayDepth ? colorLayers : 1u);
            }
            if (sampleCountChanged)
                texture.set("needsUpdate", true);
        } else if (useDepth && depthOwner.toBoolean()) {
            const auto ownerSamples = nodeInputInteger(depthOwner.get("samples"), "depth texture owner sample count");
            if ((ownerSamples >= 4 ? 4u : 1u) != samples)
                throw std::invalid_argument("A shared node depth texture must match the selected sample count");
        }
        depthWidth = std::max(1u, nodeInputInteger(image.get("width"), "depth texture width"));
        depthHeight = std::max(1u, nodeInputInteger(image.get("height"), "depth texture height"));
        if (useArrayDepth) {
            depthLayers = nodeInputInteger(image.get("depth"), "depth texture layers");
            if (!depthLayers || (useDepth && face >= depthLayers))
                throw std::out_of_range("Vulkan node depth texture layer is out of range");
        }
        if (useDepth && (depthWidth != std::max(1u, mipWidth) || depthHeight != std::max(1u, mipHeight)))
            throw std::invalid_argument("The node depth texture must match the selected color mip dimensions");
        depthData = nodeDataTexture(depthTexture);
    }
    const ManagedTextureShape depthShape{depthTarget, depthLayers};
    const auto primarySamples = splitDepth ? VK_SAMPLE_COUNT_1_BIT : VkSampleCountFlagBits(samples);
    const auto depthVersion = hasDepthTexture ? depthTexture.get("version").toNumber() : -1;
    const auto depthConfig = depthFormat ? nodeDepthTextureConfig(depthFormat) : TextureConfig{};
    const bool reuseDepth = depthData && depthData->image && !depthData->depthImage.isUndefined() &&
        depthData->version == depthVersion &&
        depthData->image->config.format == depthConfig.format && depthData->image->config.type == depthConfig.type &&
        depthData->image->config.width == depthWidth && depthData->image->config.height == depthHeight &&
        depthData->image->config.viewType == depthShape.view() &&
        depthData->image->config.arrayLayers == depthShape.layers() && depthData->image->samples == primarySamples &&
        splitDepth == !depthData->multisampleDepthImage.isUndefined();
    const auto oldDraw = managedTextureCommands->boundFramebuffer(0x8ca9);
    const auto oldRead = managedTextureCommands->boundFramebuffer(0x8ca8);
    const bool sizeOrSamplesChanged = current == nodeRenderTargets.end() || current->width != targetWidth ||
        current->height != targetHeight || sampleCountChanged;
    if (sizeOrSamplesChanged && !target.get("isXRRenderTarget").strictEquals(true))
        for (auto& texture : textures) texture.set("needsUpdate", true);
    const bool sameTextures = current != nodeRenderTargets.end() &&
        std::ranges::equal(current->textures, textures, [](const auto& weak, const auto& value) {
            const auto previous = weak.lock();
            return previous && previous->strictEquals(value);
        });
    const bool matchingColors = sameTextures && current->width == targetWidth && current->height == targetHeight &&
        current->samples == samples && current->formats == formats && current->mipLevels == mipLevels &&
        current->colorShapes == colorShapes;
    const bool reuseColors = matchingColors && current->xrImage == xrImage;
    if (xrImage) xrViewCount = std::max(xrViewCount, std::size_t(face) + 1);
    const bool reuseMSAA = matchingColors && samples > 1 && ((!xrImage && !current->xrImage) ||
        (xrImage && current->xrImage && xrImage->format == current->xrImage->format && current->xrViewCount == xrViewCount));
    const bool simpleExplicitDepth = explicitDepth && depth && samples == 1 && !mip && !face && !volumeTarget &&
        !xrImage && colorLayers == 1 && !hasArrayDepth && depthShape.view() == VK_IMAGE_VIEW_TYPE_2D &&
        std::ranges::all_of(mipLevels, [](auto levels) { return levels == 1; });
    const auto previousDepth = reuseColors && current->depthViewCached ? current->depthTexture.lock() : std::nullopt;
    const bool keepDepthView = simpleExplicitDepth && previousDepth && previousDepth->strictEquals(depthTexture) &&
        !sizeOrSamplesChanged && !requestedSamplesChanged && current->depthFormat == depthFormat && current->stencilAttached == stencil;
    if (keepDepthView && (!depthData->image || depthData->version != depthVersion)) {
        auto config = depthConfig;
        config.width = depthWidth;
        config.height = depthHeight;
        config.mag = config.min = VK_FILTER_NEAREST;
        const auto replacement = createNodeDepthTexture(config, VK_SAMPLE_COUNT_1_BIT, {});
        publishNodeDepthImage(*depthData, replacement, {});
        depthData->version = depthVersion;
    }
    const bool cached = keepDepthView || (reuseColors && (samples == 1 || reuseMSAA) && current->depthFormat == depthFormat &&
        current->useArrayDepth == useArrayDepth &&
        current->depthAttached == depth && current->stencilAttached == stencil &&
        (hasDepthTexture ? reuseDepth && current->depthImage.strictEquals(depthData->depthImage) :
                         current->depthImage.isUndefined()));
    const auto createFramebuffer = [&] {
        const auto handle = nodeFramebufferCall(gl, "createFramebuffer");
        const auto storage = std::static_pointer_cast<ManagedFramebufferStorage>(managedTextureCommands->framebufferStorage(handle));
        storage->nodeRenderTarget = true;
        return handle;
    };
    NodeRenderTarget next;
    if (!cached) {
        next.framebuffer = createFramebuffer();
        next.samples = samples;
        if (samples > 1) next.multisampleFramebuffer = createFramebuffer();
    }
    auto& entry = cached ? *current : next;
    JSValue selected = entry.drawFramebuffer();
    const auto subresource = NodeRenderTarget::Subresource{mip, face};
    const auto colorLayer = xrImage ? xrLayer : face;
    const auto viewKey = NodeRenderTarget::ViewKey{mip, face, colorLayer};
    NodeRenderTarget::SubresourceFramebuffer newLevel;
    std::vector<JSValue> newLevelColors;
    const auto attachTexture = [&](std::uint32_t attachment, std::uint32_t binding, const JSValue& image,
                                   std::uint32_t level, std::uint32_t layer) {
        if (binding == texArray || binding == tex3D) {
            nodeFramebufferCall(gl, "framebufferTextureLayer", {framebuffer, attachment, image, level, layer});
        } else {
            nodeFramebufferCall(gl, "framebufferTexture2D",
                {framebuffer, attachment, binding == texCube ? firstCubeFace + layer : tex2D, image, level});
        }
    };
    const auto attachColors = [&](std::uint32_t level, std::uint32_t layer) {
        auto outputs = JSValue::array();
        for (std::uint32_t i = 0; i < count; ++i) {
            attachTexture(color0 + i, colorShapes[i].first, entry.images[i], level, layer);
            outputs.get("push").call(outputs, {color0 + i});
        }
        nodeFramebufferCall(gl, "drawBuffers", {outputs});
        return outputs;
    };
    const auto attachDepthTexture = [&](const JSValue& image, std::uint32_t layer) {
        const auto attachment = stencil ? (depth ? 0x821au : 0x8d20u) : 0x8d00u;
        attachTexture(attachment, depthTarget, image, 0, useArrayDepth ? layer : 0);
    };
    const auto attachMultisampleColors = [&](const JSValue& draw, const JSValue& outputs,
                                             std::vector<JSValue>& multisampleAttachments) {
        const auto oldRenderbuffer = managedTextureCommands->boundRenderbuffer();
        const bool allocate = multisampleAttachments.empty();
        multisampleAttachments.reserve(count);
        nodeFramebufferCall(gl, "bindFramebuffer", {framebuffer, draw});
        try {
            for (std::uint32_t i = 0; i < count; ++i) {
                if (allocate) {
                    const auto attachment = nodeFramebufferCall(gl, "createRenderbuffer");
                    multisampleAttachments.push_back(attachment);
                    nodeFramebufferCall(gl, "bindRenderbuffer", {renderbuffer, attachment});
                    if (xrImage) {
                        const auto storage = std::static_pointer_cast<ManagedRenderbufferStorage>(
                            managedTextureCommands->renderbufferStorage(attachment));
                        storage->allocateFormat({xrImage->format, VK_IMAGE_ASPECT_COLOR_BIT}, targetWidth, targetHeight, samples);
                    } else {
                        nodeFramebufferCall(gl, "renderbufferStorageMultisample",
                            {renderbuffer, samples, formats[i], targetWidth, targetHeight});
                    }
                }
                nodeFramebufferCall(gl, "framebufferRenderbuffer",
                    {framebuffer, color0 + i, renderbuffer, multisampleAttachments[i]});
            }
            nodeFramebufferCall(gl, "drawBuffers", {outputs});
        } catch (...) {
            nodeFramebufferCall(gl, "bindRenderbuffer", {renderbuffer, oldRenderbuffer});
            throw;
        }
        nodeFramebufferCall(gl, "bindRenderbuffer", {renderbuffer, oldRenderbuffer});
    };
    auto previousView = currentViewport, previousScissor = currentScissor;
    const auto previousScissorTest = currentScissorTest;
    try {
        if (!cached) {
            nodeFramebufferCall(gl, "bindFramebuffer", {framebuffer, next.framebuffer});
            next.owner = JSWeakValue(target);
            next.width = targetWidth;
            next.height = targetHeight;
            next.xrImage = xrImage;
            next.xrViewCount = xrViewCount;
            next.formats = formats;
            next.mipLevels = mipLevels;
            next.colorShapes = colorShapes;
            next.depthFormat = depthFormat;
            next.implicitDepthMips = JSWeakValue(implicitMips);
            next.depthAttached = depth;
            next.stencilAttached = stencil;
            next.useArrayDepth = useArrayDepth;
            const std::array textureBindings{tex2D, tex3D, texCube, texArray};
            std::array<JSValue, textureBindings.size()> oldTextures;
            for (std::size_t i = 0; i < textureBindings.size(); ++i)
                oldTextures[i] = managedTextureCommands->boundTexture(0, textureBindings[i]);
            const auto oldUnit = nodeFramebufferCall(gl, "getParameter", {0x84e0});
            nodeFramebufferCall(gl, "activeTexture", {0x84c0});
            const auto oldRenderbuffer = managedTextureCommands->boundRenderbuffer();
            const auto restoreBindings = [&] {
                for (std::size_t i = 0; i < textureBindings.size(); ++i)
                    nodeFramebufferCall(gl, "bindTexture", {textureBindings[i], oldTextures[i]});
                nodeFramebufferCall(gl, "activeTexture", {oldUnit});
                nodeFramebufferCall(gl, "bindRenderbuffer", {renderbuffer, oldRenderbuffer});
            };
            try {
                if (reuseMSAA) next.multisampleColors = current->multisampleColors;
                if (reuseColors) {
                    next.images = current->images;
                    next.textures = current->textures;
                } else {
                    for (std::uint32_t i = 0; i < count; ++i) {
                        const auto image = nodeFramebufferCall(gl, "createTexture");
                        next.images.push_back(image);
                        next.textures.emplace_back(textures[i]);
                        const auto [binding, layers] = colorShapes[i];
                        nodeFramebufferCall(gl, "bindTexture", {binding, image});
                        nodeFramebufferCall(gl, "texParameteri", {binding, 0x2800, 0x2600});
                        // The managed texture image view must expose the full mip chain.
                        nodeFramebufferCall(gl, "texParameteri", {binding, 0x2801, 0x2700});
                        if (xrImage) {
                            auto storage = std::static_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(image));
                            storage->config = managedTextureFormat(formats[i]);
                            storage->config.format = xrImage->format;
                            storage->config.width = targetWidth;
                            storage->config.height = targetHeight;
                            storage->shape = {binding, xrImage->arrayLayers};
                            storage->config.arrayLayers = xrImage->arrayLayers;
                            storage->config.viewType = storage->shape.view();
                            storage->immutable = true;
                            // A runtime image is already allocated at every supplied layer.
                            storage->resource = std::make_shared<TextureResource>();
                            storage->resource->config = storage->config;
                            storage->resource->image.image = xrImage->image;
                            storage->resource->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                            storage->resource->xrImage = xrImage;
                        } else if (binding == texArray || binding == tex3D) {
                            nodeFramebufferCall(gl, "texStorage3D",
                                {binding, mipLevels[i], formats[i], targetWidth, targetHeight, layers});
                        } else {
                            nodeFramebufferCall(gl, "texStorage2D",
                                {binding, mipLevels[i], formats[i], targetWidth, targetHeight});
                        }
                    }
                }
                const auto outputs = attachColors(0, 0);
                if (samples > 1) attachMultisampleColors(selected, outputs, next.multisampleColors[{0, 0}]);
                if (hasDepthTexture) {
                    next.depthTexture = JSWeakValue(depthTexture);
                    if (reuseDepth) {
                        next.depthImage = depthData->depthImage;
                        next.multisampleDepthImage = depthData->multisampleDepthImage;
                    } else {
                        auto config = depthConfig;
                        config.width = depthWidth;
                        config.height = depthHeight;
                        config.mag = config.min = VK_FILTER_NEAREST;
                        next.depthImage = createNodeDepthTexture(config, primarySamples, depthShape);
                        if (splitDepth)
                            next.multisampleDepthImage = createNodeDepthTexture(config, VkSampleCountFlagBits(samples), depthShape);
                    }
                    if (useDepth && depthWidth == targetWidth && depthHeight == targetHeight)
                        attachDepthTexture(splitDepth ? next.multisampleDepthImage : next.depthImage, 0);
                }
            } catch (...) {
                restoreBindings();
                throw;
            }
            restoreBindings();
        }
        if (mip || face || colorLayer) {
            if (const auto found = entry.subresourceFramebuffers.find(viewKey); found != entry.subresourceFramebuffers.end()) {
                selected = found->second.framebuffer;
            } else {
                newLevel.framebuffer = createFramebuffer();
                selected = newLevel.framebuffer;
                if (samples > 1) newLevel.resolveFramebuffer = createFramebuffer();
                nodeFramebufferCall(gl, "bindFramebuffer",
                    {framebuffer, samples > 1 ? newLevel.resolveFramebuffer : selected});
                const auto outputs = attachColors(mip, colorLayer);
                if (samples > 1) {
                    const auto colors = entry.multisampleColors.find(subresource);
                    attachMultisampleColors(selected, outputs,
                        colors == entry.multisampleColors.end() ? newLevelColors : colors->second);
                }
                if (useDepth) {
                    attachDepthTexture(splitDepth ? entry.multisampleDepthImage : entry.depthImage, face);
                }
            }
        }
        nodeFramebufferCall(gl, "bindFramebuffer", {framebuffer, selected});
        if (bindForDrawing) {
            if (!selectManagedFramebuffer()) throw std::invalid_argument("Incomplete Vulkan node render target");
        } else {
            nodeFramebufferCall(gl, "bindFramebuffer", {0x8ca9, oldDraw});
            nodeFramebufferCall(gl, "bindFramebuffer", {0x8ca8, oldRead});
        }
    } catch (...) {
        nodeFramebufferCall(gl, "bindFramebuffer", {0x8ca9, oldDraw});
        nodeFramebufferCall(gl, "bindFramebuffer", {0x8ca8, oldRead});
        releaseNodeSubresourceFramebuffer(gl, newLevel);
        for (const auto& attachment : newLevelColors)
            nodeFramebufferCall(gl, "deleteRenderbuffer", {attachment});
        if (!cached) releaseNodeRenderTarget(gl, next, !reuseColors, reuseMSAA);
        throw;
    }
    if (!newLevel.framebuffer.isUndefined()) entry.subresourceFramebuffers.emplace(viewKey, std::move(newLevel));
    if (!newLevelColors.empty()) entry.multisampleColors.emplace(subresource, std::move(newLevelColors));
    if (createImplicit) implicitMips.set(JSValue(mip), depthTexture);
    RetiredTextureListeners retiredListeners;
    if (!cached) {
        if (current == nodeRenderTargets.end()) {
            const auto token = JSValue::hostObject(lifecycle, lifecycle.get(), "VulkanRenderer.Lifecycle");
            const auto listener = JSValue::function(+[](const JSValue& source, const auto&, const auto& captures) -> JSValue {
                const auto lifetime = std::static_pointer_cast<Lifecycle>(captures[0].hostPayload("VulkanRenderer.Lifecycle"));
                if (!lifetime || !lifetime->owner) return {};
                auto& renderer = *lifetime->owner;
                const auto found = std::ranges::find_if(renderer.nodeRenderTargets, [&](const auto& entry) {
                    const auto owner = entry.owner.lock();
                    return owner && owner->strictEquals(source);
                });
                if (found == renderer.nodeRenderTargets.end()) return {};
                if (found->ownsDrawFramebuffer(renderer.nodeRenderFramebuffer))
                    renderer.setNodeRenderTarget(nullptr, 0, 0);
                const auto retired = std::move(*found);
                renderer.nodeRenderTargets.erase(found);
                renderer.releaseNodeRenderTarget(renderer.managedTextureCommands->object(), retired);
                RetiredTextureListeners listeners;
                renderer.forgetNodeTargetColors(retired, listeners);
                for (const auto& [texture, callback] : listeners)
                    texture.get("removeEventListener").call(texture, {"dispose", callback});
                if (const auto depth = retired.depthTexture.lock()) renderer.releaseOwnedNodeDepthTexture(source, *depth);
                for (const auto& mip : captures[1].keys()) renderer.releaseOwnedNodeDepthTexture(source, captures[1].get(mip));
                if (const auto callback = retired.disposeListener.lock())
                    source.get("removeEventListener").call(source, {"dispose", *callback});
                return {};
            }, {token, implicitMips});
            next.disposeListener = JSWeakValue(listener);
            target.get("addEventListener").call(target, {"dispose", listener});
            nodeRenderTargets.push_back(std::move(next));
            current = std::prev(nodeRenderTargets.end());
        } else {
            next.disposeListener = current->disposeListener;
            next.users = std::move(current->users);
            // Swapping a runtime image replaces the storage of the same logical
            // texture. Keep its disposal listener and its renderer users.
            releaseNodeRenderTarget(gl, *current, !reuseColors, reuseMSAA);
            if (!sameTextures) forgetNodeTargetColors(*current, retiredListeners);
            *current = std::move(next);
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            auto data = nodeDataTexture(textures[i], false);
            const auto storage = std::dynamic_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(current->images[i]));
            data->image = storage->resource;
            data->unattachedColorVersion.reset();
            data->placeholder = false;
        }
        if (hasDepthTexture && !reuseDepth) {
            publishNodeDepthImage(*depthData, current->depthImage, current->multisampleDepthImage);
            depthData->version = depthVersion;
        }
    }
    if (requestedSamplesChanged) current->depthViewCached = false;
    current->simpleExplicitDepth = simpleExplicitDepth;
    if (depthData) depthData->skipDepthVersionUpdates = !simpleExplicitDepth;
    current->requestedSamples = requestedSamples;
    current->resolveColor = resolveColor;
    current->users.retain();
    if (bindForDrawing) {
        if (nodeRenderFramebuffer.isNull()) {
            nodeRenderSavedViewport = previousView;
            nodeRenderSavedScissor = previousScissor;
            nodeRenderSavedScissorTest = previousScissorTest;
        }
        nodeRenderFramebuffer = selected;
        setRectangles(targetViewport, targetScissor, targetScissorTest);
    }
    // The replacement must be fully published before calling user-overridable methods.
    for (const auto& [texture, callback] : retiredListeners)
        texture.get("removeEventListener").call(texture, {"dispose", callback});
}

// XR swapchains can advertise COLOR_ATTACHMENT without TRANSFER_DST. Resolve
// through a Vulkan subpass, so the runtime color image stays in its attachment
// layout and needs no transfer usage. The source stores its samples for any
// subsequent three.js pass that loads them.
void resolveNodeXRColor(ManagedFramebufferStorage& destination) {
    constexpr std::array outputs{0x8ce0u};
    const auto resolved = destination.target(outputs);
    const auto& source = active->managedColors.at(0);
    const auto& color = resolved->managedColors.at(0);
    if (!source.renderbuffer || !color.texture || !color.texture->xrImage ||
        source.format != color.format || resolved->width != active->width || resolved->height != active->height)
        throw std::logic_error("Incompatible Vulkan XR multisample resolve attachments");

    VkAttachmentDescription attachments[2]{};
    for (auto& attachment : attachments) {
        attachment.format = color.format;
        attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    attachments[0].samples = active->samples;
    attachments[0].loadOp = source.renderbuffer->initialized ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    if (!source.renderbuffer->initialized) attachments[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
    attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    const VkAttachmentReference msaa{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, output{1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &msaa;
    subpass.pResolveAttachments = &output;
    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dependency.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo passInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    passInfo.attachmentCount = 2;
    passInfo.pAttachments = attachments;
    passInfo.subpassCount = 1;
    passInfo.pSubpasses = &subpass;
    passInfo.dependencyCount = 1;
    passInfo.pDependencies = &dependency;
    VkRenderPass pass = VK_NULL_HANDLE;
    check(api.vkCreateRenderPass(device, &passInfo, nullptr, &pass), "vkCreateRenderPass(XR resolve)");
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    const auto destroy = [&] {
        if (framebuffer) api.vkDestroyFramebuffer(device, framebuffer, nullptr);
        api.vkDestroyRenderPass(device, pass, nullptr);
    };
    try {
        const VkImageView views[]{source.view, color.view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = pass;
        fb.attachmentCount = 2;
        fb.pAttachments = views;
        fb.width = active->width;
        fb.height = active->height;
        fb.layers = 1;
        check(api.vkCreateFramebuffer(device, &fb, nullptr, &framebuffer), "vkCreateFramebuffer(XR resolve)");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(api.vkResetCommandBuffer(textureCommandBuffer, 0), "vkResetCommandBuffer(XR resolve)");
        check(api.vkBeginCommandBuffer(textureCommandBuffer, &begin), "vkBeginCommandBuffer(XR resolve)");
        VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        render.framebuffer = framebuffer;
        render.renderPass = pass;
        render.renderArea.extent = {active->width, active->height};
        const VkClearValue clear{};
        render.clearValueCount = 1;
        render.pClearValues = &clear;
        api.vkCmdBeginRenderPass(textureCommandBuffer, &render, VK_SUBPASS_CONTENTS_INLINE);
        api.vkCmdEndRenderPass(textureCommandBuffer);
        check(api.vkEndCommandBuffer(textureCommandBuffer), "vkEndCommandBuffer(XR resolve)");
        check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(XR resolve)");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &textureCommandBuffer;
        check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(XR resolve)");
        check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(XR resolve)");
        source.renderbuffer->initialized = true;
    } catch (...) {
        destroy();
        throw;
    }
    destroy();
}

void resolveNodeRenderColor(const NodeRenderTarget& target) {
    if (!target.resolveColor || target.images.empty()) return;
    VulkanTextureCommands::Blit resolve;
    resolve.read = managedTextureCommands->framebufferStorage(nodeRenderFramebuffer);
    const auto destinationFramebuffer = target.colorResolveFramebuffer(nodeRenderFramebuffer);
    if (destinationFramebuffer.isNull() || destinationFramebuffer.isUndefined())
        throw std::logic_error("Missing Vulkan node color resolve framebuffer");
    const auto destination = std::dynamic_pointer_cast<ManagedFramebufferStorage>(
        managedTextureCommands->framebufferStorage(destinationFramebuffer));
    if (!resolve.read || !destination) throw std::logic_error("Unavailable Vulkan node color resolve framebuffer");
    if (target.xrImage) {
        resolveNodeXRColor(*destination);
        return;
    }
    resolve.draw = destination;
    resolve.source = resolve.destination = {0, 0, int(active->width), int(active->height)};
    resolve.mask = 0x4000; // COLOR_BUFFER_BIT
    resolve.filter = 0x2600; // NEAREST
    for (std::uint32_t i = 0; i < target.images.size(); ++i) {
        const std::array output{0x8ce0u + i};
        const auto* attachment = destination->color(output.front());
        if (!attachment) throw std::logic_error("Missing Vulkan node color resolve attachment");
        const auto color = managedTransferColor(*attachment);
        if (color.width != active->width || color.height != active->height)
            throw std::invalid_argument("Vulkan node multisample color resolve requires matching attachment sizes");
        resolve.readBuffer = output.front();
        resolve.drawBuffers = output;
        if (blitManagedFramebuffer(resolve) != 0)
            throw std::logic_error("Vulkan node multisample color resolve failed");
    }
}

static VulkanNodeRender::AttachmentClear makeNodeAttachmentClear(
    bool color, bool depth, bool stencil, const std::array<double, 4>& clearColor, double clearDepth,
    std::uint32_t clearStencil, std::vector<std::array<HIGH_PRECISION, 4>> attachmentColors) {
    const auto depthValue = static_cast<float>(clearDepth);
    if (depth && !(depthValue >= 0.f && depthValue <= 1.f))
        throw std::invalid_argument("Vulkan node clear depth must be between zero and one");
    return {clearColor, std::move(attachmentColors), depth ? std::optional(depthValue) : std::nullopt,
            stencil ? std::optional(clearStencil & 0xffu) : std::nullopt, color};
}

void recordNodeAttachmentClear(const VulkanNodeRender::AttachmentClear& clear) {
    const auto& [r, g, b, a] = clear.rgba;
    clearAttachments(clear.color, clear.depth.has_value(), Color{r, g, b}, a,
                     !active->managedAttachment && activeClearSRGB, false, clear.depth, clear.stencil,
                     clear.attachmentColors);
}

void clearNodeRenderAttachments(const VulkanNodeRender::AttachmentClear& clear) {
    try {
        beginFrame(false, false, activeClearColor, activeClearAlpha, false, nullptr, false, DepthInitialization::Zero);
        recordNodeAttachmentClear(clear);
        endFrame();
    } catch (...) {
        abortFrame();
        throw;
    }
}

void flushNodeRenderClear(VulkanNodeRender::PassState& pass) {
    if (!pass.pendingClear) return;
    clearNodeRenderAttachments(*pass.pendingClear);
    pass.pendingClear.reset();
}

void closeNodeRenderPass(VulkanNodeRender::PassState& pass) {
    if (!pass.previousPassOpen.has_value()) return;
    const auto current = std::ranges::find_if(nodeRenderTargets, [&](const auto& entry) {
        return entry.ownsDrawFramebuffer(pass.framebuffer);
    });
    if (current != nodeRenderTargets.end()) current->passOpen = *pass.previousPassOpen;
    pass.previousPassOpen.reset();
}

void requireNodeRenderPassAttachment(const VulkanNodeRender::PassState& pass) {
    if (pass.attachment.lock() != active)
        throw std::logic_error("The Vulkan node render pass attachment changed before submission");
}

void beginNodeRenderPass(VulkanNodeRender::PassState& pass, bool color, bool depth, bool stencil,
                         const JSValue& mrt, const std::array<double, 4>& clearColor,
                         double clearDepth, std::uint32_t clearStencil) {
    ensureBoundTarget();
    pass.attachment = active;
    std::vector<std::array<HIGH_PRECISION, 4>> attachmentColors;
    if (!nodeRenderFramebuffer.isNull()) {
        const auto framebuffer = nodeRenderFramebuffer;
        const auto current = std::ranges::find_if(nodeRenderTargets, [&](const auto& entry) {
            return entry.ownsDrawFramebuffer(framebuffer);
        });
        if (current != nodeRenderTargets.end()) {
            pass.framebuffer = framebuffer;
            pass.previousPassOpen = current->passOpen;
            current->passOpen = true;
            current->depthViewCached = current->simpleExplicitDepth;
            pass.multisampled = current->samples > 1;
            if (pass.multisampled) {
                const auto target = current->owner.lock();
                if (target) {
                    pass.discardColor = target->get("storeMultisampledColorBuffer").strictEquals(false);
                    pass.discardDepth = target->get("depthBuffer").toBoolean() &&
                        target->get("storeMultisampledDepthBuffer").strictEquals(false);
                    pass.discardStencil = target->get("stencilBuffer").toBoolean() &&
                        target->get("storeMultisampledStencilBuffer").strictEquals(false);
                }
            }
            color = (color || pass.discardColor) && !current->textures.empty();
            depth = current->depthAttached && (depth || pass.discardDepth);
            stencil = current->stencilAttached && (stencil || pass.discardStencil);
            if (color) {
                const auto textures = current->textures;
                attachmentColors.resize(textures.size(), {0, 0, 0, 1});
                attachmentColors.front() = clearColor;
                const auto getClearColor = mrt.isObject() ? mrt.get("getClearColor") : JSValue{};
                if (getClearColor.isCallable()) {
                    for (std::size_t i = 0; i < textures.size(); ++i) {
                        const auto texture = textures[i].lock();
                        if (!texture) continue;
                        const auto value = getClearColor.call(mrt, {texture->get("name")});
                        if (value.isObject()) {
                            attachmentColors[i] = {value.get("r").toNumber(), value.get("g").toNumber(),
                                value.get("b").toNumber(), value.get("a").toNumber()};
                        }
                    }
                    if (!nodeRenderFramebuffer.strictEquals(framebuffer))
                        throw std::logic_error("Vulkan node render target changed while reading MRT clear colors");
                }
            }
        }
    }
    if (color || depth || stencil)
        pass.pendingClear = makeNodeAttachmentClear(color, depth, stencil, clearColor, clearDepth, clearStencil,
                                                    std::move(attachmentColors));
}

void clearNodeRenderTarget(const JSValue& target, bool color, bool depth, bool stencil,
                           const std::array<double, 4>& clearColor, double clearDepth, std::uint32_t clearStencil) {
    if (rendering || recording || computing || disposing)
        throw std::logic_error("Cannot clear a Vulkan node target during a pass");
    std::vector<std::array<HIGH_PRECISION, 4>> attachmentColors;
    auto current = nodeRenderTargets.end();
    if (target.isObject()) {
        current = std::ranges::find_if(nodeRenderTargets, [&](const auto& entry) {
            const auto owner = entry.owner.lock();
            return owner && owner->strictEquals(target) && entry.ownsDrawFramebuffer(nodeRenderFramebuffer);
        });
        if (current == nodeRenderTargets.end())
            throw std::logic_error("Vulkan node clear target is not bound");
        current->depthViewCached = current->simpleExplicitDepth;
        if (nodeDepthViewWasDestroyed(*current)) {
            reportDestroyedNodeDepthView();
            return;
        }
        color &= !current->images.empty();
        depth &= current->depthAttached;
        stencil &= current->stencilAttached;
        if (color) {
            attachmentColors.resize(current->images.size(), {0, 0, 0, 1});
            attachmentColors.front() = clearColor;
        }
    } else if (!nodeRenderFramebuffer.isNull()) {
        throw std::logic_error("Vulkan node default clear target is not bound");
    }
    // The offscreen clear pass still resolves its color attachments when it only loads them.
    const bool resolve = current != nodeRenderTargets.end() && current->samples > 1 && current->resolveColor;
    if (!color && !depth && !stencil && !resolve) return;
    clearNodeRenderAttachments(makeNodeAttachmentClear(color, depth, stencil, clearColor, clearDepth, clearStencil,
                                                        std::move(attachmentColors)));
    if (resolve) resolveNodeRenderColor(*current);
}

TextureRef nodeDataTextureSampler(const JSValue& texture, NodeDataTexture& entry, bool comparison) {
    const bool depth = texture.get("isDepthTexture").strictEquals(true);
    const auto compareFunction = texture.get("compareFunction");
    std::optional<VkCompareOp> compare;
    if (comparison) {
        if (!depth || compareFunction.isNull() || compareFunction.isUndefined())
            throw std::invalid_argument("A Vulkan node comparison sampler requires a depth texture with compareFunction");
        compare = managedTextureCompare(nodeInputInteger(compareFunction, "depth comparison function"));
    }
    const auto wrapR = texture.get("wrapR");
    const std::array key{texture.get("wrapS").toNumber(), texture.get("wrapT").toNumber(),
        texture.get("magFilter").toNumber(), texture.get("minFilter").toNumber(),
        texture.get("anisotropy").toNumber(), wrapR.isUndefined() ? double(ClampToEdgeWrapping) : wrapR.toNumber(),
        comparison ? compareFunction.toNumber() : 0.0};
    auto& cached = entry.samplers[comparison];
    if (cached.resource && key == cached.key) return cached.resource;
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
    config.mag = depth && !comparison ? VK_FILTER_NEAREST : filter(key[2]);
    config.min = depth && !comparison ? VK_FILTER_NEAREST : filter(key[3]);
    const bool linearMips = (!depth || comparison) &&
        (key[3] == LinearMipmapLinearFilter || key[3] == NearestMipmapLinearFilter);
    if (linearMips) config.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    if (linearMips && config.mag == VK_FILTER_LINEAR && config.min == VK_FILTER_LINEAR && samplerAnisotropy)
        config.anisotropy = float(std::clamp(key[4], 1.0, double(maxAnisotropy)));
    auto sampler = TextureRef(new TextureResource{}, [this](TextureResource* value) {
        if (value->sampler) api.vkDestroySampler(device, value->sampler, nullptr);
        delete value;
    });
    sampler->sampler = createTextureSampler(config, depth ? 0 : 32, compare);
    cached.key = key;
    return cached.resource = std::move(sampler);
}

static std::uint32_t nodeTextureDimension(const JSValue& value, std::uint32_t limit) {
    const auto number = value.toNumber();
    if (!std::isfinite(number) || number < 1 || number > limit || std::trunc(number) != number)
        throw std::invalid_argument("Vulkan node texture dimensions must be positive integers within the supported range");
    return std::uint32_t(number);
}

TextureUpload nodeDataUpload(const JSValue& image, const TextureConfig& config, std::uint32_t level,
                             bool flipY, std::uint32_t arrayLayer = 0) {
    const auto width = nodeTextureDimension(image.get("width"), maxTextureSize);
    const auto height = nodeTextureDimension(image.get("height"), maxTextureSize);
    const auto depth = config.viewType == VK_IMAGE_VIEW_TYPE_3D ? nodeTextureDimension(image.get("depth"), config.imageDepth) : 1u;
    if (level >= config.levels || width > std::max(1u, config.width >> level) ||
        height > std::max(1u, config.height >> level) || depth > std::max(1u, config.imageDepth >> level) ||
        arrayLayer >= config.arrayLayers)
        throw std::out_of_range("Vulkan node data texture upload exceeds its allocated level");
    const auto rowBytes = std::size_t(width) * config.components * config.componentBytes;
    const auto bytes = NativeArray_detail::unwrap(image.get("data"));
    auto pixels = std::visit([&](const auto& values) -> std::vector<std::byte> {
        using T = std::decay_t<decltype(values)>;
        if constexpr (std::is_same_v<T, JSValue>) {
            throw JSTypeError("Vulkan node DataTexture requires a native ArrayBufferView");
        } else {
            if (std::size_t(values.byteLength) / rowBytes / height < std::size_t(arrayLayer) + depth)
                throw std::out_of_range("Vulkan node data texture pixel view is too short");
            const Uint8Array raw(values.buffer, double(std::size_t(values.byteOffset)), double(std::size_t(values.byteLength)));
            const auto sliceBytes = height * rowBytes;
            std::vector<std::byte> data(depth * sliceBytes);
            for (std::size_t slice = 0; slice < depth; ++slice) {
                const auto firstByte = (arrayLayer + slice) * sliceBytes;
                for (std::size_t row = 0; row < height; ++row) {
                    const auto source = firstByte + (flipY ? height - row - 1 : row) * rowBytes;
                    const auto destination = slice * sliceBytes + row * rowBytes;
                    for (std::size_t column = 0; column < rowBytes; ++column)
                        data[destination + column] = std::byte(std::uint8_t(raw[source + column]));
                }
            }
            return data;
        }
    }, bytes.storage());
    return {level, width, height, std::move(pixels), false, depth, arrayLayer};
}

// WebGPU's copyExternalImageToTexture converts decoded RGBA into the requested
// destination alpha representation. DataTexture uploads above copy the raw view.
TextureUpload nodeExternalImageUpload(const JSValue& image, const TextureConfig& config,
                                      std::uint32_t level, bool flipY, bool premultiply) {
    const auto width = nodeTextureDimension(image.get("width"), maxTextureSize);
    const auto height = nodeTextureDimension(image.get("height"), maxTextureSize);
    if (level >= config.levels || width > std::max(1u, config.width >> level) ||
        height > std::max(1u, config.height >> level))
        throw std::out_of_range("Decoded image exceeds its allocated Vulkan mip level");
    const auto rgba = NativeArray_detail::unwrap(NativeImage::pixelData(image));
    const auto raw = std::visit([](const auto& view) -> Uint8Array {
        using T = std::decay_t<decltype(view)>;
        if constexpr (std::is_same_v<T, Uint8Array> || std::is_same_v<T, Uint8ClampedArray>)
            return Uint8Array(view.buffer, double(std::size_t(view.byteOffset)), double(std::size_t(view.byteLength)));
        else
            throw JSTypeError("Decoded image must provide an RGBA8 pixel view");
    }, rgba.storage());
    if (raw.size() / 4 / width < height)
        throw std::out_of_range("Decoded image pixel view is shorter than its dimensions");
    const bool sourcePremultiplied = image.getInternalSlot(NativeImage::premultipliedSlot).strictEquals(true);
    const auto pixelSize = config.components * config.componentBytes;
    std::vector<std::byte> data(std::size_t(width) * height * pixelSize);
    for (std::uint32_t y = 0; y < height; ++y) {
        const auto sourceRow = std::size_t(flipY ? height - 1 - y : y) * width;
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto source = (sourceRow + x) * 4;
            const float alpha = float(raw[source + 3]) / 255.f;
            auto dest = data.data() + (std::size_t(y) * width + x) * pixelSize;
            for (std::uint32_t c = 0; c < config.components; ++c) {
                float channel = float(raw[source + c]) / 255.f;
                if (c < 3 && sourcePremultiplied != premultiply)
                    channel = premultiply ? channel * alpha : alpha > 0 ? std::min(1.f, channel / alpha) : 0.f;
                if (config.type == UnsignedByteType) {
                    dest[c] = std::byte(std::lround(channel * 255.f));
                } else if (config.type == HalfFloatType) {
                    const auto half = textureHalfFloat(channel);
                    std::memcpy(dest + c * sizeof(half), &half, sizeof(half));
                } else {
                    std::memcpy(dest + c * sizeof(channel), &channel, sizeof(channel));
                }
            }
        }
    }
    return {level, width, height, std::move(data)};
}

void withNodeBindingCallback(const auto& update) {
    if (!rendering || recording || computing || disposing) {
        update();
        return;
    }

    // The logical pass has already selected its attachments, but its current
    // draw has not begun recording. A nested render can use another target.
    // Restore only the native bindings. Public target changes belong to the caller.
    initializeManagedTextureCommands();
    const auto gl = managedTextureCommands->object();
    constexpr std::uint32_t drawTarget = 0x8ca9, readTarget = 0x8ca8;
    const auto nodeFramebuffer = nodeRenderFramebuffer;
    const auto draw = managedTextureCommands->boundFramebuffer(drawTarget);
    const auto read = managedTextureCommands->boundFramebuffer(readTarget);
    const auto drawRevision = managedTextureCommands->framebufferRevision(draw);
    const auto readRevision = managedTextureCommands->framebufferRevision(read);
    const auto attachment = active;
    const auto viewport = currentViewport, scissor = currentScissor;
    const auto effectiveViewport = gpuViewport, effectiveScissor = gpuScissor;
    const auto screenViewport = nodeRenderSavedViewport, screenScissor = nodeRenderSavedScissor;
    const bool scissorTest = currentScissorTest, screenScissorTest = nodeRenderSavedScissorTest;
    const auto restore = [&] {
        if (managedTextureCommands->framebufferRevision(draw) != drawRevision ||
            managedTextureCommands->framebufferRevision(read) != readRevision)
            throw std::logic_error("A Vulkan node framebuffer changed during a binding callback");
        nodeFramebufferCall(gl, "bindFramebuffer", {drawTarget, draw});
        nodeFramebufferCall(gl, "bindFramebuffer", {readTarget, read});
        if (!selectManagedFramebuffer() || active != attachment)
            throw std::logic_error("Cannot resume the Vulkan node render target after a binding callback");
        nodeRenderFramebuffer = nodeFramebuffer;
        currentViewport = viewport;
        currentScissor = scissor;
        currentScissorTest = scissorTest;
        gpuViewport = effectiveViewport;
        gpuScissor = effectiveScissor;
        nodeRenderSavedViewport = screenViewport;
        nodeRenderSavedScissor = screenScissor;
        nodeRenderSavedScissorTest = screenScissorTest;
    };
    rendering = false;
    try {
        update();
    } catch (...) {
        rendering = true;
        try { restore(); } catch (...) {} // Keep the exception from the callback.
        throw;
    }
    rendering = true;
    restore();
}

TextureRef nodeDataTextureImage(const JSValue& texture, const std::shared_ptr<NodeDataTexture>& data) {
    auto& entry = *data;
    if (entry.initialized && entry.version == texture.get("version").toNumber()) return entry.image;
    const auto finishUpdate = [&](bool requireCurrentBinding = false) -> TextureRef {
        if (!entry.initialized) {
            // Common Textures marks initialization before measuring memory and installing disposal.
            // If measurement throws, the next attempt still needs to process this version.
            entry.initialized = true;
            const auto stats = nativeInfoConstructor().get("prototype");
            stats.get("_getTextureMemorySize").call({}, {texture});
            listenNodeDataTexture(texture, data);
        }
        entry.version = texture.get("version").toNumber();
        const auto current = findNodeDataTexture(texture);
        if (requireCurrentBinding && (current == nodeDataTextures.end() || *current != data))
            throw JSTypeError("Invalid value used as weak map key");
        return current == nodeDataTextures.end() ? TextureRef{} : (*current)->image;
    };
    const auto size = VulkanNodeRender::getTextureSize(texture);
    const bool array = texture.get("isDataArrayTexture").strictEquals(true);
    if (!(texture.get("version").toNumber() > 0)) {
        auto config = managedTextureFormat(nodeColorTextureFormat(texture));
        if (array) config.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        auto& fallback = nodeDefaultImages[{config.format, config.viewType}];
        if (!fallback) fallback = createTextureResource(config, {}, {}, false, false);
        entry.image = fallback;
        entry.placeholder = true;
        return finishUpdate();
    }
    const auto image = texture.get("image");
    // The warning comes before the version is committed or the first allocation is measured.
    if (image.isUndefined()) {
        ThreeUtils::warn({"Renderer: Texture marked for update but image is undefined."});
        return finishUpdate();
    }
    if (image.isNull()) throw JSTypeError("Cannot read properties of null (reading 'complete')");
    if (image.get("complete").strictEquals(false)) {
        ThreeUtils::warn({"Renderer: Texture marked for update but image is incomplete."});
        return finishUpdate();
    }
    const auto mipmaps = texture.get("mipmaps");
    const auto mipCount = nodeInputInteger(mipmaps.get("length"), "DataTexture mip count");
    const bool generate = texture.get("generateMipmaps").strictEquals(true);
    const bool volume = texture.get("isData3DTexture").strictEquals(true);
    auto config = entry.placeholder ? managedTextureFormat(nodeColorTextureFormat(texture)) : entry.image->config;
    if (entry.placeholder) {
        config.width = nodeTextureDimension(size.width, maxTextureSize);
        config.height = nodeTextureDimension(size.height, maxTextureSize);
        if (volume) {
            config.imageDepth = nodeTextureDimension(size.depth, UINT32_MAX);
            config.viewType = VK_IMAGE_VIEW_TYPE_3D;
        } else if (array) {
            config.arrayLayers = nodeTextureDimension(size.depth, UINT32_MAX);
            config.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        }
        const auto limit = std::bit_width(std::max({config.width, config.height, config.imageDepth}));
        if (mipCount > limit) throw std::out_of_range("Vulkan node DataTexture has too many mip levels");
        // Common Textures infers the mip count from width and height, including for a volume.
        const auto inferredLevels = std::bit_width(std::max(config.width, config.height));
        config.levels = mipCount ? mipCount : generate ? inferredLevels : 1;
    }
    config.generateMipmaps = !array && config.levels > 1 && !mipCount && generate &&
        texture.get("mipmapsAutoUpdate").strictEquals(true);
    // The WebGPU transfer passes use 2D-array views, which cannot bind a 3D image.
    if (volume && config.generateMipmaps)
        throw std::invalid_argument("Cannot generate mipmaps for a WebGPU Data3DTexture");
    validateManagedTexture(config, nodeTextureShape(config), config.generateMipmaps, false);
    const bool ready = texture.get("source").get("dataReady").strictEquals(true);
    std::vector<TextureUpload> uploads;
    bool clearLayerUpdates = false;
    if (ready && volume) {
        if (texture.get("flipY").strictEquals(true))
            throw std::invalid_argument("Cannot flip a WebGPU Data3DTexture along Y");
        // The volume upload reads image at mip zero even if mipmaps allocates more levels.
        uploads.push_back(nodeDataUpload(image, config, 0, false));
    } else if (ready && array) {
        const bool flipY = texture.get("flipY").strictEquals(true);
        const auto uploadLayer = [&](std::uint32_t layer) {
            auto pixels = nodeDataUpload(image, config, 0, flipY, layer);
            pixels.flipBaseLevel = flipY;
            uploads.push_back(std::move(pixels));
        };
        // As with a volume, manual mip entries allocate levels but uploads read image at level zero.
        const auto layers = texture.get("layerUpdates");
        if (layers.get("size").toBoolean()) {
            const auto iterator = layers.get(JSSymbol::iterator()).call(layers);
            const auto next = iterator.get("next");
            for (auto step = next.call(iterator); !step.get("done").toBoolean(); step = next.call(iterator))
                uploadLayer(nodeInputInteger(step.get("value"), "texture array layer index"));
            clearLayerUpdates = true;
        } else {
            const auto depth = nodeTextureDimension(image.get("depth"), config.arrayLayers);
            for (std::uint32_t layer = 0; layer < depth; ++layer) uploadLayer(layer);
        }
    } else if (ready) {
        const bool flipY = texture.get("flipY").strictEquals(true);
        const bool raw = texture.get("isDataTexture").strictEquals(true);
        const bool premultiply = texture.get("premultiplyAlpha").strictEquals(true);
        const auto upload = [&](const JSValue& source, std::uint32_t level) {
            if (raw) {
                // WebGPU flips the entire base level after each manual mip write.
                // Two flips cancel, and writes to higher levels keep their input row order.
                const bool flipBaseLevel = flipY && mipCount % 2 != 0 && level == 0;
                auto pixels = nodeDataUpload(source, config, level, mipCount ? flipBaseLevel : flipY);
                pixels.flipBaseLevel = flipBaseLevel;
                uploads.push_back(std::move(pixels));
            } else {
                uploads.push_back(nodeExternalImageUpload(source, config, level, flipY, premultiply));
            }
        };
        if (!mipCount) upload(image, 0);
        for (std::uint32_t level = 0; level < mipCount; ++level)
            upload(mipmaps.get(JSValue(double(level))), level);
    }
    if (entry.placeholder || ready || config.generateMipmaps) {
        if (entry.placeholder) {
            entry.image = createTextureResource(config, uploads, {}, true, false);
            entry.placeholder = false;
        } else {
            // Earlier draws can already have descriptors for this image. Updating it in place
            // makes the new pixels visible to those draws when the deferred pass is submitted.
            uploadTextureResource(*entry.image, config, uploads, {}, true);
        }
        if (ready) ++info.textureUploads;
    }
    if (clearLayerUpdates) texture.get("clearLayerUpdates").call(texture);
    if (ready) texture.get("clearUpdateRanges").call(texture);
    // The range cleanup can change the texture's mipmap settings for this upload.
    if (array && (generate || mipCount) && !texture.get("mipmaps").get("length").toBoolean() &&
        texture.get("mipmapsAutoUpdate").strictEquals(true)) {
        generateNodeMipmaps(*entry.image, nodeTextureShape(config), 0);
    }
    const auto onUpdate = texture.get("onUpdate");
    if (onUpdate.toBoolean()) withNodeBindingCallback([&] { onUpdate.call(texture, {texture}); });
    return finishUpdate(true);
}

VkPipelineStageFlags nodeTextureShaderStages() const {
    return VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
        (queueSupportsCompute ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : 0);
}

ManagedTextureShape nodeTextureShape(const TextureConfig& config) {
    if (config.viewType == VK_IMAGE_VIEW_TYPE_3D) return {0x806f, config.imageDepth};
    if (config.viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY) return {0x8c1a, config.arrayLayers};
    return {};
}

VkImageViewType nodeImageViewType(const VulkanShaderInterface::Descriptor& descriptor) {
    if (descriptor.imageDimension == SpvDim2D && !descriptor.imageArray)
        return VK_IMAGE_VIEW_TYPE_2D;
    if (!descriptor.imageMultisampled && descriptor.imageDepth != 1) {
        if (descriptor.imageDimension == SpvDim2D)
            return descriptor.imageArray ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
        if (descriptor.imageDimension == SpvDim3D && !descriptor.imageArray)
            return VK_IMAGE_VIEW_TYPE_3D;
        if (descriptor.imageDimension == SpvDimCube && !descriptor.imageArray)
            return VK_IMAGE_VIEW_TYPE_CUBE;
    }
    throw std::invalid_argument("Unsupported Vulkan node texture view dimension, depth type, or sample count");
}

void generateNodeMipmaps(TextureResource& texture, const ManagedTextureShape& shape, VkImageUsageFlags usage) {
    if (texture.config.levels <= 1) return;
    validateManagedTexture(texture.config, shape, true, false, usage);
    const auto layers = shape.layers();
    const auto commands = textureCommandBuffer;
    check(api.vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer(node texture mipmaps)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(node texture mipmaps)");
    const auto layout = texture.layout;
    constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    // Prior framebuffer draws, resolves, and asynchronous copies can all
    // access the same subresource before this regeneration runs.
    VkPipelineStageFlags imageStages = nodeTextureShaderStages() | transfer;
    VkAccessFlags imageAccess = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    if (usage & VK_IMAGE_USAGE_STORAGE_BIT) imageAccess |= VK_ACCESS_SHADER_WRITE_BIT;
    if (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) {
        imageStages |= VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        imageAccess |= VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    }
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
    transition(0, layout, source, imageAccess, VK_ACCESS_TRANSFER_READ_BIT, imageStages, transfer);
    for (std::uint32_t level = 1; level < texture.config.levels; ++level) {
        transition(level, layout, destination, imageAccess, VK_ACCESS_TRANSFER_WRITE_BIT, imageStages, transfer);
        const auto nextWidth = std::max(1u, width / 2);
        const auto nextHeight = std::max(1u, height / 2);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, layers};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, layers};
        blit.srcOffsets[1] = {int(width), int(height), 1};
        blit.dstOffsets[1] = {int(nextWidth), int(nextHeight), 1};
        api.vkCmdBlitImage(commands, texture.image.image, source, texture.image.image, destination, 1, &blit, VK_FILTER_LINEAR);
        transition(level - 1, source, layout, VK_ACCESS_TRANSFER_READ_BIT | (level > 1 ? VK_ACCESS_TRANSFER_WRITE_BIT : 0),
            imageAccess, transfer, imageStages);
        if (level + 1 < texture.config.levels) {
            transition(level, destination, source, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                transfer, transfer);
        } else {
            transition(level, destination, layout, VK_ACCESS_TRANSFER_WRITE_BIT, imageAccess, transfer, imageStages);
        }
        width = nextWidth;
        height = nextHeight;
    }
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(node texture mipmaps)");
    check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(node texture mipmaps)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(node texture mipmaps)");
    check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(node texture mipmaps)");
}

void generateNodeStorageMipmaps(TextureResource& texture) {
    if (texture.config.viewType == VK_IMAGE_VIEW_TYPE_3D)
        throw std::invalid_argument("Automatic mipmap generation is unsupported for Storage3DTexture");
    generateNodeMipmaps(texture, nodeTextureShape(texture.config), VK_IMAGE_USAGE_STORAGE_BIT);
    texture.storageMipmapsDirty = false;
}

VulkanNodeRender::FramebufferCopy prepareNodeFramebufferCopy(
    JSValue texture, const JSValue& target, const JSValue& attachment, const JSValue& renderer,
    std::array<std::uint32_t, 4> rectangle, std::uint32_t currentSamples) {
    const bool framebuffer = texture.isObject() && texture.get("isFramebufferTexture").strictEquals(true);
    const bool depth = texture.isObject() && texture.get("isDepthTexture").strictEquals(true);
    if (!framebuffer && !depth)
        throw std::invalid_argument("copyFramebufferToTexture requires a FramebufferTexture or DepthTexture");
    TextureRef source;
    if (target.isObject()) {
        const auto found = findNodeDataTexture(attachment);
        if (found == nodeDataTextures.end() || !(*found)->image)
            throw std::invalid_argument("The framebuffer copy source attachment has no GPU texture");
        source = (*found)->image;
        if (source->xrImage && !(source->xrImage->usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
            throw std::invalid_argument("Copying from an external XR color image requires TRANSFER_SRC usage");
    } else {
        ensureBoundTarget();
    }
    auto entry = nodeDataTexture(texture);
    if (entry->image && entry->image->xrImage && !(entry->image->xrImage->usage & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
        throw std::invalid_argument("Copying to an external XR color image requires TRANSFER_DST usage");
    const auto version = texture.get("version").toNumber();
    const bool generate = texture.get("generateMipmaps").strictEquals(true);
    // A host image has fixed storage. Public texture updates cannot replace
    // its allocation while the render target is bound to the XR swapchain.
    if (!entry->image || (!entry->image->xrImage && entry->version != version)) {
        const auto owner = depth ? texture.get("renderTarget") : JSValue{};
        if (framebuffer) {
            const auto selected = renderer.get("getRenderTarget").call(renderer);
            const auto type = selected.isObject() ? selected.get("texture").get("type") : JSValue(UnsignedByteType);
            texture.set("type", type);
        }
        const auto image = texture.get("image");
        auto config = depth ? nodeDepthTextureConfig(nodeDepthAttachmentFormat(texture)) : TextureConfig{};
        if (framebuffer) {
            if (target.isObject()) {
                const auto firstColor = target.get("textures").get(JSValue(0));
                const auto color = findNodeDataTexture(firstColor);
                if (color == nodeDataTextures.end() || !(*color)->image)
                    throw std::invalid_argument("The render target has no allocated color texture");
                config.format = (*color)->image->config.format;
            } else {
                config.format = active->colorFormat;
            }
            config.type = texture.get("type").toNumber();
        }
        config.width = nodeTextureDimension(image.get("width"), maxTextureSize);
        config.height = nodeTextureDimension(image.get("height"), maxTextureSize);
        const auto mips = texture.get("mipmaps").length();
        const auto maxLevels = std::uint32_t(std::bit_width(std::max(config.width, config.height)));
        if (mips > maxLevels || (depth && (generate || mips > 1)))
            throw std::invalid_argument("Unsupported framebuffer copy texture mip count");
        config.levels = generate ? maxLevels : std::max(1u, mips);
        config.mipFilter = config.levels > 1;
        if (depth) {
            const auto samples = owner.isObject() ?
                (owner.get("samples").toNumber() >= 4 ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT) :
                (entry->image && !entry->placeholder ? entry->image->samples : VkSampleCountFlagBits(currentSamples));
            ManagedTextureShape shape;
            const bool array = texture.get("isArrayTexture").strictEquals(true);
            const bool splitDepth = owner.isObject() && array && samples > VK_SAMPLE_COUNT_1_BIT;
            if (array) {
                if (!splitDepth && samples > VK_SAMPLE_COUNT_1_BIT)
                    throw std::invalid_argument("Framebuffer copies into multisampled depth arrays are unsupported");
                shape = {0x8c1a, nodeInputInteger(image.get("depth"), "depth texture layers")};
            }
            const auto primarySamples = splitDepth ? VK_SAMPLE_COUNT_1_BIT : samples;
            auto handle = createNodeDepthTexture(config, primarySamples, shape);
            auto multisample = splitDepth ? createNodeDepthTexture(config, samples, shape) : JSValue{};
            const auto storage = std::static_pointer_cast<ManagedTextureStorage>(managedTextureCommands->storage(handle));
            entry->depthImage = std::move(handle);
            entry->multisampleDepthImage = std::move(multisample);
            entry->image = storage->resource;
        } else {
            entry->image = createManagedTextureResource(config, {}, {}, {}, {}, {});
        }
        entry->placeholder = false;
        entry->version = version;
    }
    const auto image = entry->image;
    if (depth && image->config.viewType == VK_IMAGE_VIEW_TYPE_2D_ARRAY && image->samples > VK_SAMPLE_COUNT_1_BIT)
        throw std::invalid_argument("Framebuffer copies into multisampled depth arrays are unsupported");
    return {rectangle, source, image, generate && image->config.levels > 1 &&
        texture.get("mipmapsAutoUpdate").strictEquals(true)};
}

struct PreparedNodeFramebufferCopy {
    VulkanNodeRender::FramebufferCopy copy;
    std::shared_ptr<GpuTarget> sourceSurface;
    VkImage sourceImage;
    std::uint32_t sourceLayer;
    int sourceZ;
    bool sourceVolume, resolveColor;
};

void copyNodeFramebufferToTexture(const VulkanNodeRender::FramebufferCopy& copy, std::uint32_t layer,
                                  bool resolveColor, VulkanNodeRender::PassState* activePass) {
    if (recording || rendering || computing || disposing)
        throw std::logic_error("Cannot interrupt a Vulkan command recording to copy a framebuffer");
    const auto destination = std::static_pointer_cast<TextureResource>(copy.destination);
    const auto aspect = managedTextureAspect(destination->config.format);
    const bool depth = aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    const auto [x, y, copyWidth, copyHeight] = copy.rectangle;
    const bool isScreen = !copy.source;
    if (isScreen) ensureBoundTarget();
    const auto sourceSurface = isScreen ? active : nullptr;
    const auto sourceTexture = std::static_pointer_cast<TextureResource>(copy.source);
    VkImage sourceImage = VK_NULL_HANDLE;
    VkFormat sourceFormat = VK_FORMAT_UNDEFINED;
    auto sourceSamples = VK_SAMPLE_COUNT_1_BIT;
    double sourceDepthType = UnsignedIntType;
    std::uint32_t sourceWidth = 0, sourceHeight = 0, sourceLayer = 0;
    int sourceZ = 0;
    bool sourceVolume = false;

    if (sourceTexture) {
        const auto& config = sourceTexture->config;
        sourceVolume = config.viewType == VK_IMAGE_VIEW_TYPE_3D;
        if (layer >= (sourceVolume ? config.imageDepth : config.arrayLayers))
            throw std::out_of_range("Framebuffer copy layer exceeds the source texture");
        sourceLayer = sourceVolume ? 0 : layer;
        sourceZ = sourceVolume ? int(layer) : 0;
        sourceDepthType = config.type;
        sourceFormat = config.format;
        sourceImage = sourceTexture->image.image;
        sourceWidth = config.width;
        sourceHeight = config.height;
        sourceSamples = sourceTexture->samples;
    } else {
        sourceFormat = depth ? sourceSurface->depthAttachmentFormat : sourceSurface->colorFormat;
        if (depth && sourceSurface->nodeScreenDepthFormat)
            sourceDepthType = managedTextureFormat(sourceSurface->nodeScreenDepthFormat).type;
        sourceImage = depth ? sourceSurface->depth.image : sourceSurface->color.image;
        sourceWidth = sourceSurface->width;
        sourceHeight = sourceSurface->height;
    }

    if (!sourceImage || sourceFormat != destination->config.format || (depth && sourceDepthType != destination->config.type)) {
        ThreeUtils::error({"Vulkan node framebuffer copy requires matching source and destination formats."});
        return;
    }
    if (sourceSamples != destination->samples)
        throw std::invalid_argument("Framebuffer copy requires matching source and destination sample counts");
    if (sourceImage == destination->image.image)
        throw std::invalid_argument("Cannot copy a framebuffer attachment to itself");
    if (std::uint64_t(x) + copyWidth > sourceWidth || std::uint64_t(y) + copyHeight > sourceHeight ||
        copyWidth > destination->config.width || copyHeight > destination->config.height)
        throw std::out_of_range("Framebuffer copy rectangle exceeds its source or destination");
    if ((depth || sourceSamples > VK_SAMPLE_COUNT_1_BIT) &&
        (x != 0 || y != 0 || copyWidth != sourceWidth || copyHeight != sourceHeight ||
         copyWidth != destination->config.width || copyHeight != destination->config.height))
        throw std::invalid_argument("Framebuffer depth and multisampled copies require the full source and destination");
    if (!copyWidth || !copyHeight) return;

    PreparedNodeFramebufferCopy prepared{copy, sourceSurface, sourceImage, sourceLayer, sourceZ,
                                         sourceVolume, resolveColor};
    if (activePass) {
        requireNodeRenderPassAttachment(*activePass);
        activePass->commands.emplace_back([this, prepared = std::move(prepared)](auto& pass) {
            submitNodeFramebufferCopy(prepared, &pass);
        });
    } else {
        submitNodeFramebufferCopy(prepared);
    }
}

void submitNodeFramebufferCopy(const PreparedNodeFramebufferCopy& prepared,
                               VulkanNodeRender::PassState* activePass = nullptr) {
    const auto& [copy, sourceSurface, sourceImage, sourceLayer, sourceZ, sourceVolume, resolveColor] = prepared;
    const auto destination = std::static_pointer_cast<TextureResource>(copy.destination);
    const auto sourceTexture = std::static_pointer_cast<TextureResource>(copy.source);
    const auto aspect = managedTextureAspect(destination->config.format);
    const bool depth = aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    const bool isScreen = !sourceTexture;
    const auto [x, y, copyWidth, copyHeight] = copy.rectangle;
    // Updating the screen depth format can replace its image within the same surface.
    if (isScreen && sourceImage != (depth ? sourceSurface->depth.image : sourceSurface->color.image))
        throw std::logic_error("The Vulkan screen framebuffer changed before a deferred copy");
    if (activePass) flushNodeRenderClear(*activePass);
    if (sourceTexture && resolveColor && !depth) {
        ensureBoundTarget();
        const auto entry = std::ranges::find_if(nodeRenderTargets, [&](const auto& candidate) {
            return candidate.ownsDrawFramebuffer(nodeRenderFramebuffer);
        });
        if (entry != nodeRenderTargets.end() && entry->samples > 1) resolveNodeRenderColor(*entry);
    }

    const bool initialized = !isScreen || (sourceSurface->initializedLayers & 1) ||
        (depth ? sourceSurface->screenDepthInitialized : sourceSurface->screenColorInitialized);

    constexpr auto shaderLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    constexpr auto readLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    constexpr auto writeLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    constexpr auto transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    constexpr auto read = VK_ACCESS_TRANSFER_READ_BIT;
    constexpr auto write = VK_ACCESS_TRANSFER_WRITE_BIT;
    constexpr auto depthAccess = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    constexpr auto depthStages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const bool sourceAtShaderLayout = sourceTexture && !sourceTexture->xrImage;
    const auto sourceLayout = sourceAtShaderLayout ? shaderLayout :
        depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const auto imageAccess = VK_ACCESS_SHADER_READ_BIT | (depth ? depthAccess : 0);
    const auto imageStages = nodeTextureShaderStages() | (depth ? depthStages : 0);
    const auto sourceAccess = sourceAtShaderLayout ? imageAccess | read | write :
        depth ? depthAccess : managedTransferAttachmentAccess;
    const auto sourceStages = sourceAtShaderLayout ? imageStages | transfer :
        depth ? depthStages : managedTransferAttachmentStage;
    const auto commands = textureCommandBuffer;
    check(api.vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer(node framebuffer copy)");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(api.vkBeginCommandBuffer(commands, &begin), "vkBeginCommandBuffer(node framebuffer copy)");
    const auto transitionSource = [&](VkImageLayout oldLayout, VkImageLayout newLayout, VkAccessFlags src,
                                       VkAccessFlags dst, VkPipelineStageFlags from, VkPipelineStageFlags to) {
        managedFramebufferBarrier(sourceImage, aspect, oldLayout, newLayout, src, dst, from, to, 0, sourceLayer,
                                  commands, sourceVolume ? VK_REMAINING_ARRAY_LAYERS : 1);
    };
    if (!initialized) {
        transitionSource(VK_IMAGE_LAYOUT_UNDEFINED, writeLayout, 0, write, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, transfer);
        const VkImageSubresourceRange range{aspect, 0, 1, sourceLayer, 1};
        if (depth) {
            const VkClearDepthStencilValue zero{};
            api.vkCmdClearDepthStencilImage(commands, sourceImage, writeLayout, &zero, 1, &range);
        } else {
            VkClearColorValue zero{};
            zero.float32[3] = managedContextAlpha ? 0.f : 1.f;
            api.vkCmdClearColorImage(commands, sourceImage, writeLayout, &zero, 1, &range);
        }
        transitionSource(writeLayout, readLayout, write, read, transfer, transfer);
    } else {
        transitionSource(sourceLayout, readLayout, sourceAccess, read, sourceStages, transfer);
    }
    const auto destinationLayout = destination->xrImage ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : shaderLayout;
    const auto destinationAccess = destination->xrImage ? managedTransferAttachmentAccess : imageAccess | read | write;
    const auto destinationStages = destination->xrImage ? managedTransferAttachmentStage : imageStages | transfer;
    managedFramebufferBarrier(destination->image.image, aspect, destinationLayout, writeLayout,
        destinationAccess, write, destinationStages, transfer, 0, 0, commands);
    std::array<VkImageCopy, 2> regions{};
    std::uint32_t count = 0;
    for (const auto plane : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
        if (!(aspect & plane)) continue;
        auto& region = regions[count++];
        region.srcSubresource = {VkImageAspectFlags(plane), 0, sourceLayer, 1};
        region.srcOffset = {int(x), int(y), sourceZ};
        region.dstSubresource = {VkImageAspectFlags(plane), 0, 0, 1};
        region.extent = {copyWidth, copyHeight, 1};
    }
    api.vkCmdCopyImage(commands, sourceImage, readLayout, destination->image.image, writeLayout, count, regions.data());
    managedFramebufferBarrier(destination->image.image, aspect, writeLayout, destinationLayout,
        write, destination->xrImage ? managedTransferAttachmentAccess : imageAccess, transfer,
        destination->xrImage ? managedTransferAttachmentStage : imageStages, 0, 0, commands);
    transitionSource(readLayout, sourceLayout, read, sourceAccess, transfer, sourceStages);
    check(api.vkEndCommandBuffer(commands), "vkEndCommandBuffer(node framebuffer copy)");
    check(api.vkResetFences(device, 1, &textureFence), "vkResetFences(node framebuffer copy)");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    check(api.vkQueueSubmit(queue, 1, &submit, textureFence), "vkQueueSubmit(node framebuffer copy)");
    check(api.vkWaitForFences(device, 1, &textureFence, VK_TRUE, UINT64_MAX), "vkWaitForFences(node framebuffer copy)");
    if (isScreen) {
        if (depth) sourceSurface->screenDepthInitialized = true;
        else sourceSurface->screenColorInitialized = true;
    }
    if (copy.generateMipmaps) generateNodeMipmaps(*destination, {}, 0);
}

void finishNodeRenderTarget(const JSValue& target, VulkanNodeRender::PassState& pass, bool generateMipmaps) {
    ensureBoundTarget();
    requireNodeRenderPassAttachment(pass);
    if (pass.previousPassOpen.has_value()) {
        const auto bound = std::ranges::find_if(nodeRenderTargets, [&](const auto& candidate) {
            return candidate.depthViewCached && candidate.ownsDrawFramebuffer(pass.framebuffer);
        });
        if (bound != nodeRenderTargets.end() && nodeDepthViewWasDestroyed(*bound)) {
            closeNodeRenderPass(pass);
            pass.commands.clear();
            pass.pendingClear.reset();
            reportDestroyedNodeDepthView();
            return;
        }
    }
    for (const auto& command : pass.commands) command(pass);
    pass.commands.clear();
    // Even an empty pass clears the selected attachments.
    flushNodeRenderClear(pass);
    closeNodeRenderPass(pass);
    if (!target.isObject()) return;
    const auto entry = std::ranges::find_if(nodeRenderTargets, [&](const auto& candidate) {
        const auto owner = candidate.owner.lock();
        return owner && owner->strictEquals(target);
    });
    if (entry == nodeRenderTargets.end()) return;

    if (pass.multisampled) {
        // The renderer splits one logical pass into multiple Vulkan passes.
        // Resolve the accumulated color before the final store-discard pass.
        resolveNodeRenderColor(*entry);
        VkImageAspectFlags discard = 0;
        if (pass.discardColor) discard |= VK_IMAGE_ASPECT_COLOR_BIT;
        if (pass.discardDepth) discard |= VK_IMAGE_ASPECT_DEPTH_BIT;
        if (pass.discardStencil) discard |= VK_IMAGE_ASPECT_STENCIL_BIT;
        if (discard) {
            std::vector<VkFormat> colorFormats;
            colorFormats.reserve(active->managedColors.size());
            for (const auto& attachment : active->managedColors) colorFormats.push_back(attachment.format);
            const auto renderPass = renderPassFor(colorFormats, active->managedDepthFormat, active->samples, discard);
            try {
                beginManagedFramebufferFrame(false, false, activeClearColor, activeClearAlpha, false, false, renderPass,
                                             DepthInitialization::Zero);
                endFrame();
            } catch (...) {
                abortFrame();
                throw;
            }
        }
    }

    if (!generateMipmaps) return;
    struct Attachment {
        JSValue texture;
        TextureRef image;
        ManagedTextureShape shape;
    };
    std::vector<Attachment> attachments;
    for (std::size_t i = 0; i < entry->images.size(); ++i) {
        const auto texture = entry->textures[i].lock();
        if (!texture) continue;
        const auto storage = std::dynamic_pointer_cast<ManagedTextureStorage>(
            managedTextureCommands->storage(entry->images[i]));
        if (storage && storage->resource && storage->resource->config.levels > 1)
            attachments.push_back({*texture, storage->resource, storage->shape});
    }
    for (const auto& attachment : attachments) {
        if (attachment.texture.get("generateMipmaps").strictEquals(true) &&
            attachment.texture.get("mipmapsAutoUpdate").strictEquals(true)) {
            if (attachment.shape.type() == VK_IMAGE_TYPE_3D)
                throw std::invalid_argument("Automatic mipmap generation is unsupported for RenderTarget3D");
            generateNodeMipmaps(*attachment.image, attachment.shape, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        }
    }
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
        validateManagedTexture(config, nodeTextureShape(config), false, false, VK_IMAGE_USAGE_STORAGE_BIT);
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

TextureRef nodeRenderTargetColorImage(const JSValue& texture, NodeDataTexture& entry) {
    if (entry.image && !entry.unattachedColorVersion) return entry.image;
    const auto version = texture.get("version").toNumber();
    if (entry.image && entry.unattachedColorVersion == version) return entry.image;
    const auto previousImage = entry.image;

    const auto target = texture.get("renderTarget");
    if (target.isObject() && target.get("isXRRenderTarget").strictEquals(true)) return {};
    for (const auto kind : {"isCubeTexture", "isArrayTexture", "isDataArrayTexture", "isData3DTexture", "is3DTexture"})
        if (texture.get(kind).strictEquals(true)) return {};

    TextureConfig config;
    withNodeBindingCallback([&] {
        const auto size = VulkanNodeRender::getTextureSize(texture);
        config = managedTextureFormat(nodeColorTextureFormat(texture));
        config.width = nodeTextureDimension(size.width, maxTextureSize);
        config.height = nodeTextureDimension(size.height, maxTextureSize);
        config.levels = nodeColorTextureMipLevels(texture, config.width, config.height);
    });
    // A texture property getter can initialize its render target during this update.
    if (entry.image && entry.image != previousImage)
        throw std::runtime_error("THREE.WebGPUTextureUtils: Texture already initialized.");
    if (config.levels > std::bit_width(std::max(config.width, config.height)))
        throw std::out_of_range("Vulkan node render target mip level exceeds the allocated texture chain");
    config.mipFilter = config.levels > 1;
    // Allocate only the selected texture. The first draw into its owner will
    // publish the render target's actual attachment via the same cache entry.
    entry.image = createManagedTextureResource(config, {}, {}, {}, {});
    entry.unattachedColorVersion = texture.get("version").toNumber();
    entry.placeholder = false;
    return entry.image;
}

TextureRef nodeDepthTextureImage(const JSValue& texture, const std::shared_ptr<NodeDataTexture>& data,
                                 const JSValue& commonRenderer) {
    auto& entry = *data;
    if (entry.image) {
        if (entry.skipDepthVersionUpdates || entry.image->samples != VK_SAMPLE_COUNT_1_BIT ||
            entry.image->config.viewType != VK_IMAGE_VIEW_TYPE_2D || entry.image->config.levels != 1 ||
            entry.version == texture.get("version").toNumber()) return entry.image;
    }
    const auto previousImage = entry.image;
    TextureConfig config;
    withNodeBindingCallback([&] {
        const auto size = VulkanNodeRender::getTextureSize(texture);
        config.width = nodeTextureDimension(size.width, maxTextureSize);
        config.height = nodeTextureDimension(size.height, maxTextureSize);
        const auto target = texture.get("renderTarget");
        const auto samples = target.toBoolean() ? target.get("samples") :
            commonRenderer.isObject() ? commonRenderer.get("currentSamples") : JSValue(1);
        if (samples.toNumber() >= 4 || nodeInputInteger(size.depth, "depth texture layers") != 1 ||
            texture.get("isArrayTexture").strictEquals(true) || texture.get("isCubeTexture").strictEquals(true) ||
            texture.get("isData3DTexture").strictEquals(true) || texture.get("is3DTexture").strictEquals(true) ||
            nodeColorTextureMipLevels(texture, config.width, config.height) != 1)
            throw std::invalid_argument("Cold Vulkan depth textures require one 2D layer, one sample and one mip level");
        const auto depth = nodeDepthTextureConfig(nodeDepthAttachmentFormat(texture));
        config.format = depth.format;
        config.type = depth.type;
    });
    // A descriptor getter can initialize the same texture by rendering its owner.
    if (entry.image && entry.image != previousImage)
        throw std::runtime_error("THREE.WebGPUTextureUtils: Texture already initialized.");
    const auto handle = createNodeDepthTexture(config, VK_SAMPLE_COUNT_1_BIT, {});
    publishNodeDepthImage(entry, handle, {});
    if (!entry.initialized) withNodeBindingCallback([&] { listenNodeDataTexture(texture, data); });
    entry.version = texture.get("version").toNumber();
    return entry.image;
}

struct NodeTextureSnapshot {
    JSValue texture;
    std::shared_ptr<NodeDataTexture> entry;
    TextureRef image;
    bool storage = false, sampled = false;
};

TextureRef nodeTextureBinding(const JSValue& value, VkDescriptorType kind,
                             std::vector<NodeTextureSnapshot>& snapshots, bool comparisonSampler = false,
                             const JSValue& commonRenderer = {}) {
    const auto texture = nodeTextureValue(value);
    auto found = std::ranges::find_if(snapshots, [&](const auto& item) { return item.texture.strictEquals(texture); });
    if (found == snapshots.end()) {
        if (!texture.isObject()) throw std::invalid_argument("Missing Vulkan node texture");
        const bool storage = isNodeStorageTexture(texture);
        const bool renderTargetColor = texture.get("isRenderTargetTexture").strictEquals(true);
        const bool framebuffer = texture.get("isFramebufferTexture").strictEquals(true);
        const bool depth = texture.get("isDepthTexture").strictEquals(true);
        if (!storage) {
            const bool managed = texture.get("isDataTexture").strictEquals(true) ||
                texture.get("isData3DTexture").strictEquals(true) || texture.get("isDataArrayTexture").strictEquals(true) ||
                renderTargetColor || framebuffer || depth;
            if (!managed) {
                if (!texture.get("isTexture").strictEquals(true))
                    throw std::invalid_argument("Vulkan sampling requires a Texture");
                for (const auto flag : {"isCubeTexture", "isCompressedTexture",
                                        "isExternalTexture", "isVideoTexture", "isHTMLTexture"}) {
                    if (texture.get(flag).strictEquals(true))
                        throw std::invalid_argument(std::string("Unsupported Vulkan node texture kind: ") + flag);
                }
            }
        }
        snapshots.push_back({texture, nodeDataTexture(texture, storage || framebuffer), {}, storage});
        found = std::prev(snapshots.end());
    }
    auto& state = *found;
    if (kind == VK_DESCRIPTOR_TYPE_SAMPLER)
        return nodeDataTextureSampler(texture, *state.entry, comparisonSampler);
    if (kind == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
        if (!state.sampled) {
            if (state.storage) {
                state.image = nodeStorageTextureImage(texture, *state.entry, true);
            } else if (texture.get("isDepthTexture").strictEquals(true)) {
                state.image = nodeDepthTextureImage(texture, state.entry, commonRenderer);
            } else if (texture.get("isRenderTargetTexture").strictEquals(true) ||
                       texture.get("isFramebufferTexture").strictEquals(true)) {
                state.image = texture.get("isRenderTargetTexture").strictEquals(true) ?
                    nodeRenderTargetColorImage(texture, *state.entry) : state.entry->image;
                if (!state.image)
                    throw std::invalid_argument("The node render target texture has not been allocated");
                if (state.image->xrImage)
                    throw std::invalid_argument("Sampling external Vulkan XR color attachments is unsupported");
            } else {
                state.image = nodeDataTextureImage(texture, state.entry);
                if (!state.image) throw JSTypeError("Cannot read properties of undefined (reading 'mipLevelCount')");
                if (state.entry->placeholder && texture.get("isData3DTexture").strictEquals(true))
                    throw std::invalid_argument("A WebGPU Data3DTexture requires needsUpdate before sampling");
            }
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

std::optional<VkStencilOpState> nodeStencilState(const JSValue& material) const {
    if (!(activeDepthStencilAttachments() & VK_IMAGE_ASPECT_STENCIL_BIT) || !material.isObject() ||
        !material.get("stencilWrite").strictEquals(true)) return {};

    const auto unsignedValue = [&](const char* name, std::uint32_t fallback) {
        const auto value = material.get(name);
        if (value.isUndefined()) return fallback;
        const auto number = std::trunc(value.toNumber());
        if (!std::isfinite(number) || number < 0 || number > UINT32_MAX)
            throw JSTypeError(std::string("WebGPURenderer: Invalid ") + name);
        return std::uint32_t(number);
    };
    const auto operation = [&](const char* name) {
        const auto value = material.get(name);
        if (value.isUndefined()) return VK_STENCIL_OP_KEEP;
        if (value.type() == JSValue::Type::Number) {
            const auto number = value.toNumber();
            if (number >= 0 && number <= UINT32_MAX && std::trunc(number) == number) {
                if (const auto result = managedStencilOperation(std::uint32_t(number))) return *result;
            }
        }
        ThreeUtils::error({"WebGPURenderer: Invalid stencil operation.", value});
        return VK_STENCIL_OP_KEEP;
    };
    auto compare = VK_COMPARE_OP_ALWAYS;
    const auto func = material.get("stencilFunc");
    if (!func.isUndefined()) {
        const auto number = func.type() == JSValue::Type::Number ? func.toNumber() : -1;
        if (number >= NeverStencilFunc && number <= AlwaysStencilFunc && std::trunc(number) == number)
            compare = managedTextureCompare(number);
        else
            ThreeUtils::error({"WebGPURenderer: Invalid stencil function.", func});
    }
    return VkStencilOpState{
        .failOp = operation("stencilFail"),
        .passOp = operation("stencilZPass"),
        .depthFailOp = operation("stencilZFail"),
        .compareOp = compare,
        .compareMask = unsignedValue("stencilFuncMask", 0xffu) & 0xffu,
        .writeMask = unsignedValue("stencilWriteMask", 0xffu) & 0xffu,
        .reference = unsignedValue("stencilRef", 0) & 0xffu
    };
}

struct PreparedNodeDraw {
    struct IndexSource {
        JSValue buffer;
        double type;
        std::uint64_t revision;
    };
    struct VertexBinding {
        VulkanBindingCommands::Attribute pointer;
        VkBuffer buffer;
        std::uint64_t revision;
        unsigned components;
    };
    std::shared_ptr<ManagedProgramPrepared> draw;
    BufferRef index;
    std::optional<IndexSource> indexSource;
    std::vector<VertexBinding> vertices;
    VkRenderPass renderPass;
    VkPipeline pipeline;
    VkViewport viewport;
    VkRect2D scissor;
    std::optional<std::uint32_t> stencilReference;
    std::array<float, 4> blendConstants;
    std::uint32_t count, instances, start;
    bool storageAccess;
};

void submitNodeDraw(const PreparedNodeDraw& prepared, VulkanNodeRender::PassState& pass) {
    if (activeRenderPass() != prepared.renderPass)
        throw std::logic_error("The Vulkan node render pass format changed before submission");
    // WebGPU writes attributes on the queue before submitting the recorded pass.
    // A nested render can write this source after an outer draw was prepared.
    // Resolve changed sources here, including views the nested draw did not bind.
    const auto changed = [&](const JSValue& source, std::uint64_t revision) {
        return attributeCommands->hasStorage(source) && attributeCommands->revision(source) != revision;
    };
    auto index = prepared.index;
    if (const auto& source = prepared.indexSource; source && changed(source->buffer, source->revision))
        index = managedIndex(source->buffer, source->type).resource;
    std::vector<BufferRef> updatedVertices;
    std::vector<VkBuffer> vertexBuffers;
    vertexBuffers.reserve(prepared.vertices.size());
    for (const auto& binding : prepared.vertices) {
        if (changed(binding.pointer.buffer, binding.revision)) {
            auto buffer = binding.pointer.integer ? managedIntegerInput(binding.pointer, binding.components).buffer :
                boundInput(binding.pointer, binding.components)->vertices[false];
            vertexBuffers.push_back(buffer->buffer);
            updatedVertices.push_back(std::move(buffer));
        } else {
            vertexBuffers.push_back(binding.buffer);
        }
    }
    const std::vector<VkDeviceSize> offsets(vertexBuffers.size(), 0);
    try {
        beginFrame(false, false, activeClearColor, activeClearAlpha, false, nullptr,
                   prepared.storageAccess, DepthInitialization::Zero);
        for (const auto& texture : prepared.draw->textures) sampleRenderTarget(texture);
        api.vkCmdSetViewport(commandBuffer, 0, 1, &prepared.viewport);
        api.vkCmdSetScissor(commandBuffer, 0, 1, &prepared.scissor);
        api.vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, prepared.pipeline);
        if (prepared.stencilReference)
            api.vkCmdSetStencilReference(commandBuffer, VK_STENCIL_FACE_FRONT_AND_BACK, *prepared.stencilReference);
        api.vkCmdSetBlendConstants(commandBuffer, prepared.blendConstants.data());
        if (!vertexBuffers.empty())
            api.vkCmdBindVertexBuffers(commandBuffer, 0, std::uint32_t(vertexBuffers.size()),
                                       vertexBuffers.data(), offsets.data());
        const auto& draw = *prepared.draw;
        if (!draw.descriptors.empty())
            api.vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, draw.gpu->layout->handle(),
                                       0, std::uint32_t(draw.descriptors.size()), draw.descriptors.data(), 0, nullptr);
        if (pass.pendingClear) recordNodeAttachmentClear(*pass.pendingClear);
        if (index) {
            api.vkCmdBindIndexBuffer(commandBuffer, index->buffer, 0, VK_INDEX_TYPE_UINT32);
            api.vkCmdDrawIndexed(commandBuffer, prepared.count, prepared.instances, prepared.start, 0, 0);
        } else {
            api.vkCmdDraw(commandBuffer, prepared.count, prepared.instances, prepared.start, 0);
        }
        endFrame();
        pass.pendingClear.reset();
    } catch (...) {
        abortFrame();
        sampledTargets.clear();
        throw;
    }
}

void drawNodeGraphics(const VulkanNodeRender::Draw& command, VulkanNodeRender::PassState& pass,
                      const JSValue& commonRenderer) {
    const auto info = commonRenderer.get("info");
    if (!command.instanceCount) return;
    if (rendering || recording || computing || disposing)
        throw std::logic_error("Cannot interrupt a Vulkan pass to draw a node program");
    if (nodeRenderFramebuffer.isNull()) requireTypedFramebuffer();
    requireNodeRenderPassAttachment(pass);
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
    for (const auto& output : interfaces[1].outputs) {
        if (output.location == ~0u) continue;
        if (output.location >= managedColorOutputCount() || managedColorOutputFormat(output.location) == VK_FORMAT_UNDEFINED ||
            !managedFragmentOutputMatches(interfaces[1], output.location, managedColorOutputFormat(output.location)))
            throw std::invalid_argument("Node fragment output location or type does not match the render target");
    }
    const auto geometry = command.geometry;
    const auto index = geometry.isObject() ? geometry.get("index") : JSValue{};
    BufferRef indexBuffer;
    std::optional<PreparedNodeDraw::IndexSource> indexSource;
    std::uint64_t vertexRows = command.count ? std::uint64_t(command.start) + command.count : 0;
    if (!index.isNull() && !index.isUndefined()) {
        const auto data = uploadNodeAttribute(index, 0x8893, info);
        if (data.isUndefined()) throw std::logic_error("Node index upload did not retain its buffer");
        auto source = data.get("buffer");
        const auto type = data.get("type").toNumber();
        auto& cached = managedIndex(source, type);
        if (command.start > cached.values.size() || command.count > cached.values.size() - command.start)
            throw std::out_of_range("Node graphics index draw range exceeds the geometry");
        const auto selected = std::span<const std::uint32_t>(cached.values).subspan(command.start, command.count);
        if (!selected.empty()) vertexRows = std::uint64_t(*std::ranges::max_element(selected)) + 1;
        indexBuffer = cached.resource;
        indexSource = {std::move(source), type, cached.revision};
        draw->buffers.push_back(indexBuffer);
    }

    std::vector<VkVertexInputBindingDescription> vertexBindings;
    std::vector<VkVertexInputAttributeDescription> vertexAttributes;
    std::vector<PreparedNodeDraw::VertexBinding> vertexBuffers;
    for (const auto& input : interfaces[0].inputs) {
        if (input.builtIn >= 0 || input.location == UINT32_MAX) continue;
        const auto mapped = std::ranges::find(command.attributes, input.location, &VulkanNodeRender::Attribute::location);
        if (mapped == command.attributes.end()) throw std::invalid_argument("Missing node vertex attribute at location " +
            std::to_string(input.location));
        const auto attribute = (mapped->attribute.isNull() || mapped->attribute.isUndefined()) ?
            geometry.get("attributes").get(mapped->name) : mapped->attribute;
        if (attribute.isNull() || attribute.isUndefined())
            throw std::invalid_argument("Missing node geometry attribute: " + mapped->name);
        auto pointer = nodeAttributePointer(attribute, info);
        using Scalar = VulkanShaderInterface::Numeric::Scalar;
        const auto scalar = input.numeric.scalar;
        const auto components = std::max(input.numeric.components, 1u);
        if (input.component || input.numeric.width != 32 || input.numeric.columns ||
            !input.array.dimensions.empty() || components > 4 ||
            (scalar != Scalar::FloatingPoint && scalar != Scalar::SignedInteger && scalar != Scalar::UnsignedInteger))
            throw std::invalid_argument("Unsupported node vertex interface at " + mapped->name);
        const auto required = pointer.divisor && command.count ? std::uint64_t(command.instanceCount) : vertexRows;
        VkFormat format;
        BufferRef buffer;
        std::uint64_t revision;
        if (scalar == Scalar::FloatingPoint) {
            const auto bound = boundInput(pointer, components);
            if (double(required) > bound->snapshot->count) throw std::out_of_range("Node vertex attribute is too short");
            buffer = bound->vertices[false];
            revision = bound->revision;
            format = managedFloatVertexFormat(components);
        } else {
            const bool isSigned = scalar == Scalar::SignedInteger;
            if (pointer.normalized || !(isSigned ? managedSignedPointer(pointer.type) : managedUnsignedPointer(pointer.type)))
                throw std::invalid_argument("Node vertex attribute signedness differs from WGSL input");
            pointer.integer = true;
            auto& bound = managedIntegerInput(pointer, components);
            if (required > bound.rows) throw std::out_of_range("Node integer vertex attribute is too short");
            buffer = bound.buffer;
            revision = bound.revision;
            format = managedIntegerVertexFormat(components, isSigned);
        }
        const auto binding = std::uint32_t(vertexBindings.size());
        if (input.location >= computeLimits.maxVertexInputAttributes || binding >= computeLimits.maxVertexInputBindings)
            throw std::invalid_argument("Node graphics exceeds Vulkan vertex input limits");
        vertexBindings.push_back({binding, 4 * components,
            pointer.divisor ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
        vertexAttributes.push_back({input.location, binding, format, 0});
        vertexBuffers.push_back({std::move(pointer), buffer->buffer, revision, components});
        draw->buffers.push_back(std::move(buffer));
    }
    const auto snapshotUniforms = [&](std::span<const VulkanNodeRender::UniformBinding> uniforms) {
        for (const auto& uniform : uniforms) {
            if (uniform.bytes.size() > computeLimits.maxUniformBufferRange)
                throw std::out_of_range("Node graphics uniform exceeds maxUniformBufferRange");
            if (!snapshot.blocks.emplace(VulkanProgramUniforms::Key{uniform.set, uniform.binding},
                    std::vector<std::byte>(uniform.bytes.begin(), uniform.bytes.end())).second)
                throw std::invalid_argument("Duplicate node graphics uniform binding");
        }
    };
    snapshotUniforms(command.uniforms);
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
                    (resource->config.viewType != nodeImageViewType(descriptor) ||
                     descriptor.imageMultisampled != (resource->samples > VK_SAMPLE_COUNT_1_BIT)))
                    throw std::invalid_argument("Texture image dimension or sample count does not match the graphics shader");
            }
        }
        if (resource->target.get() == active.get() || (resource->image.image &&
            std::ranges::any_of(active->managedColors, [&](const auto& attachment) {
                return resource->image.image == attachment.image;
            })))
            throw std::invalid_argument("A node cannot sample its active color attachment");
        if (resource->image.image && resource->image.image == active->depth.image)
            throw std::invalid_argument("A node cannot sample its active depth attachment");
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
    std::vector<const VulkanNodeRender::TextureBinding*> typedTextures;
    for (const auto& texture : command.textures) {
        // Tint can remove a sampler when the graph only reads explicit texels.
        if (texture.set >= sets.size()) continue;
        const auto& bindings = sets[texture.set];
        const auto binding = std::ranges::find_if(bindings, [&](const auto& entry) { return entry.binding == texture.binding; });
        if (binding == bindings.end()) continue;
        const auto value = nodeTextureValue(texture.texture);
        if (value.isHostObject("three.Texture")) {
            if (binding->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
                throw std::invalid_argument("A host texture cannot bind as a storage image");
            const auto hostTexture = std::static_pointer_cast<Texture>(value.hostPayload("three.Texture"));
            // Native volumes expose the same source data as the managed Data3DTexture.
            const bool sampledVolume = hostTexture->isData3DTexture && !hostTexture->isRenderTargetTexture &&
                                       dynamic_cast<const Data3DTexture*>(hostTexture.get());
            if (!sampledVolume) {
                typedTextures.push_back(&texture);
                continue;
            }
        }
        if (binding->descriptorType == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
            addStorageImage(texture, nodeTextureBinding(value, binding->descriptorType, textureResources));
        } else if (binding->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLER ||
                   binding->descriptorType == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
            addTexture(texture, nodeTextureBinding(value, binding->descriptorType, textureResources,
                                                   texture.comparisonSampler, commonRenderer));
        } else {
            throw std::invalid_argument("Node Vulkan textures require separate image and sampler bindings");
        }
    }
    for (const auto* texture : typedTextures) addTexture(*texture, nodeGraphicsTexture(texture->texture));
    requireNodeRenderPassAttachment(pass);
    if (command.readInitialUniforms)
        withNodeBindingCallback([&] { snapshotUniforms(command.readInitialUniforms()); });
    if (command.mode == 2) throw std::invalid_argument("WebGPU node graphics has no line-loop topology");
    snapshot.nodeStencil = nodeStencilState(command.material);
    managedProgramDescriptors(snapshot, *draw);
    const auto pipeline = managedProgramPipeline(snapshot, *draw->gpu, command.mode, vertexBindings, vertexAttributes);
    const auto [viewport, scissor] = framebufferViewportAndScissor(true, command.viewport ? &*command.viewport : nullptr,
                                                                 command.scissor ? &*command.scissor : nullptr);
    auto blendConstants = pass.blendConstants;
    if (command.material.isObject() && command.material.get("blending").strictEquals(CustomBlending)) {
        const auto color = command.material.get("blendColor");
        const auto alpha = command.material.get("blendAlpha");
        blendConstants = {};
        if (color.isObject()) {
            blendConstants[0] = float(color.get("r").toNumber());
            blendConstants[1] = float(color.get("g").toNumber());
            blendConstants[2] = float(color.get("b").toNumber());
        }
        if (!alpha.isUndefined()) blendConstants[3] = float(alpha.toNumber());
    }
    draw->retainNodeBuffers();
    PreparedNodeDraw prepared{
        .draw = std::move(draw), .index = std::move(indexBuffer), .indexSource = std::move(indexSource),
        .vertices = std::move(vertexBuffers), .renderPass = activeRenderPass(), .pipeline = pipeline,
        .viewport = viewport, .scissor = scissor,
        .stencilReference = snapshot.nodeStencil ? std::optional(snapshot.nodeStencil->reference) : std::nullopt,
        .blendConstants = blendConstants,
        .count = command.count, .instances = command.instanceCount, .start = command.start,
        .storageAccess = !snapshot.storage.empty() || !snapshot.storageImages.empty()
    };
    pass.commands.emplace_back([this, prepared = std::move(prepared)](auto& pass) {
        submitNodeDraw(prepared, pass);
    });
    pass.blendConstants = blendConstants;
}
