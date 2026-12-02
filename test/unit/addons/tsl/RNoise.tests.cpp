#include "catch.hpp"

#include "core/JSValue.h"
#include "nodes/tsl/TSLBase.h"
#include "tsl/utils/RNoise.h"

TEST_CASE("RNoise exposes bindAnalyticNoise", "[r-noise]") {
    const auto module = nativeRNoiseModule();
    const auto factory = module.get("bindAnalyticNoise");
    REQUIRE(factory.isCallable());
    REQUIRE(factory.get("name").strictEquals("bindAnalyticNoise"));
    REQUIRE(factory.get("length").toNumber() == Approx(2.0));

    const auto resolution = nativeTSLBaseBinding("vec2").call({}, {640.0, 480.0});
    const auto noise = factory.call({}, {resolution, 7.0});
    REQUIRE(noise.isCallable());
}

TEST_CASE("RNoise factory defaults seed and preserves callable output", "[r-noise]") {
    const auto resolution = nativeTSLBaseBinding("vec2").call({}, {128.0, 64.0});
    const auto seeded = bindAnalyticNoise(resolution, 3.0);
    const auto defaultSeed = bindAnalyticNoise(resolution);
    REQUIRE(seeded.isCallable());
    REQUIRE(defaultSeed.isCallable());

    const auto uv = nativeTSLBaseBinding("vec2").call({}, {0.25, 0.5});
    const auto sampleIndex = nativeTSLBaseBinding("int").call({}, {2.0});
    auto inputs = JSValue::array();
    inputs.set(JSValue(0.0), uv);
    inputs.set(JSValue(1.0), sampleIndex);
    REQUIRE_NOTHROW(seeded.call({}, {inputs}));
    REQUIRE_NOTHROW(defaultSeed.call({}, {inputs}));
}
