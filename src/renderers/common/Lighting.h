#pragma once

#include "core/JSValue.h"

JSValue nativeLightingModule();
JSValue nativeLightingBinding(const std::string& name);
JSValue nativeLightingConstructor();

class Lighting {
  public:
    Lighting() : Lighting(nativeLightingConstructor().construct()) {}
    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }
    JSValue createNode(const JSValue& lights = JSValue::array()) const {
        return object_.get("createNode").call(object_, {lights});
    }
    JSValue getNode(const JSValue& scene) const { return object_.get("getNode").call(object_, {scene}); }
    void beginRender(const JSValue& scene) const { object_.get("beginRender").call(object_, {scene}); }
    void finishRender(const JSValue& scene) const { object_.get("finishRender").call(object_, {scene}); }

  protected:
    explicit Lighting(const JSValue& object) : object_(object) {}

  private:
    JSValue object_;
};
