#pragma once

#include "core/JSModuleObject.h"

// Native port of examples/jsm/capabilities/WebGL.js from the pinned three.js
// revision. Browser capability checks use the host bindings when an application
// supplies them; a native process without a browser host reports unavailable.
JSValue nativeWebGLModule();
JSValue nativeWebGLBinding(const std::string& name);
JSValue nativeWebGLConstructor();

inline constexpr JSModuleObject WebGLModule{nativeWebGLModule};
