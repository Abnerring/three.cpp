#include "utils/ColorUtils.h"

#include "math/Color.h"

#include "catch.hpp"

TEST_CASE("ColorUtils setKelvin follows the black body branches") {
    Color color;

    // 1000 K is the lower clamp: the red channel saturates, the blue channel is zero.
    REQUIRE(&ColorUtils::setKelvin(color, 1000) == &color);
    REQUIRE(color.r == Approx(1.0));
    REQUIRE(color.g > 0.0);
    REQUIRE(color.g < 1.0);
    REQUIRE(color.b == Approx(0.0));

    // The source switches the blue branch at 1900 K and the red/green branches at 6600 K.
    Color atBlueBoundary;
    ColorUtils::setKelvin(atBlueBoundary, 1900);
    REQUIRE(atBlueBoundary.b == Approx(0.0));
    Color aboveBlueBoundary;
    ColorUtils::setKelvin(aboveBlueBoundary, 2000);
    REQUIRE(aboveBlueBoundary.b > 0.0);

    Color atRedGreenBoundary;
    ColorUtils::setKelvin(atRedGreenBoundary, 6600);
    REQUIRE(atRedGreenBoundary.r == Approx(1.0));
    REQUIRE(atRedGreenBoundary.g == Approx(1.0));
    Color aboveRedGreenBoundary;
    ColorUtils::setKelvin(aboveRedGreenBoundary, 6600.1);
    REQUIRE(aboveRedGreenBoundary.r < 1.0);
    REQUIRE(aboveRedGreenBoundary.g < 1.0);

    // Below the clamp the result is identical to the clamp value.
    const auto atMinimum = color;
    ColorUtils::setKelvin(color, 100);
    REQUIRE(color.r == Approx(atMinimum.r));
    REQUIRE(color.g == Approx(atMinimum.g));
    REQUIRE(color.b == Approx(atMinimum.b));

    // 40000 K is the upper clamp: the blue channel saturates.
    ColorUtils::setKelvin(color, 40000);
    REQUIRE(color.b == Approx(1.0));
    REQUIRE(color.r < 1.0);
    REQUIRE(color.g < 1.0);
    const auto atMaximum = color;
    ColorUtils::setKelvin(color, 100000);
    REQUIRE(color.r == Approx(atMaximum.r));
    REQUIRE(color.g == Approx(atMaximum.g));
    REQUIRE(color.b == Approx(atMaximum.b));
}

TEST_CASE("ColorUtils setKelvin warms towards red at low temperatures") {
    Color warm;
    Color neutral;
    Color cool;
    ColorUtils::setKelvin(warm, 2000);
    ColorUtils::setKelvin(neutral, 6500);
    ColorUtils::setKelvin(cool, 20000);

    // Red stays high while blue grows with the temperature.
    REQUIRE(warm.b < neutral.b);
    REQUIRE(neutral.b < cool.b);
    REQUIRE(warm.r >= neutral.r);
    REQUIRE(neutral.r >= cool.r);
}
