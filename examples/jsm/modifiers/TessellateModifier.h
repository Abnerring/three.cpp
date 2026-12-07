#pragma once

#include "core/BufferGeometry.h"

class TessellateModifier {
  public:
    explicit TessellateModifier(double maxEdgeLength = 0.1, double maxIterations = 6)
        : maxEdgeLength(maxEdgeLength), maxIterations(maxIterations) {}

    double maxEdgeLength;
    double maxIterations;

    // Each pass bisects the longest oversized edge of each triangle. The result is
    // a new non-indexed geometry holding the position, normal, color, uv and uv1 channels.
    std::shared_ptr<BufferGeometry> modify(BufferGeometry& geometry) const;
    std::shared_ptr<BufferGeometry> modify(const std::shared_ptr<BufferGeometry>& geometry) const;
    JSValue modify(const JSValue& geometry) const;
};
