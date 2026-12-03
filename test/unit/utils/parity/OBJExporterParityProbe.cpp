#include "exporters/OBJExporter.h"

#include "core/JSValue.h"
#include "geometries/BoxGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "math/Matrix4.h"
#include "objects/Mesh.h"
#include "objects/LineLoop.h"
#include "objects/LineSegments.h"
#include "objects/Points.h"

#include <iostream>
#include <memory>

int main() {
    try {
        auto geometry = std::make_shared<BoxGeometry>();
        auto material = std::make_shared<MeshBasicMaterial>();
        material->name = "mat";
        auto mesh = std::make_shared<Mesh>(geometry, material);
        mesh->name = "box";
        mesh->matrixWorld.makeTranslation(1, 2, 3);
        Object3D scene;
        scene.add(mesh);

        const std::string obj = OBJExporter().parse(scene);
        auto output = JSValue::object(nullptr);
        output.set("obj", JSValue(obj));
        output.set("lineCount", JSValue(static_cast<double>(std::count(obj.begin(), obj.end(), '\n'))));
        auto primitives = std::make_shared<BufferGeometry>();
        primitives->setAttribute("position", std::make_shared<Float32BufferAttribute>(
            std::vector<float>{0,0,0, 1,0,0, 0,1,0}, 3));
        primitives->setIndex(std::vector<std::uint32_t>{2,0,1});
        auto line = std::make_shared<Line>(primitives);
        line->name = "line";
        line->matrixWorld.makeTranslation(2,4,8);
        auto segments = std::make_shared<LineSegments>(primitives);
        segments->name = "odd segments";
        auto loop = std::make_shared<LineLoop>(primitives);
        loop->name = "loop";
        auto points = std::make_shared<Points>(primitives);
        points->name = "colors";
        points->matrixWorld.makeScale(2,3,1);
        primitives->setAttribute("color", std::make_shared<Uint8BufferAttribute>(
            std::vector<std::uint8_t>{0,1,2, 5,64,128, 255,17,32}, 3, true));
        Object3D mixed;
        mixed.add(line, segments, loop, points);
        mixed.add(mesh);
        output.set("mixed", OBJExporter().parse(mixed));
        const auto enabled = ColorManagement::enabled;
        ColorManagement::enabled = false;
        output.set("disabledColors", OBJExporter().parse(*points));
        ColorManagement::enabled = enabled;
        auto missing = std::make_shared<BufferGeometry>();
        auto empty = std::make_shared<BufferGeometry>();
        empty->setAttribute("position", std::make_shared<Float32BufferAttribute>(std::vector<float>{}, 3));
        Object3D sparse;
        sparse.add(std::make_shared<Points>(empty), std::make_shared<Points>(missing),
                   std::make_shared<Line>(empty), std::make_shared<LineLoop>(missing));
        output.set("sparse", OBJExporter().parse(sparse));
        auto one = std::make_shared<BufferGeometry>();
        one->setAttribute("position", std::make_shared<Float32BufferAttribute>(std::vector<float>{2,3,4}, 3));
        output.set("plainPoint", OBJExporter().parse(Points(one)));
        const auto tryParse = [&](const Object3D& subject) -> std::string {
            try { return OBJExporter().parse(subject); }
            catch (const JSTypeError&) { return "TypeError"; }
        };
        output.set("missingLine", tryParse(Line(missing)));
        output.set("missingSegments", tryParse(LineSegments(missing)));
        output.set("missingMesh", tryParse(Mesh(missing)));
        std::cout << output.toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "exception: " << error.what() << '\n';
        return 1;
    }
}
