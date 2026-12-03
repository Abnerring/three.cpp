#pragma once

#include "renderers/common/Lighting.h"

JSValue nativeDynamicLightingModule();
JSValue nativeDynamicLightingBinding(const std::string& name);
JSValue nativeDynamicLightingConstructor();

class DynamicLighting : public Lighting {
  public:
    explicit DynamicLighting(const JSValue& options = JSValue::object())
        : Lighting(nativeDynamicLightingConstructor().construct({options})) {}
};
