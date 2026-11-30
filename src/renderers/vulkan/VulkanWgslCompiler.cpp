#include "renderers/vulkan/VulkanWgslCompiler.h"

#include "src/tint/api/helpers/generate_bindings.h"
#include "src/tint/lang/spirv/writer/writer.h"
#include "src/tint/lang/wgsl/reader/reader.h"
#include "src/tint/utils/diagnostic/source.h"
#include <spirv-tools/libspirv.hpp>

#include <utility>

VulkanWgslCompiler::Result VulkanWgslCompiler::compile(
    std::string_view source, std::string_view entryPoint, std::string_view name) {
    if (entryPoint.empty()) return {false, "A WGSL entry point name is required", {}};

    const tint::Source::File file(std::string{name}, source);
    auto ir = tint::wgsl::reader::WgslToIR(&file);
    if (ir != tint::Success) return {false, ir.Failure().reason, {}};

    tint::spirv::writer::Options options;
    options.entry_point_name = entryPoint;
    options.spirv_version = tint::spirv::writer::SpvVersion::kSpv13;
    options.bindings = tint::GenerateBindings(ir.Get(), options.entry_point_name,
                                              /*set_group_to_zero=*/false, /*flatten_bindings=*/false);
    auto output = tint::spirv::writer::Generate(ir.Get(), options);
    if (output != tint::Success) {
        return {false, std::string{name} + ": " + output.Failure().reason, {}};
    }

    spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_1);
    if (!validator.IsValid()) return {false, "Failed to initialize the SPIR-V validator", {}};

    std::string diagnostics;
    validator.SetMessageConsumer([&](spv_message_level_t, const char*, const spv_position_t& position,
                                     const char* message) {
        if (!diagnostics.empty()) diagnostics += '\n';
        diagnostics += std::string{name} + ": SPIR-V word " + std::to_string(position.index) + ": " + message;
    });
    if (!validator.Validate(output->spirv)) {
        if (diagnostics.empty()) diagnostics = "Invalid WGSL SPIR-V module for Vulkan 1.1";
        return {false, std::move(diagnostics), {}};
    }
    return {true, std::move(diagnostics), std::move(output->spirv)};
}
