#include "core/JsonValue.h"
#include "math/Capsule.h"
#include "math/Octree.h"
#include "math/Ray.h"
#include "objects/Group.h"
#include "objects/Mesh.h"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
JsonValue number(double value) {
    if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
    return value;
}
JsonValue vector(const Vector3& v) { return JsonValue::Array{number(v.x), number(v.y), number(v.z)}; }
JsonValue box(const Box3& b) { return JsonValue::Array{vector(b.min), vector(b.max)}; }
JsonValue triangle(const Triangle& t) { return JsonValue::Array{vector(t.a), vector(t.b), vector(t.c)}; }
JsonValue collision(const std::optional<Octree::Collision>& hit) {
    if (!hit) return false;
    return JsonValue::Array{vector(hit->normal), hit->depth};
}
JsonValue collision(const std::optional<Octree::TriangleCollision>& hit) {
    if (!hit) return false;
    return JsonValue::Array{vector(hit->normal), vector(hit->point), hit->depth};
}
JsonValue rayHit(const std::optional<Octree::RayHit>& hit) {
    if (!hit) return false;
    return JsonValue::Array{hit->distance, vector(hit->position), triangle(*hit->triangle)};
}
JsonValue ids(const Octree::Triangles& list, const Octree::Triangles& originals) {
    JsonValue::Array result;
    for (const auto& item : list) {
        result.emplace_back(double(std::ranges::find(originals, item) - originals.begin()));
    }
    return result;
}
JsonValue child(const Octree& tree, const Octree::Triangles& originals) {
    JsonValue::Array subTrees;
    for (const auto& subTree : tree.subTrees) subTrees.push_back(child(*subTree, originals));
    return JsonValue::Array{box(*tree.box), ids(tree.triangles, originals), subTrees, tree.trianglesPerLeaf, tree.maxLevel};
}

JsonValue geometryCases() {
    Octree tree;
    tree.trianglesPerLeaf = 1;
    tree.maxLevel = 1;
    const auto make = [](double z) {
        return std::make_shared<Triangle>(Vector3(-2, -2, z), Vector3(2, -2, z), Vector3(0, 2, z));
    };
    const Octree::Triangles originals{make(0), make(1), make(0)};
    for (const auto& item : originals) tree.addTriangle(item);
    tree.addTriangle(originals[0]);
    tree.build();
    const Ray down(Vector3(0, 0, 3), Vector3(0, 0, -1));
    const Ray up(Vector3(0, 0, -3), Vector3(0, 0, 1));
    const Box3 volume(Vector3(-.25, -.25, -.125), Vector3(.25, .25, .5));
    const Box3 outside(Vector3(4, 4, 4), Vector3(5, 5, 5));
    const Sphere face(Vector3(0, 0, .25), .5);
    const Sphere edge(Vector3(0, -2.2, .25), .5);
    const Capsule vertical(Vector3(0, 0, .25), Vector3(0, 0, .75), .5);
    const Capsule parallel(Vector3(-.25, -2.25, .25), Vector3(.25, -2.25, .25), .5);
    const Capsule behind(Vector3(0, 0, -.25), Vector3(0, 0, -.5), .5);
    const Octree::Triangles seed{originals[1]};
    auto rays = seed;
    tree.getRayTriangles(down, rays);
    Octree::Triangles spheres, boxes, capsules;
    tree.getSphereTriangles(face, spheres);
    tree.getBoxTriangles(volume, boxes);
    tree.getCapsuleTriangles(vertical, capsules);
    const auto nearest = tree.rayIntersect(down);
    JsonValue result = JsonValue::Object{
        {"structure", child(tree, originals)}, {"bounds", box(tree.bounds)},
        {"candidates", JsonValue::Array{ids(rays, originals), ids(spheres, originals), ids(boxes, originals), ids(capsules, originals)}},
        {"rays", JsonValue::Array{rayHit(nearest), ids(nearest ? Octree::Triangles{nearest->triangle} : Octree::Triangles{}, originals),
            rayHit(tree.rayIntersect(up))}},
        {"triangleHits", JsonValue::Array{
            collision(tree.triangleBoxIntersect(volume, *originals[0])), collision(tree.triangleBoxIntersect(outside, *originals[0])),
            collision(tree.triangleSphereIntersect(face, *originals[0])), collision(tree.triangleSphereIntersect(edge, *originals[0])),
            collision(tree.triangleCapsuleIntersect(vertical, *originals[0])),
            collision(tree.triangleCapsuleIntersect(parallel, *originals[0])),
            collision(tree.triangleCapsuleIntersect(behind, *originals[0]))}},
        {"collisions", JsonValue::Array{collision(tree.boxIntersect(volume)), collision(tree.boxIntersect(outside)),
            collision(tree.sphereIntersect(face)), collision(tree.capsuleIntersect(vertical))}},
    };
    tree.clear();
    result["clear"] = JsonValue::Array{!tree.box, tree.bounds.isEmpty(), tree.subTrees.empty(), tree.triangles.empty(),
                                      tree.split(0) == nullptr, rayHit(tree.rayIntersect(down))};
    return result;
}

JsonValue graphCases() {
    const auto root = std::make_shared<Group>();
    const auto sub = std::make_shared<Group>();
    root->position.set(0, 0, 3);
    sub->position.set(0, 0, 2);
    root->add(sub);
    const auto make = [&](double x, bool indexed, int layer) {
        auto geometry = std::make_shared<BufferGeometry>();
        geometry->setAttribute("position", std::make_shared<Float32BufferAttribute>(
            std::vector<float>{-1, -1, 0, 1, -1, 0, 0, 1, 0}, 3));
        if (indexed) geometry->setIndex(std::vector<std::uint32_t>{0, 2, 1});
        auto mesh = std::make_shared<Mesh>(geometry);
        mesh->position.set(x, 0, 0);
        mesh->layers.set(layer);
        sub->add(mesh);
    };
    make(0, true, 0);
    make(4, false, 0);
    make(8, false, 1);
    Octree tree;
    tree.fromGraphNode(*sub);
    const Ray up(Vector3(0, 0, 0), Vector3(0, 0, 1));
    const Ray down(Vector3(4, 0, 10), Vector3(0, 0, -1));
    const Ray excluded(Vector3(8, 0, 10), Vector3(0, 0, -1));
    JsonValue::Array result{box(tree.bounds), rayHit(tree.rayIntersect(up)), rayHit(tree.rayIntersect(down)),
                            rayHit(tree.rayIntersect(excluded))};
    tree.clear().layers.set(1);
    tree.fromGraphNode(*sub);
    result.insert(result.end(), {box(tree.bounds), rayHit(tree.rayIntersect(down)), rayHit(tree.rayIntersect(excluded))});
    return result;
}
} // namespace

int main() {
    const JsonValue result = JsonValue::Object{{"geometry", geometryCases()}, {"graph", graphCases()}};
    std::cout << result.dump() << '\n';
}
