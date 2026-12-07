// Differential probe for the native src/loaders/DataTextureLoader.js port.
//
// Each stdin line is one texData document. A stub parser returns it after the fixture's pixel lists
// have been converted to Uint8Array views. The probe describes the result of createDataTexture.
#include "animation/AnimationUtils.h"
#include "core/NativeArray.h"
#include "core/JsonValue.h"
#include "core/JSValue.h"
#include "loaders/DataTextureLoader.h"
#include <iostream>
#include <cstdint>
#include <string>

namespace {
class StubLoader : public DataTextureLoader {
  public:
    StubLoader() : DataTextureLoader() {}
    JSValue payload{};
    JSValue parse(JSValue buffer) override { static_cast<void>(buffer); return payload; }
};
void preparePixels(JSValue image) {
    if (!image.isObject()) return;
    const auto data = image.get("data");
    if (data.type() != JSValue::Type::Array) return;
    Uint8Array pixels(data.length());
    for (std::size_t index = 0; index < pixels.size(); ++index)
        pixels[index] = static_cast<std::uint8_t>(data.get(JSValue(index)).toNumber());
    image.set("data", NativeArray_detail::wrap(pixels));
}
JsonValue describeImage(const JSValue& image) {
    if (image.isNull() || image.isUndefined()) return nullptr;
    const auto data = image.get("data");
    JsonValue bytes;
    if (data.isObject()) {
        JsonValue::Array values;
        const auto count = static_cast<std::size_t>(data.get("length").toNumber());
        for (std::size_t index = 0; index < count; ++index)
            values.emplace_back(data.get(JSValue(index)).toNumber());
        bytes = std::move(values);
    }
    return JsonValue::Object{
        {"width", image.get("width").toJSON().value_or(JsonValue{})},
        {"height", image.get("height").toJSON().value_or(JsonValue{})},
        {"data", std::move(bytes)}};
}
JsonValue describeMipmaps(const JSValue& mipmaps) {
    if (mipmaps.isNull()) return nullptr;
    JsonValue::Array levels;
    for (std::size_t index = 0; index < mipmaps.length(); ++index)
        levels.push_back(describeImage(mipmaps.get(JSValue(index))));
    return levels;
}
}
int main() {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    std::string line;
    while (std::getline(std::cin, line)) {
        try {
            StubLoader loader;
            loader.payload = Animation_detail::parseJSON(line);
            preparePixels(loader.payload);
            preparePixels(loader.payload.get("image"));
            const auto parsedMipmaps = loader.payload.get("mipmaps");
            if (parsedMipmaps.type() == JSValue::Type::Array) {
                for (std::size_t index = 0; index < parsedMipmaps.length(); ++index)
                    preparePixels(parsedMipmaps.get(JSValue(index)));
            }
            const auto texture = loader.createDataTexture(JSValue{});
            const auto image = texture.get("image"), source = texture.get("source"), mipmaps = texture.get("mipmaps");
            std::cout << JsonValue(JsonValue::Object{
                {"wrapS", texture.get("wrapS").toNumber()},
                {"wrapT", texture.get("wrapT").toNumber()},
                {"magFilter", texture.get("magFilter").toNumber()},
                {"minFilter", texture.get("minFilter").toNumber()},
                {"anisotropy", texture.get("anisotropy").toNumber()},
                {"flipY", texture.get("flipY").toBoolean()},
                {"format", texture.get("format").toNumber()},
                {"type", texture.get("type").toNumber()},
                {"colorSpace", texture.get("colorSpace").toString()},
                {"generateMipmaps", texture.get("generateMipmaps").toBoolean()},
                {"version", texture.get("version").toNumber()},
                {"sourceVersion", source.get("version").toNumber()},
                {"image", describeImage(image)},
                {"imageAlias", image.strictEquals(loader.payload.get("image"))},
                {"sourceImageAlias", source.get("data").strictEquals(image)},
                {"mipmaps", describeMipmaps(mipmaps)},
                {"mipmapsAlias", mipmaps.strictEquals(parsedMipmaps)}}).dump() << '\n';
        } catch (const std::exception& error) {
            std::cout << JsonValue(JsonValue::Object{{"probeError", error.what()}}).dump() << '\n';
        }
    }
    return 0;
}