#include "catch.hpp"

#include "core/BufferGeometry.h"
#include "core/NativeObject.h"
#include "utils/GeometryCompressionUtils.h"

using namespace GeometryCompressionUtils;

TEST_CASE("Position compression caches original bounds and leaves shared input untouched", "[geometry-compression]") {
    BufferGeometry geometry;
    const auto original = std::make_shared<Float32BufferAttribute>(
        std::vector<float>{-2, 7, 4, 1, 7, 8, 4, 7, 12}, 3);
    geometry.setAttribute("position", original).setAttribute("copy", original);
    compressPositions(geometry);
    const auto packed = std::dynamic_pointer_cast<BufferAttribute>(geometry.getAttribute("position"));
    REQUIRE(packed);
    REQUIRE(packed->arrayType() == "Uint16Array");
    REQUIRE_FALSE(packed->normalized);
    REQUIRE(packed->object().get("bytes").toNumber() == 18);
    REQUIRE(packed->object().get("version").toNumber() == 1);
    REQUIRE(geometry.getAttribute("copy") == original);
    REQUIRE(geometry.boundingBox->min.x == -2);
    REQUIRE(geometry.boundingBox->max.z == 12);
    REQUIRE(geometry.boundingSphere->radius == Approx(5));
    REQUIRE(packed->getX(1) == 32767);
    REQUIRE(packed->getY(2) == 0);
    compressPositions(geometry);
    REQUIRE(geometry.getAttribute("position") == packed);
    REQUIRE(packed->object().get("version").toNumber() == 1);
}

TEST_CASE("Compression honors cached bounds and truthy packing markers", "[geometry-compression]") {
    BufferGeometry geometry;
    geometry.boundingBox.emplace(Vector3(20, 21, 22), Vector3(30, 31, 32));
    geometry.boundingSphere.emplace(Vector3(5, 6, 7), 11);
    auto positions = std::make_shared<Float32BufferAttribute>(std::vector<float>{1,2,3},3);
    geometry.setAttribute("position",positions);
    compressPositions(geometry);
    REQUIRE(geometry.boundingBox->min.x == 20);
    REQUIRE(geometry.boundingSphere->radius == 11);
    auto uv = std::make_shared<Float32BufferAttribute>(std::vector<float>{0,0},2);
    uv->object().set("isPacked","already");
    geometry.setAttribute("uv",uv);
    compressUvs(geometry);
    REQUIRE(geometry.getAttribute("uv") == uv);
    REQUIRE(uv->object().get("version").toNumber() == 0);
}

TEST_CASE("Normal packing only changes buffer layout for recognized methods", "[geometry-compression]") {
    BufferGeometry geometry;
    REQUIRE_THROWS_AS(compressNormals(geometry, "DEFAULT"), JSTypeError);
    REQUIRE_THROWS_AS(compressPositions(geometry), JSTypeError);
    REQUIRE_THROWS_AS(compressUvs(geometry), JSTypeError);
    auto original = std::make_shared<Float32BufferAttribute>(std::vector<float>{0,0,1},3);
    geometry.setAttribute("normal",original);
    compressNormals(geometry,"unknown");
    REQUIRE(geometry.getAttribute("normal") == original);
    REQUIRE(original->object().get("packingMethod").strictEquals("unknown"));
    REQUIRE(original->object().get("bytes").isUndefined());
    compressNormals(geometry,"ANGLES");
    REQUIRE(original->object().get("version").toNumber() == 1);
}
