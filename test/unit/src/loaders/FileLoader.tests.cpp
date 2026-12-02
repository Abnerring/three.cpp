#include "catch.hpp"
#include "core/JSValue.h"
#include "loaders/Cache.h"
#include "loaders/FileLoader.h"
#include <optional>
#include <string>
#include <vector>

// Drives the ported FileLoader through the same injected transport the diagnostics program uses:
// no network, no fetch, and the request/response shape frozen in docs/HANDOFF.md item 10.
//
// Two facts about the pinned module shape these tests. Cache defines enabled as false, so the
// cache short-circuit only exists when enabled is set BEFORE the first load - enabling it
// afterwards still refetches once and only then stores the entry. And JSValue::NativeFunction is
// a plain function type rather than a std::function, so the callbacks below are non-capturing and
// keep their state in a file-scope struct.
namespace {
using Args = std::vector<JSValue>;
struct State {
    int transportCalls = 0;
    int loads = 0;
    std::string received;
    double status = 200;
    std::string statusText = "OK";
    std::string body = "hello world";
    std::optional<std::string> contentLength = "11";
    std::optional<std::string> fileSize;
    std::vector<std::string> requestedHeaders;
};
State state;
void reset() {
    state = State{};
}
JSValue headerFn(const JSValue&, const Args& args, const Args&) {
    if (args.empty()) return {};
    const auto name = args[0].toString();
    state.requestedHeaders.push_back(name);
    const auto& value = name == "X-File-Size" ? state.fileSize : state.contentLength;
    return value ? JSValue(*value) : JSValue(nullptr);
}
JSValue transportFn(const JSValue&, const Args&, const Args&) {
    state.transportCalls += 1;
    auto response = JSValue::object();
    response.set("status", state.status);
    response.set("statusText", state.statusText);
    auto headers = JSValue::object();
    headers.set("get", JSValue::function(headerFn, {}, "get", 1));
    response.set("headers", headers);
    response.set("body", state.body);
    return response;
}
JSValue onLoadFn(const JSValue&, const Args& args, const Args&) {
    state.loads += 1;
    state.received = args.empty() ? std::string{} : args[0].toString();
    return {};
}
JSValue errorFn(const JSValue&, const Args&, const Args&) { return {}; }
JSValue record(const JSValue& target, const char* key) {
    return JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        auto target = captures[0];
        target.set(captures[1], args.at(0));
        return JSValue{};
    }, {target, key});
}
// Each case starts from a live realm because Cache mutations require one.
void prepare() {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    Cache.clear();
    Cache.enabled = false;
    FileLoader::setTransport(JSValue{});
}
}

TEST_CASE("FileLoader loads through the injected transport", "[fileloader]") {
    prepare();
    reset();
    FileLoader::setTransport(JSValue::function(transportFn, {}, "transport", 1));
    FileLoader loader;
    loader.load("asset.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    INFO("loads=" << state.loads << " calls=" << state.transportCalls << " received=" << state.received);
    REQUIRE(state.loads == 1);
    REQUIRE(state.received == "hello world");
    REQUIRE(state.transportCalls == 1);
    // With the cache disabled, like the pinned default, a second load of the same url refetches.
    loader.load("asset.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    INFO("after second: loads=" << state.loads << " calls=" << state.transportCalls);
    REQUIRE(state.loads == 2);
    REQUIRE(state.transportCalls == 2);
    FileLoader::setTransport(JSValue{});
}

TEST_CASE("FileLoader reuses the cache when it is enabled before the load", "[fileloader]") {
    const auto realm = JSValue::object();
    static_cast<void>(realm);
    Cache.clear();
    Cache.enabled = true;
    reset();
    state.body = "cached body";
    FileLoader::setTransport(JSValue::function(transportFn, {}, "transport", 1));
    FileLoader loader;
    loader.load("cached.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    INFO("first: loads=" << state.loads << " calls=" << state.transportCalls);
    REQUIRE(state.transportCalls == 1);
    REQUIRE(state.loads == 1);
    // The entry is stored by the first load, so the cache answers the second one.
    loader.load("cached.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    INFO("second: loads=" << state.loads << " calls=" << state.transportCalls << " received=" << state.received);
    REQUIRE(state.loads == 2);
    REQUIRE(state.received == "cached body");
    REQUIRE(state.transportCalls == 1);
    // A different url goes back to the transport.
    loader.load("other.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    REQUIRE(state.transportCalls == 2);
    Cache.clear();
    Cache.enabled = false;
    FileLoader::setTransport(JSValue{});
}

TEST_CASE("FileLoader reports failures the way the pinned source does", "[fileloader]") {
    prepare();
    reset();
    FileLoader loader;
    REQUIRE_THROWS_AS(loader.load("missing.txt", JSValue::function(onLoadFn, {}, "onLoad", 1)),
        JSTypeError);
    state.status = 404;
    state.statusText = "Not Found";
    FileLoader::setTransport(JSValue::function(transportFn, {}, "transport", 1));
    try {
        loader.load("gone.txt", JSValue::function(onLoadFn, {}, "onLoad", 1));
        REQUIRE(false);
    } catch (const JSTypeError& error) {
        INFO("message: " << error.what());
        REQUIRE(std::string(error.what()).find("responded with 404: Not Found") != std::string::npos);
    }
    // A status of 0 counts as success, like the pinned non-http protocol case.
    state.status = 0;
    state.statusText = "";
    state.body = "zero status";
    loader.load("zero.txt", JSValue::function(onLoadFn, {}, "onLoad", 1),
        JSValue::function(errorFn, {}, "onProgress", 1), JSValue::function(errorFn, {}, "onError", 1));
    INFO("zero status received=" << state.received);
    REQUIRE(state.received == "zero status");
    // blob and document have no native counterpart, so they fail loudly.
    state.status = 200;
    state.body = "{}";
    loader.setResponseType("blob");
    REQUIRE_THROWS_AS(loader.load("blob.txt", JSValue::function(onLoadFn, {}, "onLoad", 1)), JSTypeError);
    loader.setResponseType("document");
    REQUIRE_THROWS_AS(loader.load("doc.txt", JSValue::function(onLoadFn, {}, "onLoad", 1)), JSTypeError);
    FileLoader::setTransport(JSValue{});
}

TEST_CASE("FileLoader subscriptions added during progress start at the next notification", "[fileloader]") {
    prepare();
    reset();
    FileLoader::setTransport(JSValue::function(transportFn));
    FileLoader loader;
    const auto observations = JSValue::object();
    const auto subscribeDuringProgress = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        auto observations = captures[0];
        observations.set("initialProgress", args.at(0));
        const auto loader = captures[1];
        loader.get("load").call(loader, {"shared.txt", record(observations, "lateResult"), record(observations, "lateProgress")});
        return JSValue{};
    }, {observations, loader.object()});
    loader.load("shared.txt", record(observations, "initialResult"), subscribeDuringProgress);
    REQUIRE(state.transportCalls == 1);
    REQUIRE(observations.get("initialProgress").get("loaded").strictEquals(11));
    REQUIRE_FALSE(observations.has("lateProgress"));
    REQUIRE(observations.get("initialResult").strictEquals("hello world"));
    REQUIRE(observations.get("lateResult").strictEquals("hello world"));
}

TEST_CASE("FileLoader progress uses browser header precedence and parseInt semantics", "[fileloader]") {
    prepare();
    reset();
    FileLoader::setTransport(JSValue::function(transportFn));
    FileLoader loader;
    state.body = "水🌱";
    struct Case {
        std::optional<std::string> fileSize, contentLength;
        double total;
        bool readsFallback;
    };
    const std::vector<Case> cases = {
        {std::nullopt, std::nullopt, 0, true},
        {"", "17 bytes", 17, true},
        {"0", "99", 0, false},
        {"0x12", "99", 18, false},
        {std::nullopt, "12.75", 12, true},
        {std::nullopt, "  +1e3", 1, true},
        {std::nullopt, "-2", -2, true}
    };
    for (const auto& row : cases) {
        state.fileSize = row.fileSize;
        state.contentLength = row.contentLength;
        state.requestedHeaders.clear();
        const auto observations = JSValue::object();
        loader.load("progress.txt", record(observations, "result"), record(observations, "event"));
        REQUIRE(observations.get("result").strictEquals(state.body));
        const auto event = observations.get("event");
        REQUIRE(event.get("type").strictEquals("progress"));
        REQUIRE(event.get("loaded").strictEquals(7));
        REQUIRE(event.get("total").strictEquals(row.total));
        REQUIRE(event.get("lengthComputable").strictEquals(row.total != 0));
        std::vector<std::string> expectedHeaders{"X-File-Size"};
        if (row.readsFallback) expectedHeaders.push_back("Content-Length");
        REQUIRE(state.requestedHeaders == expectedHeaders);
    }
}

TEST_CASE("FileLoader only constructs a finite ProgressEvent when a subscriber needs one", "[fileloader]") {
    prepare();
    reset();
    FileLoader::setTransport(JSValue::function(transportFn));
    FileLoader loader;
    for (const auto& malformed : {std::string("unknown"), std::string(320, '9')}) {
        state.contentLength = malformed;
        const auto observations = JSValue::object();
        loader.load("no-progress", record(observations, "result"));
        REQUIRE(observations.get("result").strictEquals(state.body));
        loader.load("with-progress", record(observations, "unexpected"), record(observations, "event"),
                    record(observations, "error"));
        REQUIRE_FALSE(observations.has("event"));
        REQUIRE_FALSE(observations.has("unexpected"));
        REQUIRE(observations.get("error").get("name").strictEquals("TypeError"));
    }
}
