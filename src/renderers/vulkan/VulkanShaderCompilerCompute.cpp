#include "renderers/vulkan/VulkanShaderCompiler.h"
#include "essl/NativeCompile.h"

VulkanShaderCompiler::ComputeResult VulkanShaderCompiler::compileCompute(
        const std::string& source, const std::string& name) {
    ComputeResult result;
    result.compiled = threecppEssl::compileCompute(source, name, result.spirv, result.diagnostics);
    return result;
}
