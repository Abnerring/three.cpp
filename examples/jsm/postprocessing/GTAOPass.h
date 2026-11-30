#pragma once
#include "core/JSModuleObject.h"

JSValue nativeGTAOPassModule();
JSValue nativeGTAOPassBinding(const std::string& name);
JSValue nativeGTAOPassConstructor();

inline constexpr JSModuleObject GTAOPassModule{nativeGTAOPassModule};
