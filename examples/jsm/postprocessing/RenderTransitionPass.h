#pragma once
#include "core/JSModuleObject.h"

JSValue nativeRenderTransitionPassModule();
JSValue nativeRenderTransitionPassBinding(const std::string& name);
JSValue nativeRenderTransitionPassConstructor();

inline constexpr JSModuleObject RenderTransitionPassModule{nativeRenderTransitionPassModule};
