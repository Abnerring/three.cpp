#pragma once
#include "core/JSModuleObject.h"

JSValue nativeTAARenderPassModule();
JSValue nativeTAARenderPassBinding(const std::string& name);
JSValue nativeTAARenderPassConstructor();

inline constexpr JSModuleObject TAARenderPassModule{nativeTAARenderPassModule};
