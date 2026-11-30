#include "CompilerInternal.h"
#include "NativeCompile.h"

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <spirv-tools/libspirv.hpp>

#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace threecppEssl {
namespace {
void appendDiagnostic(std::string& diagnostics, std::string_view phase, std::string_view message) {
    if (message.empty()) return;
    if (!diagnostics.empty() && diagnostics.back() != '\n') diagnostics += '\n';
    diagnostics += phase;
    diagnostics += ": ";
    diagnostics += message;
}
}

bool compileCompute(const std::string& source, const std::string& name,
                    std::vector<std::uint32_t>& spirv, std::string& diagnostics) {
    spirv.clear();
    diagnostics.clear();
    const char* phase = "validate compute source";
    try {
        if (source.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            throw std::invalid_argument("GLSL source exceeds native parser length");
        if (source.find('\0') != std::string::npos || name.find('\0') != std::string::npos)
            throw std::invalid_argument("Embedded NUL in GLSL source or diagnostic name");

        phase = "initialize glslang";
        std::lock_guard guard(glslangProcessMutex());

        const char* text = source.data();
        const char* label = name.c_str();
        const int length = static_cast<int>(source.size());
        glslang::TShader shader(EShLangCompute);
        shader.setStringsWithLengthsAndNames(&text, &length, &label, 1);
        shader.setEnvInput(glslang::EShSourceGlsl, EShLangCompute, glslang::EShClientVulkan, 100);
        shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_1);
        shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
        constexpr auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);

        phase = "parse compute GLSL";
        const bool parsed = shader.parse(GetDefaultResources(), 450, false, messages);
        const std::string shaderLog = std::string(shader.getInfoLog()) + shader.getInfoDebugLog();
        appendDiagnostic(diagnostics, phase, shaderLog);
        if (!parsed) {
            if (shaderLog.empty()) appendDiagnostic(diagnostics, phase, "glslang rejected the source");
            return false;
        }

        phase = "link compute program";
        glslang::TProgram program;
        program.addShader(&shader);
        const bool linked = program.link(messages);
        const std::string programLog = std::string(program.getInfoLog()) + program.getInfoDebugLog();
        appendDiagnostic(diagnostics, phase, programLog);
        if (!linked) {
            if (programLog.empty()) appendDiagnostic(diagnostics, phase, "glslang failed to link the program");
            return false;
        }

        phase = "emit compute SPIR-V";
        const auto* intermediate = program.getIntermediate(EShLangCompute);
        if (!intermediate) throw std::runtime_error("Missing compute intermediate");
        std::vector<std::uint32_t> words;
        spv::SpvBuildLogger logger;
        glslang::SpvOptions options;
        glslang::GlslangToSpv(*intermediate, words, &logger, &options);
        appendDiagnostic(diagnostics, phase, logger.getAllMessages());
        if (words.size() < 5 || words[0] != 0x07230203u || words[1] != 0x00010000u)
            throw std::runtime_error("Expected SPIR-V 1.0 module");

        phase = "validate compute SPIR-V";
        spvtools::SpirvTools validator(SPV_ENV_VULKAN_1_1);
        if (!validator.IsValid()) throw std::runtime_error("Failed to initialize SPIR-V validator");
        validator.SetMessageConsumer([&](spv_message_level_t, const char*, const spv_position_t& position,
                                         const char* message) {
            appendDiagnostic(diagnostics, phase, std::to_string(position.index) + ": " + message);
        });
        if (!validator.Validate(words)) throw std::runtime_error("Invalid compute module for Vulkan 1.1");

        spirv = std::move(words);
        return true;
    } catch (const std::exception& error) {
        appendDiagnostic(diagnostics, phase, error.what());
        return false;
    }
}
} // namespace threecppEssl
