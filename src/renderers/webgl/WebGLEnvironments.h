#pragma once
#include "core/JSValue.h"

// Optional constructor overrides for PMREMGenerator and WebGLCubeRenderTarget.
JSValue nativeWebGLEnvironmentsConstructor(JSValue dependencies = {});
class WebGLEnvironments {
    JSValue object_;
  public:
    explicit WebGLEnvironments(JSValue renderer = {}, JSValue dependencies = {});
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }
};
