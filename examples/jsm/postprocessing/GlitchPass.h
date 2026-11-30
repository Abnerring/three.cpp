#pragma once

#include "core/JSModuleObject.h"

JSValue nativeGlitchPassModule();
JSValue nativeGlitchPassBinding(const std::string& name);
JSValue nativeGlitchPassConstructor();

inline constexpr JSModuleObject GlitchPassModule{nativeGlitchPassModule};
