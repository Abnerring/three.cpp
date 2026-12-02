#pragma once

#include "core/JSValue.h"

namespace MaterialXHextile {

JSValue mxHextileComputeBlendWeights(const JSValue& luminanceWeights, const JSValue& tileWeights,
                                    const JSValue& falloff);

// Returns { coords, ddx, ddy, weights }. The three arrays contain one vec2 node
// per tile. Derivatives are taken before applying the tile transforms.
JSValue mxHextileCoord(const JSValue& coord, const JSValue& rotation, const JSValue& rotationRange,
                      const JSValue& scale, const JSValue& scaleRange,
                      const JSValue& offset, const JSValue& offsetRange);

} // namespace MaterialXHextile
