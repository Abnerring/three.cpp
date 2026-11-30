#pragma once

#include "core/JSModuleObject.h"

JSValue nativeMaskPassModule();
JSValue nativeMaskPassBinding(const std::string& name);
JSValue nativeMaskPassConstructor();
JSValue nativeClearMaskPassConstructor();

inline constexpr JSModuleObject MaskPassModule{nativeMaskPassModule};
