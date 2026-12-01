#include "math/Octree.h"
#include "math/Capsule.h"
#include "math/Line3.h"
#include "math/Plane.h"
#include "math/Ray.h"
#include "math/Sphere.h"
#include "objects/Mesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace {
double minCoordinate(std::initializer_list<double> values) {
    const auto nan = std::ranges::find_if(values, [](double value) { return std::isnan(value); });
    if (nan != values.end()) return *nan;
    return *std::min_element(values.begin(), values.end(), [](double a, double b) {
        return a < b || (a == 0 && b == 0 && std::signbit(a) && !std::signbit(b));
    });
}

double maxCoordinate(std::initializer_list<double> values) {
    const auto nan = std::ranges::find_if(values, [](double value) { return std::isnan(value); });
    if (nan != values.end()) return *nan;
    return *std::max_element(values.begin(), values.end(), [](double a, double b) {
        return a < b || (a == 0 && b == 0 && std::signbit(a) && !std::signbit(b));
    });
}

void lineToLineClosestPoints(const Line3& first, const Line3& second, Vector3& point1, Vector3& point2) {
    const auto r = first.end.clone().sub(first.start);
    const auto s = second.end.clone().sub(second.start);
    const auto w = second.start.clone().sub(first.start);
    const auto a = r.dot(s), b = r.dot(r), c = s.dot(s), d = s.dot(w), e = r.dot(w);
    const auto divisor = b * c - a * a;
    double t1, t2;
    if (std::abs(divisor) < 1e-10) {
        const auto d1 = -d / c, d2 = (a - d) / c;
        if (std::abs(d1 - 0.5) < std::abs(d2 - 0.5)) {
            t1 = 0;
            t2 = d1;
        } else {
            t1 = 1;
            t2 = d2;
        }
    } else {
        t1 = (d * a + e * c) / divisor;
        t2 = (t1 * a - d) / c;
    }
    point1.copy(r).multiplyScalar(std::clamp(t1, 0.0, 1.0)).add(first.start);
    point2.copy(s).multiplyScalar(std::clamp(t2, 0.0, 1.0)).add(second.start);
}

auto edges(const Triangle& triangle) {
    return std::array{Line3(triangle.a, triangle.b), Line3(triangle.b, triangle.c), Line3(triangle.c, triangle.a)};
}

template<typename Shape>
void getTriangles(const Octree& tree, const Shape& shape, Octree::Triangles& result) {
    for (const auto& subTree : tree.subTrees) {
        if (!shape.intersectsBox(*subTree->box)) continue;
        if (subTree->triangles.empty()) {
            getTriangles(*subTree, shape, result);
        } else {
            for (const auto& triangle : subTree->triangles) {
                if (std::ranges::find(result, triangle) == result.end()) result.push_back(triangle);
            }
        }
    }
}

Octree::Collision collisionFromOffset(Vector3 offset) {
    const auto depth = offset.length();
    return {offset.normalize(), depth};
}
} // namespace

Octree::Octree(std::shared_ptr<Box3> initialBox) : box(std::move(initialBox)) {}

Octree& Octree::addTriangle(std::shared_ptr<Triangle> triangle) {
    if (!triangle) throw std::invalid_argument("Octree requires a triangle");
    const auto& [a, b, c] = std::tie(triangle->a, triangle->b, triangle->c);
    bounds.min.set(minCoordinate({bounds.min.x, a.x, b.x, c.x}),
                   minCoordinate({bounds.min.y, a.y, b.y, c.y}),
                   minCoordinate({bounds.min.z, a.z, b.z, c.z}));
    bounds.max.set(maxCoordinate({bounds.max.x, a.x, b.x, c.x}),
                   maxCoordinate({bounds.max.y, a.y, b.y, c.y}),
                   maxCoordinate({bounds.max.z, a.z, b.z, c.z}));
    triangles.push_back(std::move(triangle));
    return *this;
}

Octree& Octree::calcBox() {
    box = std::make_shared<Box3>(bounds.clone());
    box->min.sub(Vector3(0.01, 0.01, 0.01));
    return *this;
}

Octree* Octree::split(double level) {
    if (!box) return nullptr;
    const auto halfSize = box->max.clone().sub(box->min).multiplyScalar(0.5);
    std::vector<std::shared_ptr<Octree>> children;
    children.reserve(8);
    for (int x = 0; x < 2; ++x) {
        for (int y = 0; y < 2; ++y) {
            for (int z = 0; z < 2; ++z) {
                const auto min = box->min.clone().add(Vector3(x, y, z).multiply(halfSize));
                auto child = std::make_shared<Octree>(std::make_shared<Box3>(min, min.clone().add(halfSize)));
                child->trianglesPerLeaf = trianglesPerLeaf;
                child->maxLevel = maxLevel;
                children.push_back(std::move(child));
            }
        }
    }
    while (!triangles.empty()) {
        auto triangle = std::move(triangles.back());
        triangles.pop_back();
        for (auto& child : children) {
            if (child->box->intersectsTriangle(*triangle)) child->triangles.push_back(triangle);
        }
    }
    for (auto& child : children) {
        const auto count = child->triangles.size();
        if (static_cast<double>(count) > trianglesPerLeaf && level < maxLevel) child->split(level + 1);
        if (count != 0) subTrees.push_back(std::move(child));
    }
    return this;
}

Octree& Octree::build() {
    calcBox();
    split(0);
    return *this;
}

void Octree::getRayTriangles(const Ray& ray, Triangles& result) const { getTriangles(*this, ray, result); }
void Octree::getSphereTriangles(const Sphere& sphere, Triangles& result) const { getTriangles(*this, sphere, result); }
void Octree::getBoxTriangles(const Box3& query, Triangles& result) const { getTriangles(*this, query, result); }
void Octree::getCapsuleTriangles(const Capsule& capsule, Triangles& result) const { getTriangles(*this, capsule, result); }

std::optional<Octree::TriangleCollision> Octree::triangleCapsuleIntersect(const Capsule& capsule, const Triangle& triangle) const {
    Plane plane;
    triangle.getPlane(plane);
    const auto d1 = plane.distanceToPoint(capsule.start) - capsule.radius;
    const auto d2 = plane.distanceToPoint(capsule.end) - capsule.radius;
    if ((d1 > 0 && d2 > 0) || (d1 < -capsule.radius && d2 < -capsule.radius)) return {};

    const auto delta = std::abs(d1 / (std::abs(d1) + std::abs(d2)));
    const auto point = capsule.start.clone().lerp(capsule.end, delta);
    if (triangle.containsPoint(point)) return TriangleCollision{plane.normal, point, std::abs(minCoordinate({d1, d2}))};

    const auto radiusSquared = capsule.radius * capsule.radius;
    const Line3 line(capsule.start, capsule.end);
    for (const auto& edge : edges(triangle)) {
        Vector3 point1, point2;
        lineToLineClosestPoints(line, edge, point1, point2);
        if (point1.distanceToSquared(point2) < radiusSquared) {
            return TriangleCollision{point1.clone().sub(point2).normalize(), point2, capsule.radius - point1.distanceTo(point2)};
        }
    }
    return {};
}

std::optional<Octree::TriangleCollision> Octree::triangleBoxIntersect(const Box3& query, const Triangle& triangle) const {
    const auto& [a, b, c] = std::tie(triangle.a, triangle.b, triangle.c);
    if (maxCoordinate({a.x, b.x, c.x}) < query.min.x || minCoordinate({a.x, b.x, c.x}) > query.max.x ||
        maxCoordinate({a.y, b.y, c.y}) < query.min.y || minCoordinate({a.y, b.y, c.y}) > query.max.y ||
        maxCoordinate({a.z, b.z, c.z}) < query.min.z || minCoordinate({a.z, b.z, c.z}) > query.max.z) return {};
    if (!query.intersectsTriangle(triangle)) return {};

    Plane plane;
    triangle.getPlane(plane);
    Vector3 corner(plane.normal.x > 0 ? query.min.x : query.max.x,
                   plane.normal.y > 0 ? query.min.y : query.max.y,
                   plane.normal.z > 0 ? query.min.z : query.max.z);
    const auto distance = plane.distanceToPoint(corner);
    corner.addScaledVector(plane.normal, distance);
    return TriangleCollision{plane.normal, corner, -distance};
}

std::optional<Octree::TriangleCollision> Octree::triangleSphereIntersect(const Sphere& sphere, const Triangle& triangle) const {
    Plane plane;
    triangle.getPlane(plane);
    if (!sphere.intersectsPlane(plane)) return {};
    const auto depth = std::abs(plane.distanceToSphere(sphere));
    const auto radiusSquared = sphere.radius * sphere.radius - depth * depth;
    Vector3 planePoint;
    plane.projectPoint(sphere.center, planePoint);
    if (triangle.containsPoint(sphere.center)) return TriangleCollision{plane.normal, planePoint, depth};
    for (const auto& edge : edges(triangle)) {
        Vector3 edgePoint;
        edge.closestPointToPoint(planePoint, true, edgePoint);
        const auto distanceSquared = edgePoint.distanceToSquared(sphere.center);
        if (distanceSquared < radiusSquared) {
            return TriangleCollision{sphere.center.clone().sub(edgePoint).normalize(), edgePoint,
                                     sphere.radius - std::sqrt(distanceSquared)};
        }
    }
    return {};
}

std::optional<Octree::Collision> Octree::boxIntersect(const Box3& query) const {
    auto collider = query.clone();
    Triangles candidates;
    getBoxTriangles(query, candidates);
    bool hit = false;
    for (const auto& triangle : candidates) {
        if (auto result = triangleBoxIntersect(collider, *triangle)) {
            hit = true;
            collider.translate(result->normal.multiplyScalar(result->depth));
        }
    }
    if (!hit) return {};
    Vector3 center, originalCenter;
    return collisionFromOffset(collider.getCenter(center).sub(query.getCenter(originalCenter)));
}

std::optional<Octree::Collision> Octree::sphereIntersect(const Sphere& sphere) const {
    auto collider = sphere.clone();
    Triangles candidates;
    getSphereTriangles(sphere, candidates);
    bool hit = false;
    for (const auto& triangle : candidates) {
        if (auto result = triangleSphereIntersect(collider, *triangle)) {
            hit = true;
            collider.center.add(result->normal.multiplyScalar(result->depth));
        }
    }
    if (!hit) return {};
    return collisionFromOffset(collider.center.sub(sphere.center));
}

std::optional<Octree::Collision> Octree::capsuleIntersect(const Capsule& capsule) const {
    auto collider = capsule.clone();
    Triangles candidates;
    getCapsuleTriangles(collider, candidates);
    bool hit = false;
    for (const auto& triangle : candidates) {
        if (auto result = triangleCapsuleIntersect(collider, *triangle)) {
            hit = true;
            collider.translate(result->normal.multiplyScalar(result->depth));
        }
    }
    if (!hit) return {};
    Vector3 center, originalCenter;
    return collisionFromOffset(collider.getCenter(center).sub(capsule.getCenter(originalCenter)));
}

std::optional<Octree::RayHit> Octree::rayIntersect(const Ray& ray) const {
    Triangles candidates;
    getRayTriangles(ray, candidates);
    std::optional<RayHit> hit;
    double distance = 1e100;
    for (const auto& triangle : candidates) {
        Vector3 point;
        if (ray.intersectTriangle(triangle->a, triangle->b, triangle->c, true, point)) {
            point.sub(ray.origin);
            const auto nextDistance = point.length();
            if (distance > nextDistance) {
                distance = nextDistance;
                hit = RayHit{distance, triangle, point.add(ray.origin)};
            }
        }
    }
    return hit;
}

Octree& Octree::fromGraphNode(Object3D& group) {
    group.updateWorldMatrix(true, true);
    group.traverse([&](Object3D& object) {
        if (!object.isMesh || !layers.test(object.layers)) return;
        const auto* mesh = dynamic_cast<const Mesh*>(&object);
        if (!mesh || !mesh->geometry) throw std::invalid_argument("Octree requires mesh geometry");
        const bool temporary = bool(mesh->geometry->getIndex());
        const auto geometry = temporary ? mesh->geometry->toNonIndexed() : mesh->geometry;
        const auto position = geometry->getAttribute("position");
        if (!position) throw std::invalid_argument("Octree mesh geometry requires a position attribute");
        for (double i = 0, count = position->getCount(); i < count; i += 3) {
            Vector3 a, b, c;
            a.fromBufferAttribute(*position, i).applyMatrix4(object.matrixWorld);
            b.fromBufferAttribute(*position, i + 1).applyMatrix4(object.matrixWorld);
            c.fromBufferAttribute(*position, i + 2).applyMatrix4(object.matrixWorld);
            addTriangle(std::make_shared<Triangle>(a, b, c));
        }
        if (temporary) geometry->dispose();
    });
    return build();
}

Octree& Octree::clear() {
    box.reset();
    bounds.makeEmpty();
    subTrees.clear();
    triangles.clear();
    return *this;
}
