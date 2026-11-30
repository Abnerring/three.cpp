#pragma once
#include "core/JSModuleObject.h"

JSValue nativeSSRPassModule();
JSValue nativeSSRPassBinding(const std::string& name);
JSValue nativeSSRPassConstructor();

inline constexpr JSModuleObject SSRPassModule{nativeSSRPassModule};
