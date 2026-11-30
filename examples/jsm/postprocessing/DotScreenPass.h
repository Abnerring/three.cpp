#pragma once

#include "core/JSModuleObject.h"

JSValue nativeDotScreenPassModule();
JSValue nativeDotScreenPassBinding(const std::string& name);
JSValue nativeDotScreenPassConstructor();

inline constexpr JSModuleObject DotScreenPassModule{nativeDotScreenPassModule};
