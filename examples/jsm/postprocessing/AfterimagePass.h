#pragma once

#include "core/JSModuleObject.h"

JSValue nativeAfterimagePassModule();
JSValue nativeAfterimagePassBinding(const std::string& name);
JSValue nativeAfterimagePassConstructor();

inline constexpr JSModuleObject AfterimagePassModule{nativeAfterimagePassModule};
