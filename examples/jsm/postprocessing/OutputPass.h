#pragma once
#include "core/JSModuleObject.h"

JSValue nativeOutputPassModule();
JSValue nativeOutputPassBinding(const std::string& name);
JSValue nativeOutputPassConstructor();

inline constexpr JSModuleObject OutputPassModule{nativeOutputPassModule};
