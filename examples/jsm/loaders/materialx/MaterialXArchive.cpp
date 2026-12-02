#include "loaders/materialx/MaterialXArchive.h"

#include "core/JSError.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "core/JSStringEncoding.h"
#include "loaders/NativeBlobURL.h"
#include "loaders/Zip.h"
#include "loaders/Zlib.h"

#include <algorithm>
#include <span>

namespace MaterialXArchive {
namespace {
using Bytes = std::vector<std::uint8_t>;
using Span = std::span<const std::uint8_t>;
using Args = std::vector<JSValue>;

Uint8Array byteView(const JSValue& data) {
    const auto value = NativeArray_detail::unwrap(data);
    if (const auto* bytes = std::get_if<Uint8Array>(&value.storage())) return *bytes;
    const auto view = NativeArray_detail::constructor(1).construct({data});
    return std::get<Uint8Array>(NativeArray_detail::unwrap(view).storage());
}

std::string normalize(std::string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if (path.starts_with("./")) path.erase(0, 2);
    path.erase(0, path.find_first_not_of('/'));
    return path;
}

[[noreturn]] void archiveError(std::string text, int code = -1) {
    auto error = nativeErrorConstructor().construct({std::move(text)});
    if (code >= 0) error.set("code", code);
    throw JSThrownValue(error);
}
[[noreturn]] void invalidZip() { archiveError("invalid zip data", 13); }
Span part(Span bytes, std::uint64_t offset, std::uint64_t count) {
    if (offset > bytes.size() || count > bytes.size() - offset) invalidZip();
    return bytes.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(count));
}
std::uint64_t number(Span bytes, std::size_t at, unsigned width) {
    auto field = part(bytes, at, width);
    std::uint64_t result = 0;
    for (unsigned i = 0; i < width; ++i) result |= std::uint64_t(field[i]) << (8 * i);
    return result;
}
std::string filename(Span bytes, bool utf8) {
    if (utf8) return NativeBlobURL::decodeText(bytes);
    return jsUTF8(std::u16string(bytes.begin(), bytes.end()));
}

// fflate enumerates the archive as a JS object before normalizing its keys:
// duplicate raw names overwrite their contents and numeric keys enumerate first.
JSValue unzip(const Bytes& bytes) {
    const auto end = Zip::findEndRecord(bytes);
    if (!end.found) invalidZip();
    auto files = JSValue::object();
    auto count = number(bytes, end.offset + 8, 2);
    auto directory = number(bytes, end.offset + 16, 4);
    bool zip64 = false;
    if (count && end.offset >= 20 && number(bytes, end.offset - 20, 4) == 0x07064b50) {
        const auto record = part(bytes, number(bytes, end.offset - 12, 8), 56);
        if (number(record, 0, 4) == 0x06064b50) {
            count = number(record, 32, 8);
            directory = number(record, 48, 8);
            zip64 = true;
        }
    }
    for (std::uint64_t i = 0; i < count; ++i) {
        const auto head = part(bytes, directory, 46);
        if (number(head, 0, 4) != Zip::kCentralHeader) invalidZip();
        const auto method = number(head, 10, 2);
        auto compressed = number(head, 20, 4), expanded = number(head, 24, 4), local = number(head, 42, 4);
        const auto nameSize = number(head, 28, 2), extraSize = number(head, 30, 2), commentSize = number(head, 32, 2);
        const auto name = filename(part(bytes, directory + 46, nameSize), (number(head, 8, 2) & 2048) != 0);
        auto extra = part(bytes, directory + 46 + nameSize, extraSize);
        directory += 46 + nameSize + extraSize + commentSize;
        if (zip64 && (expanded == UINT32_MAX || compressed == UINT32_MAX || local == UINT32_MAX)) {
            while (extra.size() >= 4 && number(extra, 0, 2) != 1) {
                const auto next = 4 + number(extra, 2, 2);
                if (next > extra.size()) invalidZip();
                extra = extra.subspan(static_cast<std::size_t>(next));
            }
            auto sizes = part(extra, 4, number(extra, 2, 2));
            for (auto* target : {&expanded, &compressed, &local}) {
                if (*target == UINT32_MAX) { *target = number(sizes, 0, 8); sizes = sizes.subspan(8); }
            }
        }
        const auto localHead = part(bytes, local, 30);
        if (number(localHead, 0, 4) != Zip::kLocalHeader) invalidZip();
        const auto data = part(bytes, local + 30 + number(localHead, 26, 2) + number(localHead, 28, 2), compressed);
        Bytes content(data.begin(), data.end());
        if (method == 8) {
            auto result = Zlib::inflate(content);
            if (!result.valid) {
                if (result.error == Zlib::matchError()) archiveError("invalid distance", 3);
                if (result.error == Zlib::blockTypeError()) archiveError("invalid block type", 1);
                archiveError("unexpected EOF", 0);
            }
            content = std::move(result.output);
        } else if (method != 0) {
            archiveError("unknown compression type " + std::to_string(method), 14);
        }
        files.set(name, NativeArray_detail::wrap(Uint8Array(content)));
    }
    return files;
}

[[noreturn]] void malformedURI() {
    throw JSThrownValue(nativeURIErrorConstructor().construct({"URI malformed"}));
}
std::string decodeURI(const JSValue& uri) {
    const auto text = uri.toString();
    const auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        malformedURI();
    };
    const auto octet = [&](std::size_t i) -> int {
        if (i + 2 >= text.size() || text[i] != '%') malformedURI();
        return 16 * nibble(text[i + 1]) + nibble(text[i + 2]);
    };
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] != '%') { result += text[i++]; continue; }
        const auto start = i;
        const int lead = octet(i);
        i += 3;
        if (lead < 0x80) {
            if (std::string_view(";/?:@&=+$,#").find(char(lead)) == std::string_view::npos)
                result += char(lead);
            else result.append(text, start, 3);
            continue;
        }
        const unsigned count = lead >= 0xc2 && lead <= 0xdf ? 1 : lead >= 0xe0 && lead <= 0xef ? 2 :
            lead >= 0xf0 && lead <= 0xf4 ? 3 : 0;
        if (!count) malformedURI();
        result += char(lead);
        for (unsigned n = 0; n < count; ++n, i += 3) {
            const int byte = octet(i);
            if (byte < 0x80 || byte > 0xbf) malformedURI();
            if (!n && ((lead == 0xe0 && byte < 0xa0) || (lead == 0xed && byte > 0x9f) ||
                       (lead == 0xf0 && byte < 0x90) || (lead == 0xf4 && byte > 0x8f))) malformedURI();
            result += char(byte);
        }
    }
    return result;
}

JSValue resolve(const JSValue&, const Args& args, const Args& captures) {
    const auto uri = args.empty() ? JSValue{} : args[0];
    JSMap cache(captures[1]);
    if (cache.has(uri)) return cache.get(uri);
    const auto path = normalize(decodeURI(uri));
    JSMap files(captures[0]);
    JSValue bytes;
    if (files.has(path)) bytes = files.get(path);
    else {
        auto entries = getJSIterator(files.object());
        while (const auto pair = stepJSIterator(entries)) {
            if (pair->get("0").string().ends_with(path)) {
                bytes = pair->get("1");
                closeJSIterator(entries);
                break;
            }
        }
    }
    if (!bytes.toBoolean()) return nullptr;
    const auto url = NativeBlobURL::create(byteView(bytes));
    cache.set(uri, url);
    return url;
}
}

bool isZipBuffer(const JSValue& data) {
    const auto bytes = byteView(data);
    return bytes.size() >= 4 && bytes[0] == 0x50 && bytes[1] == 0x4b;
}

JSValue readMtlxArchive(const JSValue& data) {
    const auto bytes = byteView(data);
    const auto raw = unzip(Bytes(bytes.begin(), bytes.end()));
    JSMap files;
    JSValue mtlxPath = nullptr;
    for (const auto& key : raw.ownPropertyNames()) {
        const auto normalized = normalize(key);
        files.set(normalized, raw.get(key));
        auto ext = normalized.substr(normalized.size() > 5 ? normalized.size() - 5 : 0);
        for (char& ch : ext) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        if (ext != ".mtlx") continue;
        if (!mtlxPath.isNull())
            archiveError("THREE.MaterialXLoader: Invalid .mtlx.zip package. Exactly one .mtlx file is required.");
        mtlxPath = normalized;
    }
    if (mtlxPath.isNull()) archiveError("THREE.MaterialXLoader: Invalid .mtlx.zip package. Missing .mtlx file.");
    const auto document = byteView(files.get(mtlxPath));
    auto result = JSValue::object();
    result.set("text", NativeBlobURL::decodeText(Bytes(document.begin(), document.end())));
    result.set("mtlxPath", mtlxPath);
    result.set("files", files.object());
    return result;
}

JSValue createArchiveResolver(const JSValue& files) {
    JSMap cache;
    auto result = JSValue::object();
    result.set("resolve", JSValue::function(resolve, {files, cache.object()}, "resolve", 1));
    result.set("dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        JSMap cache(captures[0]);
        auto values = getJSIterator(cache.values());
        while (auto url = stepJSIterator(values)) NativeBlobURL::revoke(*url);
        cache.clear();
        return {};
    }, {cache.object()}, "dispose", 0));
    return result;
}
} // namespace MaterialXArchive
