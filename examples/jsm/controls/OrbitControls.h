#pragma once

#include "core/JSModuleObject.h"

JSValue nativeOrbitControlsModule();
JSValue nativeOrbitControlsBinding(const std::string& name);
JSValue nativeOrbitControlsConstructor();
inline constexpr JSModuleObject OrbitControlsModule{nativeOrbitControlsModule};
