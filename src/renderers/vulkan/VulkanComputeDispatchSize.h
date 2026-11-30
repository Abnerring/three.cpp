#pragma once

#include <array>
#include <cstdint>

namespace VulkanComputeDispatchSize {

// Convert a scalar invocation count to workgroups using the pinned WebGPUBackend
// X-then-Y split. Local sizes and dispatch limits must be positive.
std::array<std::uint32_t, 3> fromCount(
    std::uint64_t count,
    const std::array<std::uint32_t, 3>& localSize,
    const std::array<std::uint32_t, 3>& maxWorkGroupCount);

} // namespace VulkanComputeDispatchSize
