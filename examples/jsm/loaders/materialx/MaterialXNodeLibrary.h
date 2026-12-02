#pragma once
#include "core/JSModuleObject.h"

namespace MaterialXNodeLibrary {
// Mutable MaterialX category entries: {name, nodeFunc, params, usesNode}.
JSValue library();
inline constexpr JSModuleObject MtlXLibrary{library};
}
