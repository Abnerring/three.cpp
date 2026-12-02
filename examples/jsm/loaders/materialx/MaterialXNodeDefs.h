#pragma once

#include "core/JSValue.h"

namespace MaterialXNodeDefs {
// Known categories share the same array across calls, as in three.js.
JSValue getNodeDefNames(const JSValue& category);
// A MaterialX document node exposes getAttribute(), children and materialX.getDocumentNodeDefs().
JSValue resolveNodeDef(const JSValue& node);
}
