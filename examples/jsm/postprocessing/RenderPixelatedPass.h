#pragma once
#include "core/JSModuleObject.h"

JSValue nativeRenderPixelatedPassModule();
JSValue nativeRenderPixelatedPassBinding(const std::string& name);
JSValue nativeRenderPixelatedPassConstructor();

inline constexpr JSModuleObject RenderPixelatedPassModule{nativeRenderPixelatedPassModule};
