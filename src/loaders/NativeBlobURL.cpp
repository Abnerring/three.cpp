#include "loaders/NativeBlobURL.h"
#include "core/JSMap.h"
#include "math/MathUtils.h"

namespace NativeBlobURL {
namespace {
constexpr auto prefix = "blob:threecpp/";
JSMap registry() {
    static thread_local JSWeakValue cached;
    if (auto value = cached.lock(); value && value->isObject()) return JSMap(*value);
    JSMap urls;
    auto object = urls.object();
    object.retainForHeapLifetime();
    cached = JSWeakValue(object);
    return urls;
}
}
bool recognizes(std::string_view url) { return url.starts_with(prefix); }
JSValue create(const Uint8Array& bytes) {
    const auto url = std::string(prefix) + MathUtils::generateUUID();
    registry().set(url, NativeArray_detail::wrap(bytes.slice()));
    return url;
}
void revoke(const JSValue& url) { registry().remove(url); }
JSValue read(const JSValue& url) {
    const auto value = registry().get(url);
    if (value.isUndefined()) throw JSTypeError("Object URL has been revoked: " + url.toString());
    const auto array = NativeArray_detail::unwrap(value);
    return NativeArray_detail::wrap(std::get<Uint8Array>(array.storage()).slice());
}

// TextDecoder's default UTF-8 mode removes one leading BOM and replaces each
// ill-formed subsequence. The first byte outside a sequence is processed again.
std::string decodeText(std::span<const std::uint8_t> bytes) {
    std::string text;
    text.reserve(bytes.size());
    std::size_t i = bytes.size() >= 3 && bytes[0] == 0xef && bytes[1] == 0xbb && bytes[2] == 0xbf ? 3 : 0;
    while (i < bytes.size()) {
        const auto start = i;
        const int lead = bytes[i++];
        if (lead < 0x80) { text += char(lead); continue; }
        const int width = lead >= 0xc2 && lead <= 0xdf ? 2 : lead >= 0xe0 && lead <= 0xef ? 3 :
            lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
        int lower = lead == 0xe0 ? 0xa0 : lead == 0xf0 ? 0x90 : 0x80;
        int upper = lead == 0xed ? 0x9f : lead == 0xf4 ? 0x8f : 0xbf;
        while (i < bytes.size() && i - start < width && bytes[i] >= lower && bytes[i] <= upper) {
            ++i;
            lower = 0x80;
            upper = 0xbf;
        }
        if (i - start != width) text += "\xef\xbf\xbd";
        else text.append(reinterpret_cast<const char*>(bytes.data() + start), width);
    }
    return text;
}
}
