#pragma once

#include "core/JSModuleObject.h"

JSValue nativePointerLockControlsModule();
JSValue nativePointerLockControlsBinding(const std::string& name);
JSValue nativePointerLockControlsConstructor();
inline constexpr JSModuleObject PointerLockControlsModule{nativePointerLockControlsModule};
