#pragma once

#include "core/JSValue.h"

#include <array>
#include <cstddef>
#include <cstdint>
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
};

struct WGSLComputeUniformBinding {
    std::uint32_t group;
    std::uint32_t binding;
    std::size_t byteSize;
    std::vector<WGSLComputeUniformField> fields;

    // Read current node values after NodeFrame has updated them.
    std::vector<std::byte> bytes() const;
};

struct WGSLComputeProgram {
    std::string source;
    std::array<std::uint32_t, 3> workgroupSize;
    std::vector<WGSLComputeStorageBinding> storageBindings;
    std::vector<WGSLComputeUniformBinding> uniformBindings;
    JSValue updateNodes;
    JSValue updateBeforeNodes;
    JSValue updateAfterNodes;
};

WGSLComputeProgram buildWGSLComputeProgram(const JSValue& computeNode, const JSValue& renderer);
