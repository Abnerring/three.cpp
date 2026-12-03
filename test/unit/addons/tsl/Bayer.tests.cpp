#include "catch.hpp"

#include "loaders/NativeImageDecoder.h"
#include "nodes/tsl/TSLBase.h"
#include "tsl/math/Bayer.h"

TEST_CASE("Bayer16 reuses the flipped upstream bitmap for integer texel loads", "[bayer]") {
    const auto fn = nativeBayerBinding("bayer16");
    const auto sample = [&](int x, int y) {
        auto inputs = JSValue::array();
        inputs.set("0", nativeTSLBaseBinding("ivec2").call({}, {x, y}));
        return fn.get("shaderNode").get("jsFunc").call({}, {inputs});
    };
    const auto first = sample(0, 0), next = sample(20, 32);
    REQUIRE(first.get("sampler").strictEquals(false));
    const auto texture = first.get("value");
    REQUIRE(next.get("value").strictEquals(texture));
    REQUIRE(texture.get("version").strictEquals(1));
    REQUIRE(texture.get("flipY").strictEquals(false));
    const auto bitmap = texture.get("image");
    REQUIRE(bitmap.get("width").strictEquals(256));
    REQUIRE(bitmap.get("height").strictEquals(256));
    const auto pixels = NativeImage::pixelData(bitmap);
    const auto red = [&](int x, int y) { return pixels.get(JSValue((y * 256 + x) * 4)).toNumber(); };
    REQUIRE(red(0, 0) == 255);
    REQUIRE(red(1, 0) == 127);
    REQUIRE(red(0, 1) == 63);
    REQUIRE(red(2, 3) == 47);
    REQUIRE(red(15, 15) == 170);
}
