#include "catch.hpp"
#include "animation/AnimationUtils.h"
#include "constants.h"
#include "core/JSValue.h"
#include "core/NativeArray.h"
#include "core/NativeObject.h"
#include "loaders/DataTextureLoader.h"
#include "loaders/FileLoader.h"
#include "loaders/NativeBlobURL.h"
#include <cstdint>
#include <vector>
#include <memory>
#include <string>

// The base loader's own work is the texData to texture mapping, so these cases drive applyTexData
// through a subclass and check every default and every override against the pinned source.
namespace {
// A minimal subclass: the base class has nothing to do in parse, exactly as upstream's abstract hook is
// only useful through a format loader.
class StubLoader : public DataTextureLoader {
  public:
    StubLoader() : DataTextureLoader() {}
    JSValue payload{};
    JSValue parse(JSValue buffer) override {
        static_cast<void>(buffer);
        return payload;
    }
};
JSValue texData(const std::string& json) { return Animation_detail::parseJSON(json); }
std::shared_ptr<DataTexture> applied(const std::string& json) {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    auto texture = std::make_shared<DataTexture>();
    StubLoader loader;
    loader.applyTexData(texture, texData(json));
    return texture;
}
JSValue manualMipPayload() {
    auto first = JSValue::object();
    first.set("width", 3);
    first.set("height", 2);
    first.set("data", NativeArray_detail::wrap(Uint8Array(ArrayBuffer(32), 4, 24)));
    auto second = JSValue::object();
    second.set("width", 1);
    second.set("height", 1);
    second.set("data", NativeArray_detail::wrap(Uint8Array({1, 2, 3, 255})));
    auto mipmaps = JSValue::array();
    mipmaps.set("0", first);
    mipmaps.set("1", second);
    auto payload = JSValue::object();
    payload.set("image", first);
    payload.set("mipmaps", mipmaps);
    payload.set("minFilter", NearestFilter);
    payload.set("generateMipmaps", true);
    return payload;
}
}

TEST_CASE("DataTextureLoader applies upstream defaults when texData is sparse", "[datatextureloader]") {
    const auto texture = applied("{\"width\":4,\"height\":2,\"data\":null}");
    REQUIRE(texture->wrapS == ClampToEdgeWrapping);
    REQUIRE(texture->wrapT == ClampToEdgeWrapping);
    REQUIRE(texture->magFilter == LinearFilter);
    REQUIRE(texture->minFilter == LinearFilter);
    REQUIRE(texture->anisotropy == 1.0);
    REQUIRE(texture->version == 1.0);          // needsUpdate at the end
    REQUIRE(texture->image.get()->width == 4.0);
    REQUIRE(texture->image.get()->height == 2.0);
}

TEST_CASE("DataTextureLoader applies every field it is given", "[datatextureloader]") {
    const auto texture = applied("{\"width\":8,\"height\":8,\"data\":null,\"wrapS\":1001,\"wrapT\":1000,\"magFilter\":1006,\"minFilter\":1008,\"anisotropy\":4,\"flipY\":true,\"format\":1023,\"type\":1016,\"colorSpace\":\"srgb\",\"generateMipmaps\":true}");
    REQUIRE(texture->wrapS == 1001.0);
    REQUIRE(texture->wrapT == 1000.0);
    REQUIRE(texture->magFilter == 1006.0);
    REQUIRE(texture->minFilter == 1008.0);
    REQUIRE(texture->anisotropy == 4.0);
    REQUIRE(texture->flipY);
    REQUIRE(texture->format == 1023.0);
    REQUIRE(texture->type == 1016.0);
    REQUIRE(texture->colorSpace == "srgb");
    REQUIRE(texture->generateMipmaps);
}

TEST_CASE("DataTextureLoader preserves pixel identity and marks the source for upload", "[datatextureloader]") {
    const auto texture = std::make_shared<DataTexture>();
    DataTextureLoader loader;
    auto descriptor = JSValue::object(), plain = JSValue::array(), image = JSValue::object();
    plain.set("0", 17);
    descriptor.set("width", 1);
    descriptor.set("height", 1);
    descriptor.set("data", plain);
    loader.applyTexData(texture, descriptor);
    REQUIRE(std::get<JSValue>(texture->image.get()->data).strictEquals(plain));
    REQUIRE(texture->version == 1);
    REQUIRE(texture->source->version == 1);

    auto record = JSValue::object();
    image.set("data", record);
    descriptor.set("image", image);
    loader.applyTexData(texture, descriptor);
    REQUIRE(std::get<JSValue>(texture->image.get()->data).strictEquals(record));
    REQUIRE(texture->version == 2);
    REQUIRE(texture->source->version == 2);

    Uint8Array bytes(std::vector<std::uint8_t>{1, 2, 3, 4});
    const auto view = NativeArray_detail::wrap(bytes);
    image.set("data", view);
    loader.applyTexData(texture, descriptor);
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(texture->image.get()->data)).strictEquals(view));
    REQUIRE(texture->version == 3);
    REQUIRE(texture->source->version == 3);
}

TEST_CASE("DataTextureLoader completion keeps the receiver captured before reassignment", "[datatextureloader]") {
    using Args = std::vector<JSValue>;
    auto loader = std::make_shared<DataTextureLoader>();
    const auto original = loader->object();
    DataTextureLoader replacement;
    const auto attachParser = [](JSValue object, unsigned width) {
        object.set("parse", JSValue::function([](const JSValue&, const Args&, const Args& c) -> JSValue {
            auto result = JSValue::object();
            result.set("width", c[0]);
            result.set("height", 1);
            result.set("data", nullptr);
            return result;
        }, {width}));
    };
    attachParser(original, 1);
    attachParser(replacement.object(), 2);
    const auto owner = JSValue::hostObject(loader, loader.get(), "test.DataTextureLoader");
    const auto reassign = JSValue::function([](const JSValue&, const Args&, const Args& c) -> JSValue {
        auto owner = std::static_pointer_cast<DataTextureLoader>(c[0].hostPayload("test.DataTextureLoader"));
        *owner = DataTextureLoader::fromObject(c[1]);
        return {};
    }, {owner, replacement.object()});
    auto result = JSValue::object();
    const auto capture = JSValue::function([](const JSValue&, const Args& args, const Args& c) -> JSValue {
        auto result = c[0];
        result.set("data", args.at(1));
        return {};
    }, {result});
    const auto url = NativeBlobURL::create(Uint8Array(std::vector<std::uint8_t>{1}));
    loader->load(url, capture, reassign);
    NativeBlobURL::revoke(url);
    REQUIRE(loader->object().strictEquals(replacement.object()));
    REQUIRE(result.get("data").get("width").strictEquals(1));
}

TEST_CASE("DataTextureLoader forces the plain min filter for a numeric single mip count", "[datatextureloader]") {
    const auto texture = applied("{\"mipmaps\":[],\"minFilter\":1008,\"mipmapCount\":1}");
    REQUIRE(texture->mipmaps->empty());
    REQUIRE(texture->minFilter == LinearFilter);
    REQUIRE(applied("{\"mipmaps\":[],\"minFilter\":1008,\"mipmapCount\":\"1\"}")->minFilter == LinearMipmapLinearFilter);
}

TEST_CASE("DataTextureLoader native mip levels share each parser pixel view", "[datatextureloader]") {
    auto texture = std::make_shared<DataTexture>();
    DataTextureLoader loader;
    const auto payload = manualMipPayload();
    loader.applyTexData(texture, payload);
    REQUIRE(texture->mipmaps);
    REQUIRE(texture->mipmaps->size() == 2);
    const auto& first = *texture->mipmaps->at(0);
    const auto& second = *texture->mipmaps->at(1);
    REQUIRE(first.width == 3);
    REQUIRE(first.height == 2);
    REQUIRE(second.width == 1);
    REQUIRE(second.height == 1);
    const auto sourceMips = payload.get("mipmaps");
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(first.data)).strictEquals(sourceMips.get("0").get("data")));
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(second.data)).strictEquals(sourceMips.get("1").get("data")));
    sourceMips.get("1").get("data").set("0", 17);
    REQUIRE(std::get<Uint8Array>(second.data)[0] == 17);
    REQUIRE(texture->minFilter == LinearMipmapLinearFilter);
    REQUIRE(texture->generateMipmaps);
    REQUIRE(texture->version == 1);
    REQUIRE(texture->source->version == 1);
}

TEST_CASE("DataTextureLoader requires a parser in a subclass", "[datatextureloader]") {
    DataTextureLoader base;
    REQUIRE_THROWS_AS(base.parse(JSValue{}), JSTypeError);
}

TEST_CASE("DataTextureLoader.createDataTexture preserves the parsed image and mipmap array", "[datatextureloader]") {
    StubLoader loader;
    loader.payload = manualMipPayload();
    loader.payload.set("flipY", true);
    loader.payload.set("mipmapCount", "1");
    const auto texture = loader.createDataTexture({});
    REQUIRE(texture.instanceOf(nativeDataTextureConstructor()));
    REQUIRE(texture.get("image").strictEquals(loader.payload.get("image")));
    REQUIRE(texture.get("source").get("data").strictEquals(texture.get("image")));
    const auto mipmaps = texture.get("mipmaps");
    REQUIRE(mipmaps.strictEquals(loader.payload.get("mipmaps")));
    REQUIRE(mipmaps.get("1").get("data").strictEquals(loader.payload.get("mipmaps").get("1").get("data")));
    REQUIRE(texture.get("minFilter").strictEquals(LinearMipmapLinearFilter));
    REQUIRE(texture.get("generateMipmaps").strictEquals(true));
    REQUIRE(texture.get("flipY").strictEquals(true));
    REQUIRE(texture.get("version").strictEquals(1));
    REQUIRE(texture.get("source").get("version").strictEquals(1));
}

TEST_CASE("DataTextureLoader loads through the injected transport", "[datatextureloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    // The same dispatch fix applies here: load hands the buffer to the virtual parse on the instance.
    // The transport must be captureless, so it builds its response in place.
    FileLoader::setTransport(JSValue::function([](const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&) {
        auto headers = JSValue::object();
        headers.set("get", JSValue::function([](const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&) { return JSValue{}; }, {}, "get", 1));
        auto answer = JSValue::object();
        answer.set("status", 200.0);
        answer.set("statusText", "OK");
        answer.set("url", "https://example.com/b.bin");
        answer.set("headers", headers);
        answer.set("body", nativeArray(AnimationArray(Uint8Array(std::vector<std::uint8_t>{9}))));
        return answer;
    }, {}, "transport", 1));
    StubLoader loader;
    loader.payload = manualMipPayload();
    auto completion = JSValue::object();
    const auto onLoad = JSValue::function([](const JSValue&, const std::vector<JSValue>& args, const std::vector<JSValue>& captures) {
        auto completion = captures.at(0);
        completion.set("texture", args.at(0));
        completion.set("version", args.at(0).get("version"));
        completion.set("texData", args.at(1));
        return JSValue{};
    }, {completion});
    const auto surface = loader.load("https://example.com/b.bin", onLoad);
    FileLoader::setTransport(JSValue{});
    REQUIRE(completion.get("texture").strictEquals(surface));
    REQUIRE(completion.get("texData").strictEquals(loader.payload));
    REQUIRE(completion.get("version").strictEquals(1));
    REQUIRE(surface.get("source").get("version").strictEquals(1));
    REQUIRE(surface.get("mipmaps").strictEquals(loader.payload.get("mipmaps")));
}
