#pragma once

class JSValue;
class Texture;

namespace TextureRuntime {
inline constexpr auto dataTextureAdapterSlot = "three.DataTexture.numericTexture";

void setNeedsUpdateObserver(JSValue texture, const JSValue& observer);
void refreshNumericDataTextureForUpload(Texture& texture);
}
