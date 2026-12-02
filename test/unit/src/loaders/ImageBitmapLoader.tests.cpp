#include "catch.hpp"
#include "core/JSValue.h"
#include "loaders/Cache.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/NativeImageDecoder.h"
#include "loaders/NativeBlobURL.h"
#include "NativeImageFixtures.h"
#include <string>

namespace {
int decodeCount = 0;
std::string lastOption;
std::string lastColorConversion;
JSValue record(const JSValue&, const std::vector<JSValue>& args, const std::vector<JSValue>&) {
    decodeCount += 1;
    lastOption = args.at(0).get("options").get("premultiplyAlpha").toString();
    lastColorConversion = args.at(0).get("options").get("colorSpaceConversion").toString();
    auto bitmap = JSValue::object();
    bitmap.set("width", 2);
    bitmap.set("height", 3);
    bitmap.set("url", args.at(0).get("url"));
    return bitmap;
}
JSValue failing(const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&) {
    throw std::runtime_error("decoder refused");
}
}

// The loader keeps the upstream contract around the host boundary: the options record, the cache keyed by the
// resolved url, and the item events. The decoder stands in for fetch plus createImageBitmap.
TEST_CASE("ImageBitmapLoader decodes once and serves the cache") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    decodeCount = 0;
    Cache.clear();          // a previous run may have cached the same url
    Cache.enabled = true;   // the cache is off by default, and the hit path is what the case checks
    ImageBitmapLoader::setDecoder(JSValue::function(record, {}, "decoder", 1));
    ImageBitmapLoader loader;
    const auto first = loader.load("bitmap.png");
    REQUIRE(decodeCount == 1);
    REQUIRE(first.get("width").toNumber() == 2.0);
    REQUIRE(first.get("height").toNumber() == 3.0);
    // A second load comes from the cache keyed by the resolved url.
    const auto second = loader.load("bitmap.png");
    REQUIRE(decodeCount == 1);
    REQUIRE(second.get("width").toNumber() == 2.0);

    // Options start from premultiplyAlpha none, and setOptions replaces the record the decoder receives.
    REQUIRE(lastOption == "none");
    auto replaced = JSValue::object();
    replaced.set("premultiplyAlpha", "premultiply");
    replaced.set("colorSpaceConversion", "default");
    loader.setOptions(replaced);
    loader.load("second.png");       // a fresh url, so the decoder runs again with the new options
    REQUIRE(lastOption == "premultiply");
    REQUIRE(lastColorConversion == "none");
    REQUIRE(replaced.get("colorSpaceConversion").strictEquals("default"));
}

TEST_CASE("ImageBitmapLoader reports a failing decoder") {
    ImageBitmapLoader::setDecoder(JSValue::function(failing, {}, "failing", 1));
    ImageBitmapLoader loader;
    REQUIRE_THROWS_AS(loader.load("broken.png"), std::runtime_error);
    // The default decoder reports a missing file.
    ImageBitmapLoader::setDecoder(JSValue());
    REQUIRE_THROWS_AS(loader.load("anything.png"), std::exception);
}

TEST_CASE("ImageBitmapLoader applies flipY and premultiplication to a PNG before caching", "[imagebitmaploader]") {
    using namespace NativeImageFixtures;
    NativeHost host;
    ImageBitmapLoader loader;
    const auto url = NativeBlobURL::create(pngBytes());
    const auto straight = loader.load(url);
    REQUIRE(straight.get("width").strictEquals(1));
    REQUIRE(straight.get("height").strictEquals(2));
    REQUIRE(straight.getInternalSlot(NativeImage::bitmapSlot).strictEquals(true));
    REQUIRE(straight.getInternalSlot(NativeImage::premultipliedSlot).strictEquals(false));
    REQUIRE(pixels(straight) == std::vector<std::uint8_t>{100,150,200,128, 80,60,40,0});
    NativeBlobURL::revoke(url);
    REQUIRE_THROWS_AS(loader.load(url), JSTypeError);

    Cache.enabled = true;
    auto options = JSValue::object();
    options.set("imageOrientation", "flipY");
    options.set("premultiplyAlpha", "premultiply");
    loader.setOptions(options);
    const auto converted = loader.load(pngURI);
    REQUIRE(converted.getInternalSlot(NativeImage::premultipliedSlot).strictEquals(true));
    REQUIRE(pixels(converted) == std::vector<std::uint8_t>{0,0,0,0, 50,75,100,128});
    loader.setOptions(JSValue::object());
    REQUIRE(loader.load(pngURI).strictEquals(converted));
}

TEST_CASE("ImageBitmapLoader accepts binary views from a configured image transport", "[imagebitmaploader]") {
    using namespace NativeImageFixtures;
    NativeHost host;
    auto state = JSValue::object();
    auto bytes = pngBytes();
    Uint8Array storage(bytes.size() + 6);
    storage.set(bytes, 3);
    auto body = NativeArray_detail::wrap(storage.subarray(3, double(3 + bytes.size())));
    FileLoader::setTransport(JSValue::function([](const JSValue&, const std::vector<JSValue>& args,
                                                   const std::vector<JSValue>& captures) -> JSValue {
        auto state = captures.at(0);
        state.set("request", args.at(0));
        auto response = JSValue::object();
        response.set("status", 200);
        response.set("body", captures.at(1));
        return response;
    }, {state, body}));
    ImageBitmapLoader loader;
    auto headers = JSValue::object();
    headers.set("Accept", "image/png");
    loader.setRequestHeader(headers).setCrossOrigin("use-credentials").setPath("https://example.invalid/");
    auto image = loader.load("stripe.png");
    const auto request = state.get("request");
    REQUIRE(request.get("url").strictEquals("https://example.invalid/stripe.png"));
    REQUIRE(request.get("headers").strictEquals(headers));
    REQUIRE(request.get("credentials").strictEquals("include"));
    REQUIRE(pixels(image) == std::vector<std::uint8_t>{100,150,200,128, 80,60,40,0});
}

TEST_CASE("ImageBitmapLoader shares a detached bitmap until its cache entry is removed", "[imagebitmaploader]") {
    using namespace NativeImageFixtures;
    NativeHost host;
    Cache.enabled = true;
    ImageBitmapLoader loader;
    auto image = loader.load(pngURI);
    const auto proto = image.getPrototype();
    const auto close = image.get("close");
    REQUIRE(image.ownPropertyKeys().empty());
    REQUIRE(image.get("constructor").get("name").strictEquals("ImageBitmap"));
    REQUIRE(image.get(JSValue::wellKnownSymbol("toStringTag")).strictEquals("ImageBitmap"));
    REQUIRE_FALSE(image.has("data"));
    REQUIRE(close.get("name").strictEquals("close"));
    REQUIRE(close.get("length").strictEquals(0));
    const auto closeDescriptor = proto.getOwnPropertyDescriptor("close").value();
    REQUIRE(closeDescriptor.writable.value());
    REQUIRE(closeDescriptor.enumerable.value());
    REQUIRE(closeDescriptor.configurable.value());
    const auto unbranded = JSValue::object(proto);
    REQUIRE_THROWS_AS(close.call(unbranded), JSTypeError);
    for (const auto* name : {"width", "height"}) {
        const auto dimension = proto.getOwnPropertyDescriptor(name).value();
        REQUIRE(dimension.enumerable.value());
        REQUIRE(dimension.configurable.value());
        REQUIRE(dimension.setter.value_or(JSValue{}).isUndefined());
        REQUIRE(dimension.getter->get("name").strictEquals(std::string("get ") + name));
        REQUIRE(dimension.getter->get("length").strictEquals(0));
        REQUIRE_THROWS_AS(unbranded.get(name), JSTypeError);
        REQUIRE_FALSE(image.reflectSet(std::string(name), 9, image));
    }
    REQUIRE(image.get("width").strictEquals(1));
    REQUIRE(image.get("height").strictEquals(2));
    REQUIRE(NativeImage::pixelData(image).isObject());
    REQUIRE(close.call(image).isUndefined());
    REQUIRE(NativeImage::pixelData(image).isUndefined());
    REQUIRE(close.call(image).isUndefined());
    const auto cached = loader.load(pngURI);
    REQUIRE(cached.strictEquals(image));
    REQUIRE(cached.get("width").strictEquals(0));
    REQUIRE(cached.get("height").strictEquals(0));
    Cache.remove(std::string("image-bitmap:") + pngURI);
    const auto fresh = loader.load(pngURI);
    REQUIRE_FALSE(fresh.strictEquals(image));
    REQUIRE(fresh.get("close").strictEquals(close));
    REQUIRE(fresh.get("width").strictEquals(1));
    REQUIRE(fresh.get("height").strictEquals(2));
    REQUIRE(pixels(fresh) == std::vector<std::uint8_t>{100,150,200,128, 80,60,40,0});
}
