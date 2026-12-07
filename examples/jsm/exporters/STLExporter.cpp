#include "exporters/STLExporter.h"

#include "core/BufferGeometry.h"
#include "core/JSValue.h"
#include "core/TypedArray.h"
#include "math/Vector3.h"
#include "objects/Mesh.h"
#include "objects/SkinnedMesh.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <vector>

namespace {
std::string components(const Vector3& vector) {
    return JSValue(vector.x).toString() + " " + JSValue(vector.y).toString() + " " +
           JSValue(vector.z).toString();
}

std::uint32_t triangleCountBits(double count) {
    if (!std::isfinite(count)) return 0;
    constexpr double modulus = 4294967296.0;
    const double reduced = std::fmod(std::trunc(count), modulus);
    return static_cast<std::uint32_t>(reduced < 0 ? reduced + modulus : reduced);
}

std::uint32_t float32Bits(double value) {
    // DataView rounds to float32, including values between the largest finite float and infinity.
    constexpr double max = std::numeric_limits<float>::max();
    constexpr double overflow = 0x1.ffffffp127;
    constexpr float infinity = std::numeric_limits<float>::infinity();
    if (value > max) return std::bit_cast<std::uint32_t>(value >= overflow ? infinity : float(max));
    if (value < -max) return std::bit_cast<std::uint32_t>(value <= -overflow ? -infinity : -float(max));
    return std::bit_cast<std::uint32_t>(static_cast<float>(value));
}
}  // namespace

std::string STLExporter::parse(const Object3D& scene, bool binary) const {
    struct Entry {
        const Mesh* mesh;
        std::shared_ptr<BufferGeometry> geometry;
    };
    std::vector<Entry> meshes;
    double triangles = 0;
    const_cast<Object3D&>(scene).traverse([&](Object3D& object) {
        if (!object.isMesh) return;
        const auto* mesh = dynamic_cast<const Mesh*>(&object);
        if (!mesh) throw JSTypeError("Cannot read properties of undefined (reading 'index')");
        const auto geometry = mesh->geometry;
        if (!geometry) throw JSTypeError("Cannot read properties of null (reading 'index')");
        const auto index = geometry->getIndex();
        const auto position = geometry->getAttribute("position");
        if (!index && !position) throw JSTypeError("Cannot read properties of undefined (reading 'count')");
        triangles += (index ? index->getCount() : position->getCount()) / 3;
        meshes.push_back({mesh, geometry});
    });

    std::string output;
    std::size_t offset = 80;
    const auto writeLittleEndian = [&](std::uint32_t bits, unsigned width) {
        if (offset > output.size() || width > output.size() - offset) {
            throw JSRangeError("Offset is outside the bounds of the DataView");
        }
        for (unsigned i = 0; i < width; ++i) {
            output[offset++] = static_cast<char>((bits >> (i * 8)) & 0xff);
        }
    };
    const auto writeVector = [&](const Vector3& vector) {
        for (const double value : {vector.x, vector.y, vector.z}) {
            writeLittleEndian(float32Bits(value), 4);
        }
    };
    if (binary) {
        // Keep fractional counts until allocation. Writing a partial final facet can run past the buffer.
        const double byteLength = triangles * 2 + triangles * 3 * 4 * 4 + 80 + 4;
        const auto size = TypedArray_detail::toIndex(byteLength);
        try {
            output.resize(size);
        } catch (const std::length_error&) {
            throw JSRangeError("Array buffer allocation failed");
        } catch (const std::bad_alloc&) {
            throw JSRangeError("Array buffer allocation failed");
        }
        writeLittleEndian(triangleCountBits(triangles), 4);
    } else {
        output = "solid exported\n";
    }

    std::array<Vector3, 3> vertices;
    Vector3 cb, ab, normal;
    for (const auto& [mesh, geometry] : meshes) {
        const auto index = geometry->getIndex();
        const auto position = geometry->getAttribute("position");
        if (!index && !position) throw JSTypeError("Cannot read properties of undefined (reading 'count')");
        for (double i = 0; i < (index ? index->getCount() : position->getCount()); i += 3) {
            std::array<double, 3> indices{i, i + 1, i + 2};
            if (index) {
                for (double& vertexIndex : indices) vertexIndex = index->getX(vertexIndex);
            }
            if (!position) throw JSTypeError("Cannot read properties of undefined (reading 'getX')");
            for (std::size_t j = 0; j < vertices.size(); ++j) {
                vertices[j].fromBufferAttribute(*position, indices[j]);
            }
            if (mesh->isSkinnedMesh) {
                const auto* skin = dynamic_cast<const SkinnedMesh*>(mesh);
                if (!skin) throw JSTypeError("object.applyBoneTransform is not a function");
                for (std::size_t j = 0; j < vertices.size(); ++j) {
                    skin->applyBoneTransform(indices[j], vertices[j]);
                }
            }
            for (auto& vertex : vertices) vertex.applyMatrix4(mesh->matrixWorld);
            cb.subVectors(vertices[2], vertices[1]);
            ab.subVectors(vertices[0], vertices[1]);
            cb.cross(ab).normalize();
            normal.copy(cb).normalize();
            if (binary) {
                writeVector(normal);
                for (const auto& vertex : vertices) writeVector(vertex);
                writeLittleEndian(0, 2);
            } else {
                output += "\tfacet normal " + components(normal) + "\n\t\touter loop\n";
                for (const auto& vertex : vertices) {
                    output += "\t\t\tvertex " + components(vertex) + "\n";
                }
                output += "\t\tendloop\n\tendfacet\n";
            }
        }
    }
    if (!binary) output += "endsolid exported\n";
    return output;
}
