#include "renderers/vulkan/VulkanComputeDispatchSize.h"

#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using VulkanComputeDispatchSize::fromCount;
using Dimensions = std::array<std::uint32_t, 3>;

void expect(const Dimensions& actual, const Dimensions& expected, const char* message) {
    if (actual != expected) throw std::runtime_error(message);
}

template <typename Error, typename Operation>
void expectError(Operation operation, const char* message) {
    try {
        operation();
    } catch (const Error&) {
        return;
    }
    throw std::runtime_error(message);
}
} // namespace

int main() {
    try {
        constexpr Dimensions localSize{2, 2, 2};
        constexpr Dimensions limits{4, 3, 1};
        expect(fromCount(0, localSize, limits), {0, 1, 1}, "zero count");
        expect(fromCount(9, localSize, limits), {2, 1, 1}, "partial final workgroup");
        expect(fromCount(32, localSize, limits), {4, 1, 1}, "full first row");
        expect(fromCount(33, localSize, limits), {4, 2, 1}, "split into a second row");
        expect(fromCount(96, localSize, limits), {4, 3, 1}, "full dispatch");
        expectError<std::out_of_range>([&] { fromCount(97, localSize, {4, 3, 2}); },
            "count exceeding Y must fail without spilling into Z");
        expectError<std::invalid_argument>([&] { fromCount(0, {0, 1, 1}, limits); },
            "zero local size must fail");
        expectError<std::invalid_argument>([&] { fromCount(0, localSize, {4, 3, 0}); },
            "zero dispatch limit must fail");

        constexpr auto max32 = std::numeric_limits<std::uint32_t>::max();
        constexpr auto max64 = std::numeric_limits<std::uint64_t>::max();
        expect(fromCount(max64, {max32, max32, 1}, limits), {2, 1, 1}, "ceil without integer overflow");
        expectError<std::overflow_error>([&] { fromCount(max64, {max32, max32, 2}, limits); },
            "overflowing local size product must fail");
        expectError<std::out_of_range>([&] { fromCount(max64, {1, 1, 1}, {max32, max32, max32}); },
            "unrepresentable row count must fail");
    } catch (const std::exception& error) {
        std::cerr << "Vulkan compute dispatch size: " << error.what() << '\n';
        return 1;
    }
}
