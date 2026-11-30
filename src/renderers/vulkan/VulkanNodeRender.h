#pragma once

#include "renderers/vulkan/VulkanCompute.h"
#include <string>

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
    };
    struct Draw {
        std::span<const std::uint32_t> vertex, fragment;
        std::string vertexEntry = "main", fragmentEntry = "main";
        JSValue geometry, material;
        std::span<const Attribute> attributes;
        std::span<const UniformBinding> uniforms;
        std::span<const StorageBinding> storage;
        std::span<const TextureBinding> textures;
        std::uint32_t start = 0, count = 0, instanceCount = 1;
        // Primitive topology values follow the existing renderer draw modes.
        std::uint32_t mode = 4;
        bool frontFaceCW = false;
    };

    static void draw(VulkanRenderer& renderer, const Draw& command);
};
