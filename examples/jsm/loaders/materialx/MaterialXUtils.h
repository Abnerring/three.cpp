#pragma once

#include "core/JSModuleObject.h"

namespace MaterialXUtils {
JSValue textureAddressModeWrapping();
inline constexpr JSModuleObject TEXTURE_ADDRESS_MODE_WRAPPING{textureAddressModeWrapping};

JSValue normalizeSpaceName(const JSValue& value = {}, const JSValue& fallback = {});
JSValue isBooleanNode(const JSValue& node = {});
JSValue toBooleanNode(const JSValue& node = {});
int getComponentCountForType(const JSValue& type = {});
JSValue toVec3Channels(const JSValue& input = {});
JSValue resolveTextureAddressMode(const JSValue& value = {});
}
