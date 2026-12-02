#pragma once
#include "core/JSValue.h"

namespace MaterialXSurfaceMappings {
// The module exposes the mapping object, registry Map, input Sets, and JS callables.
JSValue module();
JSValue getSurfaceMapper(const JSValue& category);
JSValue getSupportedSurfaceCategories();
JSValue applyStandardSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                             const JSValue& nodeName, const JSValue& authored);
JSValue applyGltfPbrSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                            const JSValue& nodeName, const JSValue& authored);
JSValue applyOpenPbrSurface(JSValue material, const JSValue& inputs, const JSValue& log,
                            const JSValue& nodeName, const JSValue& authored);
JSValue applyDisplacement(JSValue material, const JSValue& inputs, const JSValue& log,
                          const JSValue& nodeName, const JSValue& authored,
                          const JSValue& inputTypes = {});
} // namespace MaterialXSurfaceMappings
