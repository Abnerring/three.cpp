#pragma once
#include "core/JSModuleObject.h"

JSValue nativeOutlinePassModule();
JSValue nativeOutlinePassBinding(const std::string& name);
JSValue nativeOutlinePassConstructor();

inline constexpr JSModuleObject OutlinePassModule{nativeOutlinePassModule};
