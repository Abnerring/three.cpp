#include "catch.hpp"
#include "core/JSPromise.h"
#include "core/JSRegExp.h"
#include "loaders/Cache.h"
#include "loaders/FileLoader.h"
#include "loaders/LoadingManager.h"
#include "loaders/MaterialXLoader.h"
#include "loaders/NativeBlobURL.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

// A stored ZIP made with Python zipfile. Keep the MaterialX graph visible and
// include both a NUL and a non-UTF-8 byte in the packed texture.
constexpr char archive[] =
    "\x50\x4b\x03\x04\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\xdf\x3c\x6f\xa6\xdd\x00\x00\x00\xdd\x00\x00\x00\x0a\x00\x00\x00" "paint.mtlx"
    R"(<materialx version="1.39"><nodegraph name="Paint"><image name="albedo" type="color3">)"
    R"(<input name="file" type="filename" value="tex.bin"/></image>)"
    R"(<output name="out" type="color3" nodename="albedo"/></nodegraph></materialx>)"
    "\x50\x4b\x03\x04\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\x85\x35\xdf\xc8\x04\x00\x00\x00\x04\x00\x00\x00\x07\x00\x00\x00" "tex.bin" "\x00\xff\x50\x80"
    "\x50\x4b\x01\x02\x14\x00\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\xdf\x3c\x6f\xa6\xdd\x00\x00\x00\xdd\x00\x00\x00\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x00\x00\x00\x00" "paint.mtlx"
    "\x50\x4b\x01\x02\x14\x00\x14\x00\x00\x00\x00\x00\x00\x00\x21\x00\x85\x35\xdf\xc8\x04\x00\x00\x00\x04\x00\x00\x00\x07\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x01\x05\x01\x00\x00" "tex.bin"
    "\x50\x4b\x05\x06\x00\x00\x00\x00\x02\x00\x02\x00\x6d\x00\x00\x00\x2e\x01\x00\x00\x00\x00";
static_assert(sizeof(archive) - 1 == 433);

JSValue zipBuffer() {
    std::vector<std::uint8_t> bytes(archive, archive + sizeof(archive) - 1);
    return nativeArrayBuffer(Uint8Array(bytes).buffer);
}

struct Calls {
    JSValue rows = JSValue::array();
    JSValue callback() const {
        return JSValue::function([](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto rows = captures[0];
            auto row = JSValue::array();
            for (const auto& arg : args) row.set(row.length(), arg);
            rows.set(rows.length(), row);
            return {};
        }, {rows});
    }
    auto count() const { return rows.length(); }
    JSValue at(unsigned row, unsigned column = 0) const { return rows.get(row).get(column); }
};

struct ManagerEvents {
    Calls start, progress, complete, error;
    LoadingManager manager{complete.callback(), progress.callback(), error.callback()};
    ManagerEvents() { manager.onStart = start.callback(); }

    void checkFinished(const std::string& outer, const std::string& firstEnd, const std::string& lastEnd) {
        REQUIRE(start.count() == 1);
        REQUIRE(start.at(0).strictEquals(outer));
        REQUIRE(start.at(0, 1).strictEquals(0));
        REQUIRE(start.at(0, 2).strictEquals(1));
        REQUIRE(progress.count() == 2);
        REQUIRE(progress.at(0).strictEquals(firstEnd));
        REQUIRE(progress.at(0, 1).strictEquals(1));
        REQUIRE(progress.at(0, 2).strictEquals(2));
        REQUIRE(progress.at(1).strictEquals(lastEnd));
        REQUIRE(progress.at(1, 1).strictEquals(2));
        REQUIRE(progress.at(1, 2).strictEquals(2));
        REQUIRE(complete.count() == 1);
    }
};

struct Transport {
    JSValue previous = FileLoader::transport();
    JSValue previousCacheEnabled = Cache.object().get("enabled");
    Calls requests;
    Transport(JSValue body, int status = 200) {
        auto response = JSValue::object();
        response.set("body", body);
        response.set("status", status);
        response.set("statusText", status == 200 ? "OK" : "Not Found");
        FileLoader::setTransport(JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            captures[0].call({}, {args.at(0).get("url")});
            return captures[1];
        }, {requests.callback(), response}));
        Cache.enabled = false;
    }
    ~Transport() {
        FileLoader::setTransport(previous);
        Cache.enabled = previousCacheEnabled;
    }
};

void installTextureHandler(LoadingManager& manager, const Calls& loads) {
    auto handler = JSValue::object();
    handler.set("load", loads.callback());
    manager.addHandler(createNativeRegExp("^blob:"), handler);
}

void checkPackedTexture(const JSValue& url) {
    REQUIRE(url.string().starts_with("blob:"));
    const auto data = NativeBlobURL::read(url);
    REQUIRE(data.get("length").strictEquals(4));
    REQUIRE(data.get("0").strictEquals(0));
    REQUIRE(data.get("1").strictEquals(255));
    REQUIRE(data.get("2").strictEquals(80));
    REQUIRE(data.get("3").strictEquals(128));
}

void checkWarning(const JSValue& result, const JSValue& url) {
    REQUIRE(result.get("errors").length() == 0);
    REQUIRE(result.get("log").length() == 1);
    REQUIRE(result.get("warnings").length() == 1);
    const auto warning = result.get("warnings").get("0");
    REQUIRE(warning.strictEquals(result.get("log").get("0")));
    REQUIRE(warning.get("code").strictEquals("texture-load-failed"));
    REQUIRE(warning.get("severity").strictEquals("warning"));
    REQUIRE(warning.get("nodeName").strictEquals("file"));
    REQUIRE(warning.get("message").strictEquals("Failed to load texture \"" + url.string() + "\"."));
}

void beginLoad(MaterialXLoader& loader, bool async, const std::string& path,
               const Calls& loaded, const Calls& errors, const Calls& progress) {
    if (async) {
        auto promise = loader.loadAsync(path, progress.callback());
        REQUIRE(isNativePromise(promise));
        awaitNativePromise(promise, loaded.callback(), errors.callback());
    } else {
        REQUIRE(loader.load(path, loaded.callback(), progress.callback(), errors.callback()).strictEquals(loader.object()));
    }
}
} // namespace

TEST_CASE("MaterialXLoader waits for archives' texture handlers and refreshes the public log", "[materialx-resources]") {
    const bool async = GENERATE(false, true);
    const bool textureFails = GENERATE(false, true);
    CAPTURE(async, textureFails);
    ManagerEvents events;
    Calls textures, loaded, errors, progress;
    installTextureHandler(events.manager, textures);
    Transport transport(zipBuffer());
    MaterialXLoader loader(events.manager);
    loader.setPath("assets/");

    // With no ZIP suffix, detection must go through the ArrayBuffer signature.
    const std::string url = "bundle.dat";
    beginLoad(loader, async, url, loaded, errors, progress);
    drainMicrotasks();
    REQUIRE(transport.requests.count() == 1);
    REQUIRE(transport.requests.at(0).strictEquals("assets/bundle.dat"));
    REQUIRE(progress.count() == 1);
    REQUIRE(progress.at(0).get("loaded").strictEquals(sizeof(archive) - 1));
    REQUIRE(textures.count() == 1);
    auto blob = textures.at(0);
    checkPackedTexture(blob);
    REQUIRE(loaded.count() == 0);
    REQUIRE(errors.count() == 0);
    REQUIRE(events.progress.count() == 1);
    REQUIRE(events.progress.at(0).strictEquals("assets/bundle.dat"));
    REQUIRE(events.complete.count() == 0);

    if (textureFails) textures.at(0, 3).call({}, {"texture unavailable"});
    else textures.at(0, 1).call({}, {JSValue::object()});
    drainMicrotasks();
    REQUIRE(errors.count() == 0);
    REQUIRE(loaded.count() == 1);
    auto result = loaded.at(0);
    REQUIRE(result.get("materials").get("Paint").get("colorNode").get("isNode").toBoolean());
    REQUIRE(result.get("errors").length() == 0);
    if (textureFails) checkWarning(result, blob);
    else {
        REQUIRE(result.get("warnings").length() == 0);
        REQUIRE(result.get("log").length() == 0);
    }
    REQUIRE(events.error.count() == 0);
    events.checkFinished(url, "assets/bundle.dat", url);
    loader.dispose();
    REQUIRE_THROWS_AS(NativeBlobURL::read(blob), JSTypeError);
}

TEST_CASE("MaterialXLoader balances manager counts on transport and archive failures", "[materialx-resources]") {
    const bool async = GENERATE(false, true);
    const bool transportFails = GENERATE(false, true);
    CAPTURE(async, transportFails);
    ManagerEvents events;
    Calls loaded, errors, progress;
    // Four bytes resembling a ZIP ensure that an HTTP 200 reaches the archive parser.
    Transport transport(nativeArrayBuffer(Uint8Array(std::vector<std::uint8_t>{0x50,0x4b,0x03,0x04}).buffer),
                        transportFails ? 404 : 200);
    MaterialXLoader loader(events.manager);
    loader.setPath("assets/");
    const std::string url = "broken.mtlx.zip";
    beginLoad(loader, async, url, loaded, errors, progress);
    drainMicrotasks();
    REQUIRE(transport.requests.count() == 1);
    REQUIRE(loaded.count() == 0);
    REQUIRE(errors.count() == 1);
    const auto message = errors.at(0).get("message").toString();
    REQUIRE(events.error.at(0).strictEquals(url));
    if (transportFails) {
        REQUIRE(message == "fetch for \"assets/broken.mtlx.zip\" responded with 404: Not Found");
        REQUIRE(events.error.count() == 2);
        REQUIRE(events.error.at(1).strictEquals("assets/broken.mtlx.zip"));
        REQUIRE(progress.count() == 0);
    } else {
        REQUIRE(message == "invalid zip data");
        REQUIRE(events.error.count() == 1);
        REQUIRE(progress.count() == 1);
    }
    events.checkFinished(url, url, "assets/broken.mtlx.zip");
}

TEST_CASE("MaterialXLoader parseBuffer revokes previous archive URLs and dispose revokes the last", "[materialx-resources]") {
    ManagerEvents events;
    Calls textures;
    installTextureHandler(events.manager, textures);
    MaterialXLoader loader(events.manager);

    const auto first = loader.parseBuffer(zipBuffer(), "first.mtlx.zip");
    REQUIRE(textures.count() == 1);
    const auto firstURL = textures.at(0);
    checkPackedTexture(firstURL);
    REQUIRE(first.get("warnings").length() == 0);
    textures.at(0, 3).call({}, {"unreadable"});
    drainMicrotasks();
    // parseBuffer returns the initial warning snapshot. The live log receives later entries.
    REQUIRE(first.get("warnings").length() == 0);
    REQUIRE(first.get("log").length() == 1);
    REQUIRE(first.get("log").get("0").get("code").strictEquals("texture-load-failed"));

    loader.parseBuffer(zipBuffer(), "second.mtlx.zip");
    REQUIRE(textures.count() == 2);
    const auto secondURL = textures.at(1);
    REQUIRE_FALSE(secondURL.strictEquals(firstURL));
    REQUIRE_THROWS_AS(NativeBlobURL::read(firstURL), JSTypeError);
    checkPackedTexture(secondURL);
    textures.at(1, 1).call({}, {JSValue::object()});
    drainMicrotasks();

    REQUIRE(&loader.dispose() == &loader);
    REQUIRE_THROWS_AS(NativeBlobURL::read(secondURL), JSTypeError);
    REQUIRE_NOTHROW(loader.dispose());
}
