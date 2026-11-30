#pragma once
#include "core/JSModuleObject.h"

JSValue nativeBokehPassModule();
JSValue nativeBokehPassBinding(const std::string& name);
JSValue nativeBokehPassConstructor();

inline constexpr JSModuleObject BokehPassModule{nativeBokehPassModule};
