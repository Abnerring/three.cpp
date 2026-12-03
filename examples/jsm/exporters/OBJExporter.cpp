#include "exporters/OBJExporter.h"

#include "core/BufferGeometry.h"
#include "core/JSValue.h"
#include "core/VertexAttribute.h"
#include "math/Color.h"
#include "math/ColorManagement.h"
#include "math/Matrix3.h"
#include "math/Vector3.h"
#include "objects/Mesh.h"
#include "objects/Line.h"
#include "objects/Points.h"

#include <string>

namespace {
std::string formatNumber(double value) { return JSValue(value).toString(); }
}  // namespace

std::string OBJExporter::parse(const Object3D& object) const {
    std::string output;
    double indexVertex = 0;
    double indexVertexUvs = 0;
    double indexNormals = 0;
    Vector3 vertex;
    Vector3 normal;
    Color color;

    const auto appendVertex = [&](const VertexAttribute& positions, double i, const Matrix4& world) {
        vertex.fromBufferAttribute(positions, i).applyMatrix4(world);
        output += "v " + formatNumber(vertex.x) + " " + formatNumber(vertex.y) + " " + formatNumber(vertex.z);
    };

    const auto appendSequence = [&](const char* record, double count) {
        output += record;
        for (double j = 1; j <= count; ++j) output += formatNumber(indexVertex + j) + " ";
        output += "\n";
    };

    const auto parseMesh = [&](const Mesh& mesh) {
        double nbVertex = 0;
        double nbNormals = 0;
        double nbVertexUvs = 0;
        const auto geometry = mesh.geometry;
        if (!geometry) throw JSTypeError("Cannot read properties of null (reading 'getAttribute')");
        const auto vertices = geometry->getAttribute("position");
        const auto normals = geometry->getAttribute("normal");
        const auto uvs = geometry->getAttribute("uv");
        const auto indices = geometry->getIndex();

        output += "o " + mesh.name + "\n";
        if (mesh.material && !mesh.material->name.empty()) {
            output += "usemtl " + mesh.material->name + "\n";
        }
        if (vertices) {
            for (double i = 0, count = vertices->getCount(); i < count; ++i, ++nbVertex) {
                appendVertex(*vertices, i, mesh.matrixWorld);
                output += "\n";
            }
        }
        if (uvs) {
            for (double i = 0, count = uvs->getCount(); i < count; ++i, ++nbVertexUvs) {
                output += "vt " + formatNumber(uvs->getX(i)) + " " + formatNumber(uvs->getY(i)) + "\n";
            }
        }
        if (normals) {
            Matrix3 normalMatrixWorld;
            normalMatrixWorld.getNormalMatrix(mesh.matrixWorld);
            for (double i = 0, count = normals->getCount(); i < count; ++i, ++nbNormals) {
                normal.fromBufferAttribute(*normals, i);
                normal.applyMatrix3(normalMatrixWorld).normalize();
                output += "vn " + formatNumber(normal.x) + " " + formatNumber(normal.y) + " " +
                          formatNumber(normal.z) + "\n";
            }
        }

        const bool hasNormalsOrUvs = static_cast<bool>(normals) || static_cast<bool>(uvs);
        const auto faceComponent = [&](double indexOffset) {
            std::string face = formatNumber(indexVertex + indexOffset);
            if (hasNormalsOrUvs) {
                face += "/";
                if (uvs) face += formatNumber(indexVertexUvs + indexOffset);
                if (normals) face += "/" + formatNumber(indexNormals + indexOffset);
            }
            return face;
        };
        if (indices) {
            for (double i = 0, count = indices->getCount(); i < count; i += 3) {
                std::string face;
                for (int m = 0; m < 3; ++m) {
                    const double j = indices->getX(i + m) + 1;
                    if (m > 0) face += " ";
                    face += faceComponent(j);
                }
                output += "f " + face + "\n";
            }
        } else {
            if (!vertices) throw JSTypeError("Cannot read properties of undefined (reading 'count')");
            for (double i = 0, count = vertices->getCount(); i < count; i += 3) {
                std::string face;
                for (int m = 0; m < 3; ++m) {
                    const double j = i + m + 1;
                    if (m > 0) face += " ";
                    face += faceComponent(j);
                }
                output += "f " + face + "\n";
            }
        }
        indexVertex += nbVertex;
        indexVertexUvs += nbVertexUvs;
        indexNormals += nbNormals;
    };

    const auto parseLine = [&](const Line& line) {
        if (!line.geometry) throw JSTypeError("Cannot read properties of null (reading 'getAttribute')");
        const auto vertices = line.geometry->getAttribute("position");
        output += "o " + line.name + "\n";
        double written = 0;
        if (vertices) {
            for (const double count = vertices->getCount(); written < count; ++written) {
                appendVertex(*vertices, written, line.matrixWorld);
                output += "\n";
            }
        }
        if (line.type == "Line" || line.type == "LineSegments") {
            if (!vertices) throw JSTypeError("Cannot read properties of undefined (reading 'count')");
            const double count = vertices->getCount();
            if (line.type == "Line") {
                appendSequence("l ", count);
            } else {
                for (double j = 1; j < count; j += 2) {
                    output += "l " + formatNumber(indexVertex + j) + " " + formatNumber(indexVertex + j + 1) + "\n";
                }
            }
        }
        indexVertex += written;
    };

    const auto parsePoints = [&](const Points& points) {
        if (!points.geometry) throw JSTypeError("Cannot read properties of null (reading 'getAttribute')");
        const auto vertices = points.geometry->getAttribute("position");
        const auto colors = points.geometry->getAttribute("color");
        output += "o " + points.name + "\n";
        if (!vertices) return;
        double written = 0;
        for (const double count = vertices->getCount(); written < count; ++written) {
            appendVertex(*vertices, written, points.matrixWorld);
            if (colors) {
                color.r = colors->getX(written);
                color.g = colors->getY(written);
                color.b = colors->getZ(written);
                ColorManagement::workingToColorSpace(color, SRGBColorSpace);
                output += " " + formatNumber(color.r) + " " + formatNumber(color.g) + " " + formatNumber(color.b);
            }
            output += "\n";
        }
        appendSequence("p ", vertices->getCount());
        indexVertex += written;
    };

    const_cast<Object3D&>(object).traverse([&](Object3D& child) {
        if (child.isMesh) {
            if (const auto mesh = dynamic_cast<Mesh*>(&child)) parseMesh(*mesh);
        }
        if (child.isLine) {
            if (const auto* line = dynamic_cast<const Line*>(&child)) parseLine(*line);
        }
        if (child.isPoints) {
            if (const auto* points = dynamic_cast<const Points*>(&child)) parsePoints(*points);
        }
    });
    return output;
}
