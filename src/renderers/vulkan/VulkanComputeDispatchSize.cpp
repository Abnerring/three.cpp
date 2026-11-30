#include "renderers/vulkan/VulkanComputeDispatchSize.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace {
std::uint64_t ceilDivide(std::uint64_t numerator, std::uint64_t denominator) {
    return numerator / denominator + (numerator % denominator != 0);
}
} // namespace

std::array<std::uint32_t, 3> VulkanComputeDispatchSize::fromCount(
    std::uint64_t count,
    const std::array<std::uint32_t, 3>& localSize,
    const std::array<std::uint32_t, 3>& maxWorkGroupCount) {
    if (std::ranges::find(localSize, 0u) != localSize.end() ||
        std::ranges::find(maxWorkGroupCount, 0u) != maxWorkGroupCount.end()) {
        throw std::invalid_argument("Vulkan compute dimensions and workgroup limits must be positive");
    }

    std::uint64_t invocationsPerGroup = 1;
    for (const auto dimension : localSize) {
        if (invocationsPerGroup > std::numeric_limits<std::uint64_t>::max() / dimension) {
            throw std::overflow_error("Vulkan compute local workgroup size product exceeds uint64_t");
        }
        invocationsPerGroup *= dimension;
    }

    const auto groups = ceilDivide(count, invocationsPerGroup);
    const auto maxX = maxWorkGroupCount[0];
    if (groups <= maxX) return {static_cast<std::uint32_t>(groups), 1, 1};

    const auto rows = ceilDivide(groups, maxX);
    if (rows > maxWorkGroupCount[1]) {
        throw std::out_of_range("Vulkan compute dispatch exceeds X and Y workgroup limits");
    }
    return {maxX, static_cast<std::uint32_t>(rows), 1};
}
