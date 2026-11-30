#include "renderers/common/RendererComputeProgram.h"

#include "renderers/vulkan/VulkanCompute.h"
#include "renderers/webgpu/nodes/WGSLNodeBuilder.h"
#ifdef THREECPP_HAS_NATIVE_TINT
#include "renderers/vulkan/VulkanWgslCompiler.h"
#endif

#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace {
struct CompiledProgram {
    struct Location {
        std::uint32_t set, binding;
    };
    struct UniformLayout {
        Location location;
        std::size_t byteSize;
        std::vector<std::pair<std::string, std::size_t>> fields;
    };
    struct TextureLayout {
        Location image;
        std::optional<std::uint32_t> samplerBinding;
        std::uint32_t mipLevel;
        bool comparisonSampler;
    };
    std::vector<std::uint32_t> words;
    std::vector<Location> storage;
    std::vector<UniformLayout> uniforms;
    std::vector<TextureLayout> textures;
};

constexpr auto programType = "Renderer.ComputeProgram";

std::uint64_t dispatchCount(const JSValue& value, double max) {
    const auto n = value.toNumber();
    if (!std::isfinite(n) || n < 0 || n > max || std::trunc(n) != n)
        throw JSRangeError("Invalid compute dispatch size");
    return static_cast<std::uint64_t>(n);
}
}

JSValue buildRendererComputeProgram(const JSValue& computeNode, const JSValue& renderer) {
#ifdef THREECPP_HAS_NATIVE_TINT
    const auto build = buildWGSLComputeProgram(computeNode, renderer);
    auto compilation = VulkanWgslCompiler::compile(build.source, "main", "TSL compute");
    if (!compilation.compiled) throw std::runtime_error(compilation.diagnostics);

    const auto program = std::make_shared<CompiledProgram>();
    program->words = std::move(compilation.spirv);
    auto storage = JSValue::array();
    auto uniforms = JSValue::array();
    auto textures = JSValue::array();
    for (const auto& resource : build.storageBindings) {
        storage.set(JSValue(program->storage.size()), resource.attribute);
        program->storage.push_back({resource.group, resource.binding});
    }
    for (const auto& resource : build.uniformBindings) {
        CompiledProgram::UniformLayout layout{{resource.group, resource.binding}, resource.byteSize, {}};
        auto fields = JSValue::array();
        for (const auto& field : resource.fields) {
            fields.set(JSValue(layout.fields.size()), field.node);
            layout.fields.emplace_back(field.type, field.offset);
        }
        uniforms.set(JSValue(program->uniforms.size()), fields);
        program->uniforms.push_back(std::move(layout));
    }
    for (const auto& resource : build.textureBindings) {
        textures.set(JSValue(program->textures.size()), resource.node);
        program->textures.push_back({{resource.group, resource.imageBinding}, resource.samplerBinding,
                                      resource.mipLevel, resource.comparisonSampler});
    }
    auto result = JSValue::object();
    result.set("native", JSValue::hostObject(program, program.get(), programType));
    result.set("storage", storage);
    result.set("uniforms", uniforms);
    result.set("textures", textures);
    result.set("updateNodes", build.updateNodes);
    result.set("updateBeforeNodes", build.updateBeforeNodes);
    result.set("updateAfterNodes", build.updateAfterNodes);
    return result;
#else
    (void)computeNode;
    (void)renderer;
    throw std::logic_error("TSL compute requires the native Tint compiler");
#endif
}

void dispatchRendererComputeProgram(VulkanRenderer& backend, const JSValue& program, const JSValue& size) {
    const auto compiled = std::static_pointer_cast<CompiledProgram>(program.get("native").hostPayload(programType));
    const auto attributes = program.get("storage");
    const auto nodes = program.get("uniforms");
    std::vector<VulkanCompute::StorageBinding> storage;
    for (const auto& resource : compiled->storage)
        storage.push_back({resource.set, resource.binding, attributes.get(JSValue(storage.size()))});

    std::vector<std::vector<std::byte>> uniformBytes;
    std::vector<VulkanCompute::UniformBinding> uniforms;
    uniformBytes.reserve(compiled->uniforms.size());
    for (const auto& resource : compiled->uniforms) {
        const auto fields = nodes.get(JSValue(uniforms.size()));
        WGSLComputeUniformBinding binding{resource.location.set, resource.location.binding, resource.byteSize, {}};
        for (const auto& [type, offset] : resource.fields)
            binding.fields.push_back({fields.get(JSValue(binding.fields.size())), type, offset});
        uniforms.push_back({binding.group, binding.binding, uniformBytes.emplace_back(binding.bytes())});
    }
    std::vector<VulkanCompute::TextureBinding> textures;
    textures.reserve(compiled->textures.size() * 2);
    const auto textureNodes = program.get("textures");
    for (std::size_t i = 0; i < compiled->textures.size(); ++i) {
        const auto& resource = compiled->textures[i];
        const auto texture = textureNodes.get(JSValue(i)).get("value");
        textures.push_back({resource.image.set, resource.image.binding, texture, resource.mipLevel});
        if (resource.samplerBinding)
            textures.push_back({resource.image.set, *resource.samplerBinding, texture, 0,
                                resource.comparisonSampler});
    }
    if (size.type() == JSValue::Type::Number) {
        VulkanCompute::dispatchCount(backend, compiled->words, storage, dispatchCount(size, 9007199254740991.0),
                                     uniforms, textures);
    } else if (size.type() == JSValue::Type::Array) {
        std::array<std::uint32_t, 3> groups;
        for (std::size_t i = 0; i < groups.size(); ++i) {
            const auto value = size.get(JSValue(i));
            if (i != 0 && !value.toBoolean()) groups[i] = 1;
            else if (value.isUndefined()) groups[i] = 0;
            else groups[i] = static_cast<std::uint32_t>(dispatchCount(value, std::numeric_limits<std::uint32_t>::max()));
        }
        VulkanCompute::dispatch(backend, compiled->words, storage, groups, uniforms, textures);
    } else if (size.isObject() && size.get("isIndirectStorageBufferAttribute").strictEquals(true)) {
        VulkanCompute::dispatchIndirect(backend, compiled->words, storage, size, uniforms, true, textures);
    } else {
        throw JSTypeError("Expected a compute count, workgroup counts, or IndirectStorageBufferAttribute");
    }
}
