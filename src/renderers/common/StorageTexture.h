#pragma once

#include "core/JSValue.h"

#include <string>

JSValue nativeStorageTextureConstructor();
JSValue nativeStorageTextureModule();
JSValue nativeStorageTextureBinding(const std::string& name);

class StorageTexture {
  public:
    explicit StorageTexture(const JSValue& width = {}, const JSValue& height = {})
        : object_(constructor().construct({width, height})) {}

    static JSValue constructor() { return nativeStorageTextureConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

    void setSize(const JSValue& width, const JSValue& height) {
        object_.get("setSize").call(object_, {width, height});
    }

  private:
    JSValue object_;
};
