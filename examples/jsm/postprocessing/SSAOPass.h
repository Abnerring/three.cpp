#pragma once
#include "core/JSModuleObject.h"

JSValue nativeSSAOPassModule();
JSValue nativeSSAOPassBinding(const std::string& name);
JSValue nativeSSAOPassConstructor();

inline constexpr JSModuleObject SSAOPassModule{nativeSSAOPassModule};
