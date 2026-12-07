#include "exporters/STLExporter.h"

#include "core/BufferAttribute.h"
#include "core/BufferGeometry.h"
#include "core/JSValue.h"
#include "geometries/BoxGeometry.h"
#include "objects/Mesh.h"
#include "objects/SkinnedMesh.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {
JSValue bytesOf(const std::string& data) {
    auto bytes = JSValue::array();
    for (std::size_t i = 0; i < data.size(); ++i) {
        bytes.set(i, static_cast<unsigned char>(data[i]));
    }
    return bytes;
}
}

int main() {
    try {
        auto geometry = std::make_shared<BoxGeometry>();
        auto mesh = std::make_shared<Mesh>(geometry);
        mesh->matrixWorld.makeTranslation(1, 2, 3);
        Object3D scene;
        scene.add(mesh);

        STLExporter exporter;
        const std::string ascii = exporter.parse(scene);
        const std::string binary = exporter.parse(scene, true);
        auto output = JSValue::object(nullptr);
        output.set("ascii", ascii);
        output.set("lineCount", std::count(ascii.begin(), ascii.end(), '\n'));
        output.set("binaryBytes", bytesOf(binary));
        output.set("binarySize", binary.size());
        output.set("startsWithSolid", ascii.starts_with("solid exported\n"));
        output.set("endsWithEndsolid", ascii.ends_with("endsolid exported\n"));

        const auto snapshot = [&](const Object3D& subject, const std::string& key) {
            for (const bool binaryMode : {false, true}) {
                const auto field = key + (binaryMode ? "Binary" : "Ascii");
                try {
                    const auto data = exporter.parse(subject, binaryMode);
                    output.set(field, binaryMode ? bytesOf(data) : JSValue(data));
                } catch (const JSTypeError&) {
                    output.set(field, "TypeError");
                } catch (const JSRangeError&) {
                    output.set(field, "RangeError");
                }
            }
        };

        auto triangle = std::make_shared<BufferGeometry>();
        triangle->setAttribute("position", std::make_shared<Float32BufferAttribute>(
            std::vector<float>{0, 0, 0, 1, 0, 0, 0, 1, 0}, 3));
        triangle->setAttribute("skinIndex", std::make_shared<Uint16BufferAttribute>(
            std::vector<std::uint16_t>{0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0}, 4));
        triangle->setAttribute("skinWeight", std::make_shared<Float32BufferAttribute>(
            std::vector<float>{1, 0, 0, 0, 1, 0, 0, 0, .5f, .5f, 0, 0}, 4));
        auto skin = std::make_shared<SkinnedMesh>(triangle);
        auto first = std::make_shared<Bone>();
        auto second = std::make_shared<Bone>();
        skin->add(first, second);
        skin->bind(std::make_shared<Skeleton>(Skeleton::Bones{first, second}));
        skin->position.set(3, 1, -2);
        first->position.set(0, 0, 1);
        second->position.set(0, 2, 0);
        skin->updateMatrixWorld(true);
        snapshot(*skin, "weighted");
        triangle->setIndex(std::vector<std::uint32_t>{2, 1, 0});
        snapshot(*skin, "indexedWeighted");

        auto missing = std::make_shared<BufferGeometry>();
        snapshot(Mesh(nullptr), "missingGeometry");
        snapshot(Mesh(missing), "missingPosition");
        missing->setIndex(std::vector<std::uint32_t>{});
        snapshot(Mesh(missing), "emptyIndex");
        missing->setIndex(std::vector<std::uint32_t>{0, 1, 2});
        snapshot(Mesh(missing), "indexedMissingPosition");

        auto incomplete = std::make_shared<BufferGeometry>();
        incomplete->setAttribute("position", std::make_shared<Float32BufferAttribute>(
            std::vector<float>{0, 0, 0, 1, 0, 0}, 3));
        snapshot(Mesh(incomplete), "incomplete");
        triangle->setIndex(std::vector<std::uint32_t>{0, 1});
        snapshot(Mesh(triangle), "indexedIncomplete");

        auto large = std::make_shared<BufferGeometry>();
        const double largestFloat = std::numeric_limits<float>::max();
        large->setAttribute("position", std::make_shared<Float64BufferAttribute>(
            std::vector<double>{0, 0, 0, largestFloat + 0x1p102, 0, 0, -largestFloat * 2, 1, 0}, 3));
        snapshot(Mesh(large), "float32Overflow");

        std::cout << output.toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "exception: " << error.what() << '\n';
        return 1;
    }
}
