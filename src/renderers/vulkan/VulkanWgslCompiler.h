#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class VulkanWgslCompiler {
  public:
    struct Result {
        bool compiled = false;
        std::string diagnostics;
        std::vector<std::uint32_t> spirv;
    };

    // Compile a single vertex, fragment or compute entry point to SPIR-V 1.3.
    // The module preserves its WGSL entry point name and resource bindings.
    static Result compile(std::string_view source, std::string_view entryPoint = "main",
                          std::string_view name = "shader.wgsl");
};
