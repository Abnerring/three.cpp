#include "catch.hpp"

#include "textures/FlakesTexture.h"

#include <cmath>

TEST_CASE("FlakesTexture creates a canvas-compatible RGBA image", "[flakes-texture]") {
    const auto image = FlakesTexture::create(8, 4, [] { return 0.0; });
    REQUIRE(image);
    REQUIRE(image->width == 8);
    REQUIRE(image->height == 4);
    const auto* pixels = std::get_if<Uint8ClampedArray>(&image->data);
    REQUIRE(pixels != nullptr);
    REQUIRE(pixels->size() == 8 * 4 * 4);

    // With a zero random source every circle is centered at the origin and clipped by the
    // image bounds. Pixels outside the first circle stay at the normal-map default.
    REQUIRE((*pixels)[0] == 127);
    REQUIRE((*pixels)[1] == 127);
    REQUIRE((*pixels)[2] == 255);
    REQUIRE((*pixels)[3] == 255);
    const auto last = (8 * 4 - 1) * 4;
    REQUIRE((*pixels)[last + 0] == 127);
    REQUIRE((*pixels)[last + 1] == 127);
    REQUIRE((*pixels)[last + 2] == 255);
    REQUIRE((*pixels)[last + 3] == 255);
}

TEST_CASE("FlakesTexture module exposes the upstream constructor", "[flakes-texture]") {
    const auto module = FlakesTexture::nativeFlakesTextureModule();
    const auto constructor = module.get("FlakesTexture");
    REQUIRE(constructor.isConstructible());
    REQUIRE(constructor.get("name").strictEquals("FlakesTexture"));

    const auto image = constructor.construct({4, 3});
    REQUIRE(image.get("width").strictEquals(4));
    REQUIRE(image.get("height").strictEquals(3));
    REQUIRE(image.get("isCanvas").strictEquals(true));
    REQUIRE(image.get("data").get("length").strictEquals(4 * 3 * 4));
}
