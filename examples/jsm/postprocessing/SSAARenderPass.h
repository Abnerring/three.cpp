#pragma once
#include "core/JSModuleObject.h"

JSValue nativeSSAARenderPassModule();
JSValue nativeSSAARenderPassBinding(const std::string& name);
JSValue nativeSSAARenderPassConstructor();

inline constexpr JSModuleObject SSAARenderPassModule{nativeSSAARenderPassModule};
