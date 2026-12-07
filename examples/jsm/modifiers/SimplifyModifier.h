#pragma once

#include "core/BufferGeometry.h"

class SimplifyModifier {
  public:
    // count is the approximate number of vertices to remove.
    std::shared_ptr<BufferGeometry> modify(const std::shared_ptr<BufferGeometry>& geometry, double count) const;
    JSValue modify(const JSValue& geometry, JSValue count = {}) const;
};

JSValue nativeSimplifyModifierConstructor();
