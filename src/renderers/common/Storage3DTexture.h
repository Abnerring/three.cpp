#pragma once

#include "core/JSValue.h"

#include <string>

JSValue nativeStorage3DTextureConstructor();
JSValue nativeStorage3DTextureModule();
JSValue nativeStorage3DTextureBinding(const std::string& name);

class Storage3DTexture {
  public:
    explicit Storage3DTexture(const JSValue& width = {}, const JSValue& height = {}, const JSValue& depth = {})
        : object_(constructor().construct({width, height, depth})) {}

    static JSValue constructor() { return nativeStorage3DTextureConstructor(); }
    static JSValue prototype() { return constructor().get("prototype"); }
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }

    Storage3DTexture& copy(const JSValue& source) {
        object_.get("copy").call(object_, {source});
        return *this;
    }

    void setSize(const JSValue& width, const JSValue& height, const JSValue& depth) {
        object_.get("setSize").call(object_, {width, height, depth});
    }

  private:
    JSValue object_;
};
