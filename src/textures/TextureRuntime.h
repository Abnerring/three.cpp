#pragma once

#include <memory>

class EventDispatcher;
class JSValue;
class Texture;

namespace TextureRuntime {
inline constexpr auto dataTextureAdapterSlot = "three.DataTexture.numericTexture";

void setNeedsUpdateObserver(JSValue texture, const JSValue& observer);
JSValue numericDataTextureValue(const Texture& texture);
// Internal notifications for disposals originating from the typed adapter.
std::shared_ptr<EventDispatcher> numericDataTextureDisposals(JSValue texture);
void refreshNumericDataTextureForUpload(Texture& texture);
}
