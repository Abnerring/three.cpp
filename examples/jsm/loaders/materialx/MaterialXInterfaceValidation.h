#pragma once

#include "core/JSValue.h"

namespace MaterialXInterfaceValidation {
// Returns validateMaterialXInterfaces(rootNode, log). Document nodes supply
// children, nodeDef, getAttribute() and materialX.getMaterialXNode(path).
// The validator reports diagnostics through log.add(code, message, nodeName).
JSValue createStrictInterfaceValidator();

// Use a live MaterialX node library when a host registers custom categories.
JSValue createStrictInterfaceValidator(const JSValue& nodeLibrary);
}
