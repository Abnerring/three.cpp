#pragma once

#include "core/JSModuleObject.h"

JSValue nativeFXAAPassModule();
JSValue nativeFXAAPassBinding(const std::string& name);
JSValue nativeFXAAPassConstructor();

inline constexpr JSModuleObject FXAAPassModule{nativeFXAAPassModule};
