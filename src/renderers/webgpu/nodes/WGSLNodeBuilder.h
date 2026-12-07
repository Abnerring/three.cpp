#pragma once

#include "core/JSValue.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct WGSLComputeStorageBinding {
    std::uint32_t group;
    std::uint32_t binding;
    JSValue attribute;
    bool readOnly;
};

struct WGSLComputeUniformField {
    JSValue node;
    std::string type;
    std::size_t offset;
    std::size_t arrayCount = 0;
    bool cameraIndex = false;
};

struct WGSLComputeUniformBinding {
    std::uint32_t group;
    std::uint32_t binding;
    std::size_t byteSize;
    std::vector<WGSLComputeUniformField> fields;

    // Read current node values after NodeFrame has updated them.
    std::vector<std::byte> bytes() const;
};

struct WGSLTextureBinding {
    std::uint32_t group;
    std::uint32_t imageBinding;
    std::optional<std::uint32_t> samplerBinding;
    JSValue node;
    std::uint32_t mipLevel = 0;
    bool comparisonSampler = false;
};

struct WGSLComputeProgram {
    std::string source;
    std::array<std::uint32_t, 3> workgroupSize;
    std::vector<WGSLComputeStorageBinding> storageBindings;
    std::vector<WGSLComputeUniformBinding> uniformBindings;
    std::vector<WGSLTextureBinding> textureBindings;
    JSValue updateNodes;
    JSValue updateBeforeNodes;
    JSValue updateAfterNodes;
};

WGSLComputeProgram buildWGSLComputeProgram(const JSValue& computeNode, const JSValue& renderer);

struct WGSLVertexAttribute {
    std::uint32_t location;
    std::string name;
    std::string type;
    JSValue node; // Absent for attributes fetched by name from the current geometry.
    std::string inferredType;

    JSValue resolve(const JSValue& geometry) const;
    static std::string inferType(const JSValue& attribute);
};

struct WGSLGraphicsStorageBinding {
    std::uint32_t group;
    std::uint32_t binding;
    JSValue node;
};

struct WGSLGraphicsProgram {
    std::string vertexSource;
    std::string fragmentSource;
    std::vector<WGSLVertexAttribute> attributes;
    std::vector<WGSLGraphicsStorageBinding> storageBindings;
    std::vector<WGSLComputeUniformBinding> uniformBindings;
    std::vector<WGSLTextureBinding> textureBindings;
    JSValue updateNodes;
    JSValue updateBeforeNodes;
    JSValue updateAfterNodes;
};

WGSLGraphicsProgram buildWGSLGraphicsProgram(const JSValue& object, const JSValue& renderer,
                                             const JSValue& scene, const JSValue& camera,
                                             const JSValue& lightsNode = nullptr,
                                             const JSValue& material = {},
                                             const JSValue& clippingContext = nullptr);
