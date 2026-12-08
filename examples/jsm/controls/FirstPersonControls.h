#pragma once

#include "core/JSModuleObject.h"

JSValue nativeFirstPersonControlsModule();
JSValue nativeFirstPersonControlsBinding(const std::string& name);
JSValue nativeFirstPersonControlsConstructor();
inline constexpr JSModuleObject FirstPersonControlsModule{nativeFirstPersonControlsModule};
