#pragma once
#include "core/JSModuleObject.h"

JSValue nativeLUTPassModule();
JSValue nativeLUTPassBinding(const std::string& name);
JSValue nativeLUTPassConstructor();

inline constexpr JSModuleObject LUTPassModule{nativeLUTPassModule};
