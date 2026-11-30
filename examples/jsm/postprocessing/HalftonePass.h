#pragma once
#include "core/JSModuleObject.h"

JSValue nativeHalftonePassModule();
JSValue nativeHalftonePassBinding(const std::string& name);
JSValue nativeHalftonePassConstructor();

inline constexpr JSModuleObject HalftonePassModule{nativeHalftonePassModule};
