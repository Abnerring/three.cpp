#pragma once
#include "core/JSValue.h"

// Images expose width, height and top-row-first RGBA8 Uint8Array data.
// Bitmap decoding applies the requested orientation and alpha representation before upload.
namespace NativeImage {
inline constexpr auto bitmapSlot = "NativeImage.bitmap";
inline constexpr auto premultipliedSlot = "NativeImage.premultiplied";
JSValue decode(const JSValue& loader, const JSValue& request, bool bitmap);
}
