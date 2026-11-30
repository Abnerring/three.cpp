#pragma once

#include "core/JSModuleObject.h"

JSValue nativeCubeTexturePassModule();
JSValue nativeCubeTexturePassBinding(const std::string& name);
JSValue nativeCubeTexturePassConstructor();

inline constexpr JSModuleObject CubeTexturePassModule{nativeCubeTexturePassModule};
