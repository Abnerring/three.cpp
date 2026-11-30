#pragma once
#include "core/JSValue.h"
#include <string>

JSValue nativeIndirectStorageBufferAttributeConstructor();
JSValue nativeIndirectStorageBufferAttributeModule();
JSValue nativeIndirectStorageBufferAttributeBinding(const std::string& name);

class IndirectStorageBufferAttribute {
  public:
    explicit IndirectStorageBufferAttribute(const JSValue& count = {}, const JSValue& itemSize = {})
        : object_(constructor().construct({count, itemSize})) {}
    static JSValue constructor() { return nativeIndirectStorageBufferAttributeConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

  private:
    JSValue object_;
};
