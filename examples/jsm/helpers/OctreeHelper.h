#pragma once

#include "helpers/HelperUtils.h"
#include "math/Octree.h"
#include "objects/LineSegments.h"

#include <memory>

// Native port of examples/jsm/helpers/OctreeHelper.js from the pinned three.js revision.
// The helper draws the bounding boxes of every populated Octree leaf as line segments.
class OctreeHelper : public LineSegments {
  public:
    std::shared_ptr<Octree> octree;
    JSValue color;

    explicit OctreeHelper(std::shared_ptr<Octree> octree, HelperColor color = 0xffff00);

    // Rebuilds the position attribute from the current Octree subdivision.
    void update();

    std::shared_ptr<Object3D> clone(bool recursive = true) const override;
    void dispose() override;
};
