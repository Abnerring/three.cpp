#pragma once

#include "core/JSModuleObject.h"

// Native port of examples/jsm/capabilities/WebGPU.js from the pinned three.js
// revision. Availability is determined from the supplied native host bindings.
JSValue nativeWebGPUModule();
JSValue nativeWebGPUBinding(const std::string& name);
JSValue nativeWebGPUConstructor();

inline constexpr JSModuleObject WebGPUModule{nativeWebGPUModule};
