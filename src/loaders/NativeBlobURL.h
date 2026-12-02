#pragma once

#include "core/NativeArray.h"
#include <span>
#include <string_view>

// In-memory object URLs for native resources. Each read returns a fresh snapshot.
namespace NativeBlobURL {
bool recognizes(std::string_view url);
JSValue create(const Uint8Array& bytes);
void revoke(const JSValue& url);
JSValue read(const JSValue& url);
std::string decodeText(std::span<const std::uint8_t> bytes);
}
