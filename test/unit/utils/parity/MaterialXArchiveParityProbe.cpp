#include "core/JSIterator.h"
#include "core/JSJSON.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "core/NativeArray.h"
#include "loaders/FileLoader.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/ImageLoader.h"
#include "loaders/materialx/MaterialXArchive.h"

#include <iostream>

namespace {
using Array = JsonValue::Array;
using Object = JsonValue::Object;
using Args = std::vector<JSValue>;
JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}
JsonValue fingerprint(const Uint8Array& bytes) {
    std::uint32_t hash = 2166136261u;
    for (std::uint8_t v : bytes) hash = (hash ^ v) * 16777619u;
    return Array{bytes.size(), hash};
}
JsonValue fingerprint(const JSValue& bytes) {
    return fingerprint(std::get<Uint8Array>(NativeArray_detail::unwrap(bytes).storage()));
}
JSValue readURL(const JSValue& url) {
    auto output = JSValue::object();
    FileLoader().setResponseType("arraybuffer").load(url, JSValue::function(
        +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto receiver = captures[0];
            receiver.set("data", args.at(0));
            return {};
        }, {output}), {}, JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; }));
    if (!output.has("data")) throw JSTypeError("Object URL could not be read");
    return output.get("data");
}
JSValue input(const JSValue& row) {
    if (row.has("literal")) return row.get("literal");
    const auto hex = row.get("hex").string();
    std::vector<std::uint8_t> data;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        data.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(i, 2), nullptr, 16)));
    const auto mode = row.get("mode");
    if (mode.strictEquals("array")) {
        auto array = JSValue::array();
        for (auto v : data) array.set(array.length(), v);
        return array;
    }
    if (mode.strictEquals("view")) {
        data.insert(data.begin(), 0xde);
        data.push_back(0xad);
        Uint8Array padded(data);
        return NativeArray_detail::wrap(padded.subarray(1, static_cast<double>(padded.size() - 1)));
    }
    Uint8Array bytes(data);
    return mode.strictEquals("buffer") ? nativeArrayBuffer(bytes.buffer) : NativeArray_detail::wrap(bytes);
}
JsonValue failure() {
    const auto error = nativeExceptionValue(std::current_exception());
    Object fields{{"name", error.get("name").toString()}, {"message", error.get("message").toString()}};
    if (!error.get("code").isUndefined()) fields["code"] = error.get("code").toNumber();
    return Object{{"error", std::move(fields)}};
}
JsonValue run(const JSValue& row) {
    auto data = input(row);
    if (row.get("viaTransport").toBoolean()) {
        const auto transport = FileLoader::transport();
        FileLoader::setTransport(JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto response = JSValue::object();
            response.set("body", captures[0]);
            response.set("status", 200);
            return response;
        }, {data}));
        try { data = readURL("material.mtlx.zip"); }
        catch (...) { FileLoader::setTransport(transport); throw; }
        FileLoader::setTransport(transport);
    }
    Object result{{"zip", MaterialXArchive::isZipBuffer(data)}};
    if (row.get("sniffOnly").toBoolean()) return result;
    try {
        const auto archive = MaterialXArchive::readMtlxArchive(data);
        const auto files = archive.get("files");
        result["path"] = archive.get("mtlxPath").string();
        result["text"] = archive.get("text").string();
        Array listing;
        auto entries = getJSIterator(files);
        while (auto pair = stepJSIterator(entries)) listing.push_back(Array{pair->get("0").string(), fingerprint(pair->get("1"))});
        result["files"] = std::move(listing);
        const auto resolver = MaterialXArchive::createArchiveResolver(files);
        Args urls;
        Array actions;
        const auto operations = row.get("ops");
        for (unsigned i = 0; i < operations.length(); ++i) {
            auto op = operations.get(i);
            try {
                if (op.has("uri")) {
                    const auto url = call(resolver, "resolve", {op.get("uri")});
                    if (url.isNull()) { actions.push_back(nullptr); continue; }
                    const auto found = std::find_if(urls.begin(), urls.end(), [&](const auto& entry) { return url.strictEquals(entry); });
                    const auto index = static_cast<unsigned>(found - urls.begin());
                    if (found == urls.end()) urls.push_back(url);
                    actions.push_back(Array{index, fingerprint(Uint8Array(arrayBuffer(readURL(url))))});
                } else if (op.has("alive")) {
                    try { readURL(urls.at(op.get("alive").toNumber())); actions.push_back(true); }
                    catch (const JSTypeError&) { actions.push_back(false); }
                } else if (op.has("change")) {
                    auto bytes = JSMap(files).get(op.get("change"));
                    bytes.set(JSValue(0), 0x37);
                    actions.push_back("changed");
                } else if (op.has("image")) {
                    auto url = urls.at(op.get("image").toNumber());
                    const auto decoder = JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
                        auto image = JSValue::object();
                        image.set("raw", args.at(0).get("bytes"));
                        image.set("options", args.at(0).get("options"));
                        return image;
                    });
                    ImageLoader::setDecoder(decoder);
                    ImageBitmapLoader::setDecoder(decoder);
                    auto bitmap = ImageBitmapLoader().object();
                    auto options = JSValue::object();
                    const auto chain = call(bitmap, "setOptions", {options});
                    const auto image = call(bitmap, "load", {url});
                    actions.push_back(Array{fingerprint(call(ImageLoader().object(), "load", {url}).get("raw")),
                        fingerprint(image.get("raw")), chain.strictEquals(bitmap) && image.get("options").strictEquals(options)});
                    ImageLoader::setDecoder({});
                    ImageBitmapLoader::setDecoder({});
                } else {
                    call(resolver, "dispose");
                    actions.push_back("disposed");
                }
            } catch (...) { actions.push_back(failure()); }
        }
        call(resolver, "dispose");
        result["actions"] = std::move(actions);
    } catch (...) { result["failure"] = failure(); }
    return result;
}
}
int main() {
    try {
        const std::string json((std::istreambuf_iterator<char>(std::cin)), {});
        const auto rows = nativeJSONParse(json);
        Array out;
        for (unsigned i = 0; i < rows.length(); ++i) out.push_back(run(rows.get(i)));
        std::cout << JsonValue(std::move(out)).dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
