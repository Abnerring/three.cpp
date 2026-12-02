#include "loaders/HDRCubeTextureLoader.h"

#include "catch.hpp"
#include <array>
#include <string>
#include <vector>

TEST_CASE("HDRCubeTextureLoader configures a half float cube texture") {
    HDRCubeTextureLoader loader;
    // Half float is the default upstream chooses for the cube variant.
    REQUIRE(loader.type() == HDRLoader::kHalfFloatType);
    const auto texture = loader.createTexture();
    REQUIRE(texture != nullptr);
    REQUIRE(texture->type == HDRLoader::kHalfFloatType);
    // Both float cases pin the colour space and filtering to linear with no mipmaps.
    REQUIRE(texture->colorSpace == LinearSRGBColorSpace);
    REQUIRE(texture->minFilter == LinearFilter);
    REQUIRE(texture->magFilter == LinearFilter);
    REQUIRE_FALSE(texture->generateMipmaps);
}

TEST_CASE("HDRCubeTextureLoader forwards the data type to its HDR loader") {
    HDRCubeTextureLoader loader;
    loader.setDataType(HDRLoader::kFloatType);
    REQUIRE(loader.type() == HDRLoader::kFloatType);
    // The owned parser agrees, which is what upstream's setDataType does by hand.
    REQUIRE(loader.hdrLoader().dataType() == HDRLoader::kFloatType);
    // The setter is chainable.
    REQUIRE(&loader.setDataType(HDRLoader::kHalfFloatType) == &loader);
}

TEST_CASE("HDRCubeTextureLoader leaves other types untouched") {
    HDRCubeTextureLoader loader;
    // An unsigned byte type matches neither case of the switch.
    loader.setDataType(UnsignedByteType);
    const auto texture = loader.createTexture();
    REQUIRE(texture->type == UnsignedByteType);
    // The four assignments did not run, so the defaults survive.
    REQUIRE(texture->generateMipmaps);
    REQUIRE(texture->colorSpace != LinearSRGBColorSpace);
}

TEST_CASE("HDRCubeTextureLoader copies keep independent HDR pixel types") {
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n-Y 1 +X 1\n";
    std::vector<std::uint8_t> bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), {255, 0, 0, 128});
    HDRCubeTextureLoader original;
    original.setDataType(FloatType);

    const auto checkCopies = [&](HDRCubeTextureLoader& copy) {
        REQUIRE(copy.type() == FloatType);
        REQUIRE(copy.hdrLoader().dataType() == FloatType);
        copy.setDataType(HalfFloatType);
        REQUIRE(original.hdrLoader().dataType() == FloatType);

        auto originalCube = original.createTexture();
        auto copiedCube = copy.createTexture();
        REQUIRE(original.setFace(*originalCube, 0, original.hdrLoader().parse(bytes)));
        REQUIRE(copy.setFace(*copiedCube, 0, copy.hdrLoader().parse(bytes)));
        const auto& originalFace = originalCube->images->faces[0];
        const auto& copiedFace = copiedCube->images->faces[0];
        REQUIRE(originalFace->texture->type == FloatType);
        REQUIRE(copiedFace->texture->type == HalfFloatType);
        REQUIRE(std::get<Float32Array>(originalFace->data)[0] == 1.0f);
        REQUIRE(std::get<Uint16Array>(copiedFace->data)[0] == 0x3c00);
    };

    SECTION("copy construction") {
        auto copy = original;
        checkCopies(copy);
    }
    SECTION("copy assignment") {
        HDRCubeTextureLoader copy;
        copy = original;
        checkCopies(copy);
    }
}

TEST_CASE("HDRCubeTextureLoader stores decoded HDR pixels in each DataTexture face") {
    const std::string header = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n-Y 1 +X 2\n";
    std::vector<std::uint8_t> bytes(header.begin(), header.end());
    bytes.insert(bytes.end(), {255, 0, 128, 128, 255, 64, 0, 145});
    HDRCubeTextureLoader loader;
    const auto result = loader.hdrLoader().parse(bytes);

    for (double type : {HDRLoader::kHalfFloatType, HDRLoader::kFloatType}) {
        loader.setDataType(type);
        const auto cube = loader.createTexture();
        cube->minFilter = NearestFilter;
        const std::array order{4, 1, 5, 3, 0, 2};
        for (const int index : order) {
            auto tagged = result;
            tagged.data[1] = float(index);
            REQUIRE(cube->version == 0);
            REQUIRE(loader.setFace(*cube, index, tagged));
        }
        REQUIRE(cube->version == 1);
        REQUIRE(cube->source->version == 1);
        REQUIRE(cube->images->faces.size() == 6);
        for (std::size_t i = 0; i < 6; ++i) {
            const auto& face = cube->images->faces[i]->texture;
            REQUIRE(face);
            REQUIRE(face->isDataTexture);
            REQUIRE(face->type == type);
            REQUIRE(face->minFilter == NearestFilter);
            REQUIRE(face->magFilter == cube->magFilter);
            REQUIRE(face->colorSpace == cube->colorSpace);
            REQUIRE(face->format == cube->format);
            REQUIRE_FALSE(face->generateMipmaps);
            const auto image = face->image.get();
            REQUIRE(image->width == 2);
            REQUIRE(image->height == 1);
            // Reference values from HDRLoader.parse() in the pinned three.js checkout.
            if (type == HalfFloatType) {
                const std::array<std::uint16_t, 6> tags{0, 0x3c00, 0x4000, 0x4200, 0x4400, 0x4500};
                const std::vector<std::uint16_t> expected{15360, tags[i], 14340, 15360, 31743, 30724, 0, 15360};
                const auto& pixels = std::get<Uint16Array>(image->data);
                REQUIRE(std::vector<std::uint16_t>(pixels.begin(), pixels.end()) == expected);
            } else {
                const std::vector<float> expected{1, float(i), 0.501960813999176f, 1, 131072, 32896.50390625f, 0, 1};
                const auto& pixels = std::get<Float32Array>(image->data);
                REQUIRE(std::vector<float>(pixels.begin(), pixels.end()) == expected);
            }
        }
    }
}
