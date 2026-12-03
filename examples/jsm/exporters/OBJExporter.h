#pragma once

#include "core/Object3D.h"

#include <string>

// Writes geometry from meshes, lines and point clouds in scene traversal order.
class OBJExporter {
  public:
    std::string parse(const Object3D& object) const;
};
