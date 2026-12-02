#pragma once
#include "core/NativeArray.h"
#include "loaders/Cache.h"
#include "loaders/FileLoader.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/ImageLoader.h"
#include "loaders/NativeImageDecoder.h"

namespace NativeImageFixtures {
// A 1x2 RGBA PNG. Its pixels are (100,150,200,128) and (80,60,40,0).
inline constexpr auto pngURI = "data:image/png;base64,"
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAACCAYAAACZgbYnAAAAEklEQVR4nGNImXaigSHARoMBABL6AvebLvZUAAAAAElFTkSuQmCC";
inline Uint8Array pngBytes() {
    return {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,1,0,0,0,2,8,6,0,0,0,153,129,
            182,39,0,0,0,18,73,68,65,84,120,156,99,72,153,118,162,129,33,192,70,131,1,0,18,250,2,
            247,155,46,246,84,0,0,0,0,73,69,78,68,174,66,96,130};
}
inline std::vector<std::uint8_t> pixels(const JSValue& image) {
    const auto data = NativeArray_detail::unwrap(NativeImage::pixelData(image));
    const auto& bytes = std::get<Uint8Array>(data.storage());
    return {bytes.begin(), bytes.end()};
}
struct NativeHost {
    JSValue realm = JSValue::object(), cache = Cache.object(), enabled = cache.get("enabled"), files = cache.get("files");
    JSValue image = ImageLoader::decoder(), bitmap = ImageBitmapLoader::decoder(), transport = FileLoader::transport();
    NativeHost() {
        cache.set("enabled", false);
        Cache.clear();
        ImageLoader::setDecoder({});
        ImageBitmapLoader::setDecoder({});
        FileLoader::setTransport({});
    }
    ~NativeHost() {
        cache.set("enabled", enabled);
        cache.set("files", files);
        ImageLoader::setDecoder(image);
        ImageBitmapLoader::setDecoder(bitmap);
        FileLoader::setTransport(transport);
    }
};
}
