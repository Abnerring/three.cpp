#include "loaders/LUTCubeLoader.h"

#include "catch.hpp"
#include "core/NativeObject.h"

#include <cmath>
#include <stdexcept>
#include <string>

namespace {
const char* kCube =
    "TITLE \"Test LUT\"\n"
    "LUT_3D_SIZE 2\n"
    "DOMAIN_MIN 0.0 0.0 0.0\n"
    "DOMAIN_MAX 1.0 1.0 1.0\n"
    "0.0 0.0 0.0\n"
    "1.0 0.0 0.0\n"
    "0.0 1.0 0.0\n"
    "1.0 1.0 0.0\n"
    "0.0 0.0 1.0\n"
    "1.0 0.0 1.0\n"
    "0.0 1.0 1.0\n"
    "1.0 1.0 1.0\n";
}

TEST_CASE("LUTCubeLoader parses title, size and domain") {
    LUTCubeLoader loader;
    const auto result = loader.parse(kCube);
    REQUIRE(result.title.has_value());
    REQUIRE(result.title.value() == "Test LUT");
    REQUIRE(result.size == 2);
    REQUIRE(result.domainMin.x == 0);
    REQUIRE(result.domainMin.y == 0);
    REQUIRE(result.domainMin.z == 0);
    REQUIRE(result.domainMax.x == 1);
    REQUIRE(result.domainMax.y == 1);
    REQUIRE(result.domainMax.z == 1);
}

TEST_CASE("LUTCubeLoader scales data points to bytes and writes the alpha channel") {
    LUTCubeLoader loader;
    const auto result = loader.parse(kCube);
    REQUIRE(result.texture3D != nullptr);
    // A 2x2x2 LUT has eight RGBA entries.
    const auto& image = *result.texture3D->image.get();
    REQUIRE(image.width == 2);
    REQUIRE(image.height == 2);
    REQUIRE(image.depth == 2);

    const auto& bytes = std::get<Uint8Array>(image.data);
    REQUIRE(bytes.size() == 2 * 2 * 2 * 4);
    // The first point is black with a full alpha written from the scale.
    REQUIRE(bytes[0] == 0);
    REQUIRE(bytes[1] == 0);
    REQUIRE(bytes[2] == 0);
    REQUIRE(bytes[3] == 255);
    // The second point is pure red.
    REQUIRE(bytes[4] == 255);
    REQUIRE(bytes[5] == 0);
    REQUIRE(bytes[6] == 0);
    REQUIRE(bytes[7] == 255);
    // The last point is white.
    REQUIRE(bytes[28] == 255);
    REQUIRE(bytes[29] == 255);
    REQUIRE(bytes[30] == 255);
    REQUIRE(bytes[31] == 255);
}

TEST_CASE("LUTCubeLoader reports the upstream errors") {
    LUTCubeLoader loader;
    REQUIRE_THROWS_WITH(loader.parse("TITLE \"x\"\n"),
                        "THREE.LUTCubeLoader: Missing LUT_3D_SIZE information");
    REQUIRE_THROWS_WITH(loader.parse("LUT_3D_SIZE 2\nDOMAIN_MIN 1 1 1\nDOMAIN_MAX 0 0 0\n"),
                        "THREE.LUTCubeLoader: Invalid input domain");
}

TEST_CASE("LUTCubeLoader matches the pinned upstream typed texel conversions") {
    const std::string input = "LUT_3D_SIZE 2\r\n"
        ".25 -0.5 1.5\r"
        "1e-2 1e40 -0\xe2\x80\xa8"
        ". + 1e\xe2\x80\xa9"
        "0.5 0.5 0.5 # not a data row\n";
    LUTCubeLoader loader;
    const auto byteResult = loader.parse(input);
    REQUIRE_FALSE(byteResult.title.has_value());
    REQUIRE(byteResult.domainMin.x == 0);
    REQUIRE(byteResult.domainMax.x == 1);
    REQUIRE(byteResult.texture3D->type == UnsignedByteType);
    const auto& bytes = std::get<Uint8Array>(byteResult.texture3D->image->data);
    const std::uint8_t firstBytes[] = {63, 129, 126, 255, 2, 0, 0, 255, 0, 0, 0, 255};
    for (std::size_t i = 0; i < sizeof(firstBytes); ++i) REQUIRE(bytes[i] == firstBytes[i]);
    for (std::size_t i = sizeof(firstBytes); i < bytes.size(); ++i) REQUIRE(bytes[i] == 0);

    REQUIRE(&loader.setType(FloatType) == &loader);
    const auto floatResult = loader.parse(input);
    REQUIRE(floatResult.texture3D->type == FloatType);
    const auto& floats = std::get<Float32Array>(floatResult.texture3D->image->data);
    REQUIRE(floats[0] == .25f);
    REQUIRE(floats[1] == -.5f);
    REQUIRE(floats[2] == 1.5f);
    REQUIRE(floats[3] == 1.f);
    REQUIRE(floats[4] == .01f);
    REQUIRE(std::isinf(floats[5]));
    REQUIRE(std::signbit(floats[6]));
    REQUIRE(floats[7] == 1.f);
    for (std::size_t i = 8; i < 11; ++i) REQUIRE(std::isnan(floats[i]));
    REQUIRE(floats[11] == 1.f);
    for (std::size_t i = 12; i < floats.size(); ++i) REQUIRE(floats[i] == 0.f);

    const auto excess = loader.parse("LUT_3D_SIZE 1\n.25 .5 .75\n1 1 1\n");
    const auto& first = std::get<Float32Array>(excess.texture3D->image->data);
    REQUIRE(first.size() == 4);
    REQUIRE(first[0] == .25f);
    REQUIRE(first[3] == 1.f);
}

TEST_CASE("LUTCubeLoader exposes the same native volume and texel view to nodes") {
    const auto result = LUTCubeLoader().setType(FloatType).parse(kCube);
    const auto texture = nativeTexture(result.texture3D);
    const auto image = texture.get("image");
    const auto source = texture.get("source");
    auto data = image.get("data");
    REQUIRE(nativeTexture(result.texture3D).sameValue(texture));
    REQUIRE(texture.get("source").sameValue(source));
    REQUIRE(source.get("data").sameValue(image));
    REQUIRE(texture.get("image").get("data").sameValue(data));
    REQUIRE(data.get("constructor").get("name").sameValue("Float32Array"));
    REQUIRE(texture.get("version").sameValue(1));
    REQUIRE(source.get("version").sameValue(1));
    REQUIRE(source.get("dataReady").sameValue(true));

    auto& floats = std::get<Float32Array>(result.texture3D->image->data);
    data.set("0", .375);
    REQUIRE(float(floats[0]) == .375f);
    floats[1] = .625;
    REQUIRE(data.get("1").sameValue(.625));
    result.texture3D->needsUpdate = true;
    REQUIRE(texture.get("version").sameValue(2));
    REQUIRE(source.get("version").sameValue(2));
}
