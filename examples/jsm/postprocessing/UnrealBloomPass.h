#pragma once
#include "core/JSModuleObject.h"

JSValue nativeUnrealBloomPassModule();
JSValue nativeUnrealBloomPassBinding(const std::string& name);
JSValue nativeUnrealBloomPassConstructor();

inline constexpr JSModuleObject UnrealBloomPassModule{nativeUnrealBloomPassModule};
