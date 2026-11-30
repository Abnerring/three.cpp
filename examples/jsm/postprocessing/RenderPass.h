#pragma once

#include "core/JSModuleObject.h"

JSValue nativeRenderPassModule();
JSValue nativeRenderPassBinding(const std::string& name);
JSValue nativeRenderPassConstructor();

inline constexpr JSModuleObject RenderPassModule{nativeRenderPassModule};
