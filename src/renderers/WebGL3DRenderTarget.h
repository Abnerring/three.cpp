#pragma once
#include "renderers/WebGLRenderTarget.h"

JSValue nativeWebGL3DRenderTargetModule();
JSValue nativeWebGL3DRenderTargetBinding(const std::string& name);
JSValue nativeWebGL3DRenderTargetConstructor();

class WebGL3DRenderTarget : public WebGLRenderTarget {
  public:
    explicit WebGL3DRenderTarget(JSValue width = 1, JSValue height = 1, JSValue depth = 1,
                                JSValue options = JSValue::object())
        : WebGLRenderTarget(AdoptObject{}, nativeWebGL3DRenderTargetConstructor().construct({width, height, depth, options})) {}
};
