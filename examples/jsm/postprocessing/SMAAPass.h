#pragma once
#include "core/JSModuleObject.h"

JSValue nativeSMAAPassModule();
JSValue nativeSMAAPassBinding(const std::string& name);
JSValue nativeSMAAPassConstructor();

inline constexpr JSModuleObject SMAAPassModule{nativeSMAAPassModule};
