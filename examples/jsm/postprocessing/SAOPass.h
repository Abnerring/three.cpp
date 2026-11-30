#pragma once
#include "core/JSModuleObject.h"

JSValue nativeSAOPassModule();
JSValue nativeSAOPassBinding(const std::string& name);
JSValue nativeSAOPassConstructor();

inline constexpr JSModuleObject SAOPassModule{nativeSAOPassModule};
