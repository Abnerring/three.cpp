#include "helpers/OctreeHelper.h"

#include "core/BufferAttribute.h"
#include "core/BufferGeometry.h"

#include <vector>

namespace {

void appendBox(std::vector<double>& vertices, const Box3& box) {
    const auto& min = box.min;
    const auto& max = box.max;

    vertices.insert(vertices.end(), {
        max.x, max.y, max.z, min.x, max.y, max.z,
        min.x, max.y, max.z, min.x, min.y, max.z,
        min.x, min.y, max.z, max.x, min.y, max.z,
        max.x, min.y, max.z, max.x, max.y, max.z,

        max.x, max.y, min.z, min.x, max.y, min.z,
        min.x, max.y, min.z, min.x, min.y, min.z,
        min.x, min.y, min.z, max.x, min.y, min.z,
        max.x, min.y, min.z, max.x, max.y, min.z,

        max.x, max.y, max.z, max.x, max.y, min.z,
        min.x, max.y, max.z, min.x, max.y, min.z,
        min.x, min.y, max.z, min.x, min.y, min.z,
        max.x, min.y, max.z, max.x, min.y, min.z
    });
}

void appendTree(std::vector<double>& vertices, const Octree& tree) {
    for (const auto& subTree : tree.subTrees) {
        if (!subTree || !subTree->box) continue;
        appendBox(vertices, *subTree->box);
        appendTree(vertices, *subTree);
    }
}

std::shared_ptr<BufferGeometry> emptyGeometry() {
    return std::make_shared<BufferGeometry>();
}

} // namespace

OctreeHelper::OctreeHelper(std::shared_ptr<Octree> value, HelperColor helperColor)
    : LineSegments(emptyGeometry(), Helper_detail::lineMaterial(helperColor.value)),
      octree(std::move(value)), color(std::move(helperColor.value)) {
    type = "OctreeHelper";
    update();
}

void OctreeHelper::update() {
    if (!octree) throw JSTypeError("Cannot read properties of undefined (reading 'subTrees')");

    std::vector<double> vertices;
    appendTree(vertices, *octree);

    if (geometry) geometry->dispose();
    geometry = std::make_shared<BufferGeometry>();
    geometry->setAttribute("position", std::make_shared<Float32BufferAttribute>(vertices, 3));
}

std::shared_ptr<Object3D> OctreeHelper::clone(bool) const {
    return std::make_shared<OctreeHelper>(octree, HelperColor(color));
}

void OctreeHelper::dispose() {
    if (geometry) geometry->dispose();
    if (material) material->dispose();
}
