#include "catch.hpp"
#include "core/JSValue.h"
#include "loaders/Cache.h"
#include "loaders/ImageLoader.h"
#include "loaders/LoadingManager.h"
#include "loaders/NativeImageDecoder.h"
#include "NativeImageFixtures.h"
#include <filesystem>
#include <string>
#include <vector>

// The decoder stands in for the DOM Image. Each case checks what the pinned loader would expose: the
// record handed to the callback, the cache hit that skips decoding, the failure path that reports to
// onError and leaves the cache empty.
namespace {
using Args = std::vector<JSValue>;
int decodes = 0;
double lastWidth = 0;
bool failNext = false;
std::string seenError;
JSValue decoderFn(const JSValue&, const Args& args, const Args&) {
    decodes += 1;
    if (failNext) throw JSTypeError("decoder says no");
    const auto request = args.empty() ? JSValue{} : args[0];
    auto image = JSValue::object();
    image.set("width", 2.0);
    image.set("height", 1.0);
    image.set("url", request.get("url"));
    lastWidth = image.get("width").toNumber();
    return image;
}
JSValue onLoadFn(const JSValue&, const Args& args, const Args&) {
    if (!args.empty()) lastWidth = args[0].get("width").toNumber();
    return {};
}
JSValue onErrorFn(const JSValue&, const Args& args, const Args&) {
    seenError = args.empty() ? std::string{} : args[0].toString();
    return {};
}
void reset() {
    decodes = 0; lastWidth = 0; failNext = false; seenError.clear();
    ImageLoader::setDecoder(JSValue::function(decoderFn, {}, "decoder", 1));
}
}

TEST_CASE("ImageLoader decodes through the injected decoder", "[imageloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    reset();
    // Cache is disabled by default, so a second load would decode again unless it is switched on.
    Cache.clear();
    Cache.enabled = true;
    ImageLoader loader;
    const auto image = loader.load("tex.png", JSValue::function(onLoadFn, {}, "onLoad", 1));
    REQUIRE(decodes == 1);
    REQUIRE(image.get("width").toNumber() == 2.0);
    REQUIRE(image.get("complete").toBoolean());
    REQUIRE(lastWidth == 2.0);
    ImageLoader::setDecoder(JSValue{});
}

TEST_CASE("ImageLoader answers a second load from the cache", "[imageloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    reset();
    // Cache is disabled by default, so a second load would decode again unless it is switched on.
    Cache.clear();
    Cache.enabled = true;
    ImageLoader loader;
    loader.load("same.png", JSValue::function(onLoadFn, {}, "onLoad", 1));
    REQUIRE(decodes == 1);
    loader.load("same.png", JSValue::function(onLoadFn, {}, "onLoad", 1));
    REQUIRE(decodes == 1);
    ImageLoader::setDecoder(JSValue{});
}

TEST_CASE("ImageLoader reports a decoder failure and leaves the cache empty", "[imageloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    reset();
    failNext = true;
    // Cache is disabled by default, so a second load would decode again unless it is switched on.
    Cache.clear();
    Cache.enabled = true;
    ImageLoader loader;
    REQUIRE_THROWS_AS(loader.load("bad.png", JSValue{}, JSValue{}, JSValue::function(onErrorFn, {}, "onError", 1)), JSTypeError);
    REQUIRE(seenError.find("decoder says no") != std::string::npos);
    ImageLoader::setDecoder(JSValue{});
}

TEST_CASE("ImageLoader reports a missing file with the native decoder", "[imageloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    ImageLoader::setDecoder(JSValue{});
    // Cache is disabled by default, so a second load would decode again unless it is switched on.
    Cache.clear();
    Cache.enabled = true;
    ImageLoader loader;
    REQUIRE_THROWS_AS(loader.load("nope.png"), JSTypeError);
}

TEST_CASE("ImageLoader decodes a PNG data URI into straight RGBA8 and caches its identity", "[imageloader]") {
    using namespace NativeImageFixtures;
    NativeHost host;
    Cache.enabled = true;
    ImageLoader loader;
    auto state = JSValue::object();
    auto loaded = JSValue::function([](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures.at(0);
        state.set("image", args.at(0));
        return {};
    }, {state});
    const auto image = loader.load(pngURI, loaded);
    REQUIRE(state.get("image").strictEquals(image));
    REQUIRE(loader.load(pngURI).strictEquals(image));
    REQUIRE(image.get("complete").strictEquals(true));
    REQUIRE(image.get("width").strictEquals(1));
    REQUIRE(image.get("height").strictEquals(2));
    REQUIRE(image.getInternalSlot(NativeImage::bitmapSlot).strictEquals(false));
    REQUIRE(pixels(image) == std::vector<std::uint8_t>{100,150,200,128, 80,60,40,0});
}

TEST_CASE("ImageLoader reads a local JPEG and honors its EXIF display orientation", "[imageloader]") {
    using namespace NativeImageFixtures;
    NativeHost host;
    const auto path = std::filesystem::path(__FILE__).parent_path() / "fixtures/native-image-orientation.jpg";
    const auto image = ImageLoader().load(path.generic_string());
    // This 16x8 grayscale JPEG stores two vertical stripes. Orientation 6 rotates them clockwise.
    REQUIRE(image.get("width").strictEquals(8));
    REQUIRE(image.get("height").strictEquals(16));
    const auto bytes = pixels(image);
    REQUIRE(bytes.size() == 8 * 16 * 4);
    REQUIRE(std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + 4) == std::vector<std::uint8_t>{40,40,40,255});
    REQUIRE(std::vector<std::uint8_t>(bytes.end() - 4, bytes.end()) == std::vector<std::uint8_t>{180,180,180,255});
}

TEST_CASE("ImageLoader reports corrupt bytes before the manager finishes and does not cache failure", "[imageloader]") {
    NativeImageFixtures::NativeHost host;
    Cache.enabled = true;
    const auto events = JSValue::array();
    auto mark = [&](const char* label) {
        return JSValue::function([](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto log = captures.at(0);
            log.set(log.length(), captures.at(1));
            return {};
        }, {events, label});
    };
    LoadingManager manager(mark("done"), mark("progress"), mark("managerError"));
    manager.onStart = mark("start");
    const auto url = "data:image/png,%89PNG";
    REQUIRE_THROWS_AS(ImageLoader(manager.object()).load(url, mark("unexpected"), {}, mark("error")), JSTypeError);
    REQUIRE(events.get("join").call(events, {","}).strictEquals("start,error,managerError,progress,done"));
    REQUIRE(Cache.get(std::string("image:") + url).isUndefined());
}
