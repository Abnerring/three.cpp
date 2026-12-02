#include "catch.hpp"

#include "helpers/OctreeHelper.h"
#include "math/Triangle.h"

namespace {

std::shared_ptr<Octree> singleTriangleTree() {
    auto tree = std::make_shared<Octree>();
    tree->addTriangle(std::make_shared<Triangle>(
        Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(0, 1, 0)));
    tree->build();
    return tree;
}

} // namespace

TEST_CASE("OctreeHelper draws every octree leaf box", "[octree-helper]") {
    auto tree = singleTriangleTree();
    OctreeHelper helper(tree);

    REQUIRE(helper.type == "OctreeHelper");
    REQUIRE(helper.octree == tree);
    REQUIRE(helper.color.strictEquals(0xffff00));
    REQUIRE(helper.material != nullptr);
    REQUIRE(helper.geometry != nullptr);
    REQUIRE(helper.geometry->getAttribute("position") != nullptr);
    REQUIRE(helper.geometry->getAttribute("position")->getCount() ==
            static_cast<double>(tree->subTrees.size() * 24));

    const auto positions = helper.geometry->getAttribute("position");
    REQUIRE(positions->getX(0) == Approx(tree->subTrees[0]->box->max.x));
    REQUIRE(positions->getY(0) == Approx(tree->subTrees[0]->box->max.y));
    REQUIRE(positions->getZ(0) == Approx(tree->subTrees[0]->box->max.z));
}

TEST_CASE("OctreeHelper update replaces geometry and dispose releases resources", "[octree-helper]") {
    auto tree = singleTriangleTree();
    OctreeHelper helper(tree, HelperColor(0x123456));
    const auto oldGeometry = helper.geometry;

    tree->clear();
    tree->addTriangle(std::make_shared<Triangle>(
        Vector3(-2, -2, -2), Vector3(-1, -2, -2), Vector3(-2, -1, -2)));
    tree->build();
    helper.update();

    REQUIRE(helper.geometry != oldGeometry);
    REQUIRE(helper.geometry->getAttribute("position")->getCount() ==
            static_cast<double>(tree->subTrees.size() * 24));
    REQUIRE(helper.color.strictEquals(0x123456));

    helper.dispose();
}
