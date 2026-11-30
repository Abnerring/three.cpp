#pragma once

#include "core/JSValue.h"

JSValue nativeReadbackBufferConstructor();
JSValue nativeReadbackBufferModule();
JSValue nativeReadbackBufferBinding(const std::string& name);

class ReadbackBuffer {
    JSValue object_;

  public:
    explicit ReadbackBuffer(const JSValue& maxByteLength)
        : object_(constructor().construct({maxByteLength})) {}

    static JSValue constructor() { return nativeReadbackBufferConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

    void release() const { object_.get("release").call(object_); }
    void dispose() const { object_.get("dispose").call(object_); }
};
