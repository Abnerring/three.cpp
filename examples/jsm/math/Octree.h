#pragma once

#include "core/Layers.h"
#include "math/Box3.h"
#include "math/Triangle.h"
#include <memory>
#include <optional>
#include <vector>

class Capsule;
class Object3D;
class Ray;
class Sphere;

// Spatial partition and collision queries from the pinned examples/jsm/math/Octree.js.
class Octree {
  public:
    using Triangles = std::vector<std::shared_ptr<Triangle>>;

    struct Collision {
        Vector3 normal;
        double depth;
    };
    struct TriangleCollision {
        Vector3 normal;
        Vector3 point;
        double depth;
    };
    struct RayHit {
        double distance;
        std::shared_ptr<Triangle> triangle;
        Vector3 position;
    };

    std::shared_ptr<Box3> box;
    Box3 bounds;
    Layers layers;
    double trianglesPerLeaf = 8;
    double maxLevel = 16;
    std::vector<std::shared_ptr<Octree>> subTrees;
    Triangles triangles;

    explicit Octree(std::shared_ptr<Box3> box = {});

    Octree& addTriangle(std::shared_ptr<Triangle> triangle);
    Octree& calcBox();
    Octree* split(double level);
    Octree& build();
    Octree& fromGraphNode(Object3D& group);
    Octree& clear();

    void getRayTriangles(const Ray& ray, Triangles& triangles) const;
    void getSphereTriangles(const Sphere& sphere, Triangles& triangles) const;
    void getBoxTriangles(const Box3& box, Triangles& triangles) const;
    void getCapsuleTriangles(const Capsule& capsule, Triangles& triangles) const;

    std::optional<TriangleCollision> triangleCapsuleIntersect(const Capsule& capsule, const Triangle& triangle) const;
    std::optional<TriangleCollision> triangleBoxIntersect(const Box3& box, const Triangle& triangle) const;
    std::optional<TriangleCollision> triangleSphereIntersect(const Sphere& sphere, const Triangle& triangle) const;
    std::optional<Collision> boxIntersect(const Box3& box) const;
    std::optional<Collision> sphereIntersect(const Sphere& sphere) const;
    std::optional<Collision> capsuleIntersect(const Capsule& capsule) const;
    std::optional<RayHit> rayIntersect(const Ray& ray) const;
};
