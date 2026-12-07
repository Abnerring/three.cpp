#pragma once

#include "renderers/vulkan/VulkanCompute.h"
#include "math/Vector4.h"
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The backend reads the interface of both SPIR-V entry points. Attribute names
// connect those locations to the geometry or to an explicit node attribute.
struct VulkanNodeRender {
    using UniformBinding = VulkanCompute::UniformBinding;
    using StorageBinding = VulkanCompute::StorageBinding;

    struct Attribute {
        std::uint32_t location;
        std::string name;
        JSValue attribute;
    };
    struct TextureBinding {
        std::uint32_t set;
        std::uint32_t binding;
        JSValue texture;
        std::uint32_t mipLevel = 0;
        bool comparisonSampler = false;
    };
    struct AttachmentClear {
        std::array<double, 4> rgba;
        std::vector<std::array<HIGH_PRECISION, 4>> attachmentColors;
        std::optional<float> depth;
        std::optional<std::uint32_t> stencil;
        bool color;
    };
    // Prepare commands in draw order and submit them only once the pass finishes.
    struct PassState {
        std::vector<std::function<void(PassState&)>> commands;
        std::weak_ptr<void> attachment;
        std::array<float, 4> blendConstants{};
        std::optional<AttachmentClear> pendingClear;
        JSValue framebuffer;
        std::optional<bool> previousPassOpen;
        bool multisampled = false;
        bool discardColor = false, discardDepth = false, discardStencil = false;
    };
    struct FramebufferCopy {
        std::array<std::uint32_t, 4> rectangle;
        std::shared_ptr<void> source, destination;
        bool generateMipmaps = false;
    };
    struct Viewport {
        std::array<double, 4> rectangle;
        double minDepth = 0, maxDepth = 1;
    };
    struct Draw {
        std::span<const std::uint32_t> vertex, fragment;
        std::string vertexEntry = "main", fragmentEntry = "main";
        JSValue geometry, material;
        std::span<const Attribute> attributes;
        std::span<const UniformBinding> uniforms;
        // First use of a textured binding reads the uniform values after texture uploads and their callbacks.
        std::function<std::span<const UniformBinding>()> readInitialUniforms;
        std::span<const StorageBinding> storage;
        std::span<const TextureBinding> textures;
        std::uint32_t start = 0, count = 0, instanceCount = 1;
        // Primitive topology values follow the existing renderer draw modes.
        std::uint32_t mode = 4;
        bool frontFaceCW = false;
        // Entries follow render target order. Undefined entries inherit material blending.
        // An empty span applies material blending to every attachment.
        std::span<const JSValue> attachmentBlendModes;
        std::optional<Viewport> viewport;
        std::optional<Vector4> scissor;
    };

    static void setRenderTarget(VulkanRenderer& renderer, const JSValue& target,
                                std::uint32_t face, std::uint32_t mip, bool reversedDepth,
                                const JSValue& externalTexture = {}, const JSValue& externalView = {},
                                const JSValue& externalViewDescriptors = {});
    static void initRenderTarget(VulkanRenderer& renderer, const JSValue& target, bool reversedDepth,
                                 const JSValue& externalTexture = {}, const JSValue& externalViewDescriptors = {});
    struct TextureSize { JSValue width, height, depth; };
    static TextureSize getTextureSize(const JSValue& texture);
    static JSValue getTargetDepthTexture(VulkanRenderer& renderer, const JSValue& target, std::uint32_t mip);
    static void updateScreenDepth(VulkanRenderer& renderer, bool stencil, bool reversedDepth,
                                  std::uint32_t samples, bool copyingDepth);
    static bool defaultStencil(const VulkanRenderer& renderer);
    static bool defaultReversedDepth(const VulkanRenderer& renderer);
    static void begin(VulkanRenderer& renderer, PassState& pass, bool color, bool depth, bool stencil,
                      const JSValue& mrt, const std::array<double, 4>& clearColor,
                      double clearDepth = 1, std::uint32_t clearStencil = 0);
    static void clear(VulkanRenderer& renderer, const JSValue& target, bool color, bool depth, bool stencil,
                      const std::array<double, 4>& clearColor, double clearDepth, std::uint32_t clearStencil);
    static void finish(VulkanRenderer& renderer, const JSValue& target, PassState& pass, bool generateMipmaps = true);
    static void cancel(VulkanRenderer& renderer, PassState& pass);
    static FramebufferCopy prepareFramebufferCopy(VulkanRenderer& renderer, const JSValue& texture,
                                                   const JSValue& renderTarget, const JSValue& attachment,
                                                   const JSValue& commonRenderer, std::array<std::uint32_t, 4> rectangle,
                                                   std::uint32_t currentSamples);
    static std::optional<std::uint32_t> textureSampleCount(VulkanRenderer& renderer, const JSValue& texture);
    static void copyFramebufferToTexture(VulkanRenderer& renderer, const FramebufferCopy& copy, std::uint32_t layer,
                                         bool resolveColor, PassState* activePass = nullptr);
    static JSValue readRenderTargetPixelsAsync(VulkanRenderer& renderer, const JSValue& target,
                                              std::uint32_t x, std::uint32_t y, std::uint32_t width,
                                              std::uint32_t height, std::uint32_t index, std::uint32_t face);
    static void draw(VulkanRenderer& renderer, const Draw& command, PassState& pass, const JSValue& commonRenderer);
};
