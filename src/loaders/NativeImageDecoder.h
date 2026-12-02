#pragma once
#include "core/JSValue.h"

// The bitmap owns its decoded pixels until close(). Uploads of ordinary native
// images and custom decoder results continue to consume their public data view.
namespace NativeImage {
inline constexpr auto bitmapSlot = "NativeImage.bitmap";
inline constexpr auto premultipliedSlot = "NativeImage.premultiplied";
JSValue pixelData(const JSValue& image);
JSValue decode(const JSValue& loader, const JSValue& request, bool bitmap);
}
