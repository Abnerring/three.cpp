#include "textures/FlakesTexture.h"

#include "core/NativeObject.h"
#include "math/MathUtils.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

std::size_t dimension(double value, const char* name) {
    if (std::isnan(value) || value <= 0) return 0;
    if (!std::isfinite(value)) throw JSRangeError(std::string("FlakesTexture: invalid ") + name);
    const auto result = static_cast<std::size_t>(std::floor(value));
    if (result > std::numeric_limits<std::size_t>::max() / 4)
        throw JSRangeError(std::string("FlakesTexture: ") + name + " is too large");
    return result;
}

double randomValue(const FlakesTexture::RandomSource& source) {
    return source ? source() : MathUtils::seededRandom();
}

std::uint8_t channel(double value) {
    return static_cast<std::uint8_t>(std::clamp(std::round(value), 0.0, 255.0));
}

JSValue imageDescriptor(const TextureImage::Ptr& image) {
    auto result = JSValue::object();
    result.set("width", image->width);
    result.set("height", image->height);
    if (const auto* data = std::get_if<Uint8ClampedArray>(&image->data))
        result.set("data", nativeArray(AnimationArray(*data)));
    result.set("isCanvas", true);
    return result;
}

JSValue construct(const JSValue&, const std::vector<JSValue>& args, const std::vector<JSValue>&) {
    const auto widthValue = args.size() > 0 ? args[0] : JSValue{};
    const auto heightValue = args.size() > 1 ? args[1] : JSValue{};
    const double width = widthValue.isUndefined() ? 512 : widthValue.toNumber();
    const double height = heightValue.isUndefined() ? 512 : heightValue.toNumber();
    return imageDescriptor(FlakesTexture::create(width, height));
}

} // namespace

namespace FlakesTexture {

TextureImage::Ptr create(double width, double height, RandomSource random) {
    const auto pixelWidth = dimension(width, "width");
    const auto pixelHeight = dimension(height, "height");
    if (pixelWidth != 0 && pixelHeight > std::numeric_limits<std::size_t>::max() / pixelWidth / 4)
        throw JSRangeError("FlakesTexture: image dimensions are too large");

    Uint8ClampedArray pixels(pixelWidth * pixelHeight * 4);
    for (std::size_t i = 0; i < pixelWidth * pixelHeight; ++i) {
        pixels[i * 4 + 0] = 127;
        pixels[i * 4 + 1] = 127;
        pixels[i * 4 + 2] = 255;
        pixels[i * 4 + 3] = 255;
    }

    for (int i = 0; i < 4000; ++i) {
        const double x = randomValue(random) * width;
        const double y = randomValue(random) * height;
        const double radius = randomValue(random) * 3 + 3;
        double nx = randomValue(random) * 2 - 1;
        double ny = randomValue(random) * 2 - 1;
        double nz = 1.5;
        const double length = std::sqrt(nx * nx + ny * ny + nz * nz);
        nx /= length;
        ny /= length;
        nz /= length;

        const auto red = channel(nx * 127 + 127);
        const auto green = channel(ny * 127 + 127);
        const auto blue = channel(nz * 255);
        if (pixelWidth == 0 || pixelHeight == 0) continue;

        const auto left = static_cast<std::ptrdiff_t>(std::floor(x - radius));
        const auto right = static_cast<std::ptrdiff_t>(std::ceil(x + radius));
        const auto top = static_cast<std::ptrdiff_t>(std::floor(y - radius));
        const auto bottom = static_cast<std::ptrdiff_t>(std::ceil(y + radius));
        for (auto py = std::max<std::ptrdiff_t>(0, top); py < std::min<std::ptrdiff_t>(pixelHeight, bottom + 1); ++py) {
            for (auto px = std::max<std::ptrdiff_t>(0, left); px < std::min<std::ptrdiff_t>(pixelWidth, right + 1); ++px) {
                const double dx = static_cast<double>(px) + 0.5 - x;
                const double dy = static_cast<double>(py) + 0.5 - y;
                if (dx * dx + dy * dy > radius * radius) continue;
                const auto index = (static_cast<std::size_t>(py) * pixelWidth + static_cast<std::size_t>(px)) * 4;
                pixels[index + 0] = red;
                pixels[index + 1] = green;
                pixels[index + 2] = blue;
            }
        }
    }

    return std::make_shared<TextureImage>(TextureImage::Data{std::move(pixels)},
                                           static_cast<double>(pixelWidth), static_cast<double>(pixelHeight));
}

JSValue nativeFlakesTextureModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "FlakesTexture module");
    auto constructor = JSValue::builtinConstructor(construct, {}, "FlakesTexture", 2);
    constructor.setFunctionSourceText("class FlakesTexture { constructor( width = 512, height = 512 ) { /* native canvas image */ } }");
    auto module = JSValue::object();
    module.set("FlakesTexture", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeFlakesTextureBinding(const std::string& name) { return nativeFlakesTextureModule().get(name); }
JSValue nativeFlakesTextureConstructor() { return nativeFlakesTextureBinding("FlakesTexture"); }

} // namespace FlakesTexture
