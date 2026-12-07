#pragma once

#include "core/JSModuleObject.h"

JSValue nativeMapControlsModule();
JSValue nativeMapControlsBinding(const std::string& name);
JSValue nativeMapControlsConstructor();
inline constexpr JSModuleObject MapControlsModule{nativeMapControlsModule};
