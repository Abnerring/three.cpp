#pragma once

#include "core/Object3D.h"

#include <string>

class STLExporter {
  public:
    // Returns the ASCII document or the bytes of the binary little endian STL.
    std::string parse(const Object3D& scene, bool binary = false) const;
};
