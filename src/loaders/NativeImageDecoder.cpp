#include "loaders/NativeImageDecoder.h"
#include "core/NativeArray.h"
#include "loaders/FileLoader.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {
using Bytes = std::vector<std::uint8_t>;
using Args = std::vector<JSValue>;
constexpr auto bitmapPixels = "NativeImage.bitmapPixels";
constexpr auto bitmapWidth = "NativeImage.bitmapWidth";
constexpr auto bitmapHeight = "NativeImage.bitmapHeight";

void requireBitmap(const JSValue& receiver) {
    if (!receiver.isObject() || !receiver.getInternalSlot(NativeImage::bitmapSlot).strictEquals(true))
        throw JSTypeError("Illegal invocation");
}

JSValue bitmapPrototype() {
    static thread_local JSWeakValue cached;
    if (const auto proto = cached.lock(); proto && proto->isObject()) return *proto;
    auto constructor = JSValue::builtinConstructor([](const JSValue&, const Args&, const Args&) -> JSValue {
        throw JSTypeError("Illegal constructor");
    }, {}, "ImageBitmap", 0);
    auto proto = constructor.get("prototype");
    for (const auto& [name, slot] : {std::pair{"width", bitmapWidth}, std::pair{"height", bitmapHeight}}) {
        JSPropertyDescriptor dimension;
        dimension.enumerable = dimension.configurable = true;
        dimension.getter = JSValue::function([](const JSValue& self, const Args&, const Args& captures) {
            requireBitmap(self);
            return self.getInternalSlot(captures[0].string());
        }, {slot}, std::string("get ") + name, 0);
        proto.defineProperty(name, dimension);
    }
    JSPropertyDescriptor close;
    close.enumerable = close.configurable = close.writable = true;
    close.value = JSValue::function([](const JSValue& receiver, const Args&, const Args&) -> JSValue {
        requireBitmap(receiver);
        auto image = receiver;
        image.setInternalSlot(bitmapPixels, {});
        image.setInternalSlot(bitmapWidth, 0);
        image.setInternalSlot(bitmapHeight, 0);
        return {};
    }, {}, "close", 0);
    proto.defineProperty("close", close);
    JSPropertyDescriptor tag;
    tag.value = "ImageBitmap";
    tag.configurable = true;
    proto.defineProperty(JSValue::wellKnownSymbol("toStringTag"), tag);
    proto.retainForHeapLifetime();
    cached = JSWeakValue(proto);
    return proto;
}

int hexDigit(std::uint8_t byte) {
    if (byte >= '0' && byte <= '9') return byte - '0';
    if (byte >= 'a' && byte <= 'f') return byte - 'a' + 10;
    if (byte >= 'A' && byte <= 'F') return byte - 'A' + 10;
    return -1;
}

std::string percentDecode(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && value.size() - i >= 3) {
            const int high = hexDigit(value[i + 1]), low = hexDigit(value[i + 2]);
            if (high >= 0 && low >= 0) {
                result.push_back(static_cast<char>(high * 16 + low));
                i += 2;
                continue;
            }
        }
        result.push_back(value[i]);
    }
    return result;
}

Bytes dataURI(std::string_view url) {
    url = url.substr(0, url.find('#'));
    const auto comma = url.find(',');
    if (comma == url.npos) throw JSTypeError("Invalid image data URI");
    auto body = percentDecode(url.substr(comma + 1));
    auto metadata = std::string(url.substr(5, comma - 5));
    std::transform(metadata.begin(), metadata.end(), metadata.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!metadata.ends_with(";base64")) return {body.begin(), body.end()};

    std::erase_if(body, [](char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f'; });
    if (body.size() % 4 == 0) {
        if (body.ends_with('=')) body.pop_back();
        if (body.ends_with('=')) body.pop_back();
    }
    if (body.size() % 4 == 1) throw JSTypeError("Invalid base64 image data");
    constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Bytes bytes;
    bytes.reserve(body.size() / 4 * 3 + 2);
    unsigned bits = 0, count = 0;
    for (const char c : body) {
        const auto digit = alphabet.find(c);
        if (digit == alphabet.npos) throw JSTypeError("Invalid base64 image data");
        bits = (bits << 6) | static_cast<unsigned>(digit);
        count += 6;
        if (count >= 8) {
            count -= 8;
            bytes.push_back(static_cast<std::uint8_t>(bits >> count));
        }
    }
    return bytes;
}

Bytes binaryBody(const JSValue& body) {
    if (body.isHostObject("three.ArrayBuffer")) {
        const Uint8Array bytes(arrayBuffer(body));
        return {bytes.begin(), bytes.end()};
    }
    const auto view = NativeArray_detail::unwrap(body);
    if (const auto* bytes = std::get_if<Uint8Array>(&view.storage()))
        return {bytes->begin(), bytes->end()};
    if (body.type() == JSValue::Type::String) {
        const auto& bytes = body.string();
        return {bytes.begin(), bytes.end()};
    }
    throw JSTypeError("Image transport must return encoded image bytes");
}

Bytes readFile(std::string_view url) {
    url = url.substr(0, url.find_first_of("?#"));
    if (url.starts_with("file://")) {
        url.remove_prefix(7);
        if (url.starts_with("localhost/")) url.remove_prefix(9);
        if (!url.starts_with('/')) throw JSTypeError("Unsupported image file URL authority");
#ifdef _WIN32
        if (url.size() >= 3 && url[2] == ':') url.remove_prefix(1);
#endif
    } else if (url.find("://") != url.npos) {
        throw JSTypeError("No image transport configured for " + std::string(url));
    }
    const auto path = percentDecode(url);
    if (path.find('\0') != path.npos) throw JSTypeError("Invalid image file path");
    const std::filesystem::path filePath(std::u8string(path.begin(), path.end()));
    std::ifstream input(filePath, std::ios::binary | std::ios::ate);
    if (!input) throw JSTypeError("Cannot open image file: " + path);
    const auto length = input.tellg();
    if (length < 0 || length > std::numeric_limits<int>::max()) throw JSTypeError("Invalid image file length");
    Bytes bytes(static_cast<size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw JSTypeError("Cannot read image file: " + path);
    return bytes;
}

Bytes readImage(const JSValue& loader, const JSValue& request) {
    const auto supplied = request.get("bytes");
    if (!supplied.isUndefined()) return binaryBody(supplied);
    const auto url = request.get("url").toString();
    if (url.starts_with("data:")) return dataURI(url);
    const auto transport = FileLoader::transport();
    if (transport.isUndefined()) return readFile(url);
    auto fetch = JSValue::object();
    fetch.set("url", url);
    fetch.set("method", "GET");
    fetch.set("headers", loader.get("requestHeader"));
    fetch.set("credentials", loader.get("crossOrigin").strictEquals("anonymous") ? "same-origin" : "include");
    auto signal = JSValue::object();
    signal.set("aborted", false);
    fetch.set("signal", signal);
    auto response = transport.call(loader, {fetch});
    const double status = response.get("status").toNumber();
    if (status != 0 && !(status >= 200 && status < 300))
        throw JSTypeError("Cannot fetch image " + url + ": " + response.get("status").toString());
    return binaryBody(response.get("body"));
}

// JPEG APP1 and PNG eXIf both carry a TIFF header. Only the orientation tag in
// IFD0 is needed; unrelated or malformed metadata does not invalidate the image.
unsigned exifOrientation(std::span<const std::uint8_t> tiff) {
    if (tiff.size() < 8) return 1;
    const bool little = tiff[0] == 'I' && tiff[1] == 'I';
    if (!little && !(tiff[0] == 'M' && tiff[1] == 'M')) return 1;
    const auto u16 = [&](size_t i) -> unsigned {
        return little ? tiff[i] | (tiff[i + 1] << 8) : (tiff[i] << 8) | tiff[i + 1];
    };
    const auto u32 = [&](size_t i) -> std::uint32_t {
        return little ? u16(i) | (u16(i + 2) << 16) : (u16(i) << 16) | u16(i + 2);
    };
    if (u16(2) != 42) return 1;
    const size_t offset = u32(4);
    if (offset < 8 || offset > tiff.size() - 2) return 1;
    const size_t count = u16(offset);
    if (count > (tiff.size() - offset - 2) / 12) return 1;
    for (size_t i = 0; i < count; ++i) {
        const size_t entry = offset + 2 + i * 12;
        if (u16(entry) == 274 && u16(entry + 2) == 3 && u32(entry + 4) == 1) {
            const auto value = u16(entry + 8);
            return value >= 1 && value <= 8 ? value : 1;
        }
    }
    return 1;
}

unsigned imageOrientation(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 8) return 1;
    if (bytes[0] == 0xff && bytes[1] == 0xd8) {
        size_t i = 2;
        while (i < bytes.size() && bytes[i] == 0xff) {
            while (i < bytes.size() && bytes[i] == 0xff) ++i;
            if (bytes.size() - i < 3) break;
            const auto marker = bytes[i++];
            if (marker == 0xda || marker == 0xd9) break;
            const size_t length = (bytes[i] << 8) | bytes[i + 1];
            if (length < 2 || length > bytes.size() - i) break;
            if (marker == 0xe1 && length >= 8 && std::memcmp(bytes.data() + i + 2, "Exif\0\0", 6) == 0)
                return exifOrientation(bytes.subspan(i + 8, length - 8));
            i += length;
        }
    } else if (std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) == 0) {
        for (size_t i = 8; bytes.size() - i >= 12;) {
            const size_t length = (size_t(bytes[i]) << 24) | (size_t(bytes[i + 1]) << 16) |
                                  (size_t(bytes[i + 2]) << 8) | bytes[i + 3];
            if (length > bytes.size() - i - 12) break;
            if (std::memcmp(bytes.data() + i + 4, "eXIf", 4) == 0)
                return exifOrientation(bytes.subspan(i + 8, length));
            i += 12 + length;
        }
    }
    return 1;
}
}

JSValue NativeImage::pixelData(const JSValue& image) {
    return image.isObject() && image.getInternalSlot(bitmapSlot).strictEquals(true)
        ? image.getInternalSlot(bitmapPixels) : image.get("data");
}

JSValue NativeImage::decode(const JSValue& loader, const JSValue& request, bool bitmap) {
    const auto bytes = readImage(loader, request);
    if (bytes.empty() || bytes.size() > std::numeric_limits<int>::max())
        throw JSTypeError("Invalid encoded image length");
    int width = 0, height = 0, components = 0;
    using Image = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
    Image decoded(stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &components,
                                        STBI_rgb_alpha), &stbi_image_free);
    if (!decoded) {
        const auto reason = stbi_failure_reason();
        throw JSTypeError(std::string("Cannot decode PNG or JPEG: ") + (reason ? reason : "invalid image"));
    }
    const auto options = request.get("options");
    const bool flip = bitmap && options.isObject() && options.get("imageOrientation").strictEquals("flipY");
    const bool premultiply = bitmap && options.isObject() && options.get("premultiplyAlpha").strictEquals("premultiply");
    if (bitmap && options.isObject() && (!options.get("resizeWidth").isUndefined() || !options.get("resizeHeight").isUndefined()))
        throw JSTypeError("Native bitmap resizing requires a custom image decoder");
    const auto orientation = imageOrientation(bytes);
    const bool transpose = orientation >= 5;
    const int outWidth = transpose ? height : width, outHeight = transpose ? width : height;
    const size_t stride = size_t(outWidth) * 4;
    Bytes pixels(stride * size_t(outHeight));
    for (int y = 0; y < outHeight; ++y) {
        const int row = flip ? outHeight - 1 - y : y;
        auto* destination = pixels.data() + size_t(y) * stride;
        if (orientation == 1) {
            std::copy_n(decoded.get() + size_t(row) * stride, stride, destination);
            continue;
        }
        for (int x = 0; x < outWidth; ++x) {
            int sx = transpose ? row : x, sy = transpose ? x : row;
            if (orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8) sx = width - 1 - sx;
            if (orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7) sy = height - 1 - sy;
            std::copy_n(decoded.get() + (size_t(sy) * width + sx) * 4, 4, destination + size_t(x) * 4);
        }
    }
    if (premultiply) {
        for (size_t i = 0; i < pixels.size(); i += 4)
            for (size_t channel = 0; channel < 3; ++channel)
                pixels[i + channel] = static_cast<std::uint8_t>((pixels[i + channel] * pixels[i + 3] + 127) / 255);
    }
    auto image = bitmap ? JSValue::object(bitmapPrototype()) : JSValue::object();
    const auto data = NativeArray_detail::wrap(Uint8Array(pixels));
    if (bitmap) {
        image.setInternalSlot(bitmapWidth, outWidth);
        image.setInternalSlot(bitmapHeight, outHeight);
        image.setInternalSlot(bitmapPixels, data);
    } else {
        image.set("width", outWidth);
        image.set("height", outHeight);
        image.set("data", data);
    }
    image.setInternalSlot(bitmapSlot, bitmap);
    image.setInternalSlot(premultipliedSlot, premultiply);
    return image;
}
