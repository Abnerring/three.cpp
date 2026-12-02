#pragma once
#include "core/JSValue.h"

namespace MaterialXCompileRegistry {
JSValue createMaterialXCompileRegistry();
JSValue compileNodeFromRegistry(const JSValue& nodeX, const JSValue& out, const JSValue& compileContext);
}
