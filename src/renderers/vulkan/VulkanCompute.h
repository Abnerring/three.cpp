#pragma once

#include "core/JSValue.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

class VulkanRenderer;

// Backend interface for compute shaders emitted by node builders. Uses the same
// device and queue as the renderer. A submission completes before returning.
struct VulkanCompute {
    struct StorageBinding {
        std::uint32_t set;
        std::uint32_t binding;
        JSValue attribute;
    };
    struct UniformBinding {
        std::uint32_t set;
        std::uint32_t binding;
        std::span<const std::byte> bytes;
    };
    struct TextureBinding {
        std::uint32_t set;
        std::uint32_t binding;
        JSValue texture;
        std::uint32_t mipLevel = 0;
        bool comparisonSampler = false;
    };

    static void dispatch(VulkanRenderer& renderer, std::span<const std::uint32_t> spirv,
                         std::span<const StorageBinding> bindings, std::array<std::uint32_t, 3> groups,
                         std::span<const UniformBinding> uniforms = {},
                         std::span<const TextureBinding> textures = {});
    static void dispatchCount(VulkanRenderer& renderer, std::span<const std::uint32_t> spirv,
                              std::span<const StorageBinding> bindings, std::uint64_t count,
                              std::span<const UniformBinding> uniforms = {},
                              std::span<const TextureBinding> textures = {});
    static void dispatchIndirect(VulkanRenderer& renderer, std::span<const std::uint32_t> spirv,
                                 std::span<const StorageBinding> bindings, const JSValue& attribute,
                                 std::span<const UniformBinding> uniforms = {},
                                 bool updateIndirectAttribute = false,
                                 std::span<const TextureBinding> textures = {});
    static std::vector<std::byte> readStorage(VulkanRenderer& renderer, const JSValue& attribute,
                                             std::size_t offset = 0, std::size_t count = std::dynamic_extent);
    static bool hasStorage(VulkanRenderer& renderer, const JSValue& attribute);
    static std::uint64_t beginReadStorage(VulkanRenderer& renderer, const JSValue& attribute, std::size_t offset,
                                          std::size_t count, const JSValue& target = {}, std::size_t capacity = 0);
    // A completed result consumes the request. Polling never waits on its fence.
    static std::optional<std::vector<std::byte>> pollReadStorage(VulkanRenderer& renderer, std::uint64_t id);
    static void cancelReadStorage(VulkanRenderer& renderer, std::uint64_t id);
    static void disposeReadback(VulkanRenderer& renderer, const JSValue& target);
};
