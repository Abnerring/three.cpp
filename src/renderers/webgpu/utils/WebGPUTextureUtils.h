#pragma once

#include "constants.h"
#include "core/JSValue.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

struct WebGPUStorageTextureFormat {
    std::string_view name;
    double format;
    double type;
    std::uint32_t components;
    std::uint32_t componentBytes;
    double integerFormat = 0;
};

inline constexpr auto webGPUStorageTextureFormats = std::to_array<WebGPUStorageTextureFormat>({
    {"rgba8unorm", RGBAFormat, UnsignedByteType, 4, 1},
    {"rgba8snorm", RGBAFormat, ByteType, 4, 1},
    {"rgba16float", RGBAFormat, HalfFloatType, 4, 2},
    {"rgba32float", RGBAFormat, FloatType, 4, 4},
    {"rg32float", RGFormat, FloatType, 2, 4},
    {"r32float", RedFormat, FloatType, 1, 4},
    {"rgba32sint", RGBAFormat, IntType, 4, 4, RGBAIntegerFormat},
    {"rg32sint", RGFormat, IntType, 2, 4, RGIntegerFormat},
    {"r32sint", RedFormat, IntType, 1, 4, RedIntegerFormat},
    {"rgba32uint", RGBAFormat, UnsignedIntType, 4, 4, RGBAIntegerFormat},
    {"rg32uint", RGFormat, UnsignedIntType, 2, 4, RGIntegerFormat},
    {"r32uint", RedFormat, UnsignedIntType, 1, 4, RedIntegerFormat},
});

inline const WebGPUStorageTextureFormat& webGPUStorageTextureFormat(const JSValue& texture) {
    const auto format = texture.get("format");
    const auto type = texture.get("type");
    for (const auto& candidate : webGPUStorageTextureFormats) {
        if (!type.strictEquals(candidate.type)) continue;
        if (!format.strictEquals(candidate.format) &&
            !(candidate.integerFormat && format.strictEquals(candidate.integerFormat))) continue;
        if (candidate.type == UnsignedByteType && texture.get("colorSpace").strictEquals(SRGBColorSpace))
            throw std::invalid_argument("sRGB textures do not support storage bindings");
        return candidate;
    }
    throw std::invalid_argument("Unsupported WebGPU storage texture format or type");
}

inline const WebGPUStorageTextureFormat& webGPUStorageTextureImageFormat(const JSValue& texture) {
    const auto internal = texture.get("internalFormat");
    if (!internal.toBoolean()) return webGPUStorageTextureFormat(texture);
    for (const auto& candidate : webGPUStorageTextureFormats) {
        if (internal.strictEquals(std::string(candidate.name))) return candidate;
    }
    throw std::invalid_argument("Unsupported WebGPU storage texture internal format");
}
