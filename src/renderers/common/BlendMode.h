#pragma once

#include "core/JSValue.h"

JSValue nativeBlendModeConstructor();
JSValue nativeBlendModeModule();
JSValue nativeBlendModeBinding(const std::string& name);

class BlendMode {
  public:
    explicit BlendMode(const JSValue& blending = {})
        : object_(constructor().construct({blending})) {}

    static JSValue constructor() { return nativeBlendModeConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

    BlendMode& copy(const JSValue& source) {
        object_.get("copy").call(object_, {source});
        return *this;
    }

    JSValue clone() const { return object_.get("clone").call(object_); }

  private:
    JSValue object_;
};
