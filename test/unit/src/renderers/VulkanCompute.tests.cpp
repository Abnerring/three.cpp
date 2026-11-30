#include "Constants.h"
#include "core/JSGlobal.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/common/IndirectStorageBufferAttribute.h"
#include "renderers/common/StorageBufferAttribute.h"
#include "renderers/vulkan/VulkanCompute.h"
#include "renderers/vulkan/VulkanShaderCompiler.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr std::size_t storageCount = 16;
constexpr std::size_t invocationCount = 10;
constexpr std::size_t localSize = 8;

// Count 10 requires two groups of 8. The shader must preserve the remaining six elements.
constexpr auto shader = R"glsl(#version 450
layout(local_size_x = 8) in;
layout(std430, set = 2, binding = 5) buffer Storage {
    uint values[];
} storage;
void main() {
    uint index = gl_GlobalInvocationID.x;
    if (index >= 10u) return;
    storage.values[index] += index + 1u;
}
)glsl";

constexpr auto indirectProducer = R"glsl(#version 450
layout(local_size_x = 1) in;
layout(std430, set = 0, binding = 1) writeonly buffer Arguments {
    uint groups[];
} arguments;
void main() {
    arguments.groups[0] = 1u;
    arguments.groups[1] = 1u;
    arguments.groups[2] = 1u;
}
)glsl";

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expectStorage(const std::vector<std::byte>& bytes, std::span<const std::uint32_t> expected,
                   const char* stage) {
    if (bytes.size() != expected.size_bytes()) {
        throw std::runtime_error(std::string(stage) + " returned an unexpected byte count");
    }
    for (std::size_t index = 0; index < expected.size(); ++index) {
        std::uint32_t actual = 0;
        std::memcpy(&actual, bytes.data() + index * sizeof(actual), sizeof(actual));
        if (actual != expected[index]) {
            throw std::runtime_error(std::string(stage) + " element " + std::to_string(index) +
                " expected " + std::to_string(expected[index]) + ", got " + std::to_string(actual));
        }
    }
}

void run(bool validation) {
    const auto compiled = VulkanShaderCompiler::compileCompute(shader, "storage-update.comp");
    if (!compiled.compiled) throw std::runtime_error(compiled.diagnostics);

    VulkanRendererParameters parameters;
    parameters.width = parameters.height = 8;
    parameters.validation = validation;
    VulkanRenderer renderer(parameters);
    require(!validation || renderer.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    auto attribute = nativeStorageBufferAttributeConstructor().construct(
        {static_cast<double>(storageCount), 1, nativeGlobalBinding("Uint32Array")});
    auto values = attribute.get("array");
    std::array<std::uint32_t, storageCount> expected{};
    for (std::size_t index = 0; index < expected.size(); ++index) {
        expected[index] = 1000 + static_cast<std::uint32_t>(index);
        values.set(JSValue(index), expected[index]);
    }
    const std::array bindings{VulkanCompute::StorageBinding{2, 5, attribute}};
    auto incrementPrefix = [&](std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            expected[index] += static_cast<std::uint32_t>(index + 1);
        }
    };
    const auto version = attribute.get("version");

    VulkanCompute::dispatchCount(renderer, compiled.spirv, bindings, invocationCount);
    incrementPrefix(invocationCount);
    expectStorage(VulkanCompute::readStorage(renderer, attribute), expected, "count dispatch");
    require(values.get("3").strictEquals(1003), "GPU writes modified the backing CPU array");

    VulkanCompute::dispatch(renderer, compiled.spirv, bindings, {1, 1, 1});
    incrementPrefix(localSize);
    expectStorage(VulkanCompute::readStorage(renderer, attribute), expected, "repeated dispatch");
    require(attribute.get("version").strictEquals(version), "GPU writes changed the CPU attribute version");

    values.set("3", 2003);
    values.set("4", 2004);
    values.set("7", 9007); // This CPU edit lies outside the update range.
    attribute.get("addUpdateRange").call(attribute, {3, 2});
    attribute.set("needsUpdate", true);
    expected[3] = 2003;
    expected[4] = 2004;
    VulkanCompute::dispatchCount(renderer, compiled.spirv, bindings, invocationCount);
    incrementPrefix(invocationCount);
    expectStorage(VulkanCompute::readStorage(renderer, attribute), expected, "range upload");
    require(attribute.get("updateRanges").get("length").strictEquals(0), "Uploaded range was not cleared");

    const auto bytes = VulkanCompute::readStorage(renderer, attribute, 3 * sizeof(std::uint32_t),
                                                  2 * sizeof(std::uint32_t));
    expectStorage(bytes, std::span(expected).subspan(3, 2), "range readback");

    const auto producer = VulkanShaderCompiler::compileCompute(indirectProducer, "dispatch-arguments.comp");
    if (!producer.compiled) throw std::runtime_error(producer.diagnostics);
    const auto arguments = nativeIndirectStorageBufferAttributeConstructor().construct({3, 1});
    arguments.get("setUsage").call(arguments, {DynamicDrawUsage});
    const std::array producerBindings{VulkanCompute::StorageBinding{0, 1, arguments}};
    VulkanCompute::dispatch(renderer, producer.spirv, producerBindings, {1, 1, 1});
    VulkanCompute::dispatchIndirect(renderer, compiled.spirv, bindings, arguments);
    incrementPrefix(localSize);
    expectStorage(VulkanCompute::readStorage(renderer, attribute), expected, "GPU-generated indirect dispatch");
    expectStorage(VulkanCompute::readStorage(renderer, arguments), std::array<std::uint32_t, 3>{1, 1, 1},
                  "generated dispatch arguments");

    attribute.get("dispose").call(attribute);
    bool disposed = false;
    try {
        (void)VulkanCompute::readStorage(renderer, attribute);
    } catch (const std::invalid_argument&) {
        disposed = true;
    }
    require(disposed, "Disposed storage attribute still has a GPU buffer");

    for (std::size_t index = 0; index < expected.size(); ++index) {
        expected[index] = static_cast<std::uint32_t>(values.get(JSValue(index)).toNumber());
    }
    VulkanCompute::dispatch(renderer, compiled.spirv, bindings, {1, 1, 1});
    incrementPrefix(localSize);
    expectStorage(VulkanCompute::readStorage(renderer, attribute), expected, "rebind after dispose");
    for (const auto& message : renderer.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Vulkan compute scenarios passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Vulkan compute failed: " << error.what() << '\n';
        return 1;
    }
}
