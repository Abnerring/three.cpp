#pragma once

#include "core/JSValue.h"

#include <string>

JSValue nativeStorageArrayTextureConstructor();
JSValue nativeStorageArrayTextureModule();
JSValue nativeStorageArrayTextureBinding(const std::string& name);

class StorageArrayTexture {
  public:
    explicit StorageArrayTexture(const JSValue& width = {}, const JSValue& height = {}, const JSValue& depth = {})
        : object_(constructor().construct({width, height, depth})) {}

    static JSValue constructor() { return nativeStorageArrayTextureConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

    void setSize(const JSValue& width, const JSValue& height, const JSValue& depth) {
        object_.get("setSize").call(object_, {width, height, depth});
    }

  private:
    JSValue object_;
};
