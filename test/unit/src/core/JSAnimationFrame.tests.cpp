#include "core/JSAnimationFrame.h"
#include "core/JSHostPerformance.h"
#include "core/JSJobs.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using Args = std::vector<JSValue>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue request(const JSValue& context, const JSValue& callback) {
    return context.get("requestAnimationFrame").call(context, {callback});
}

void cancel(const JSValue& context, const JSValue& handle) {
    context.get("cancelAnimationFrame").call(context, {handle});
}

void append(const JSValue& events, const JSValue& label) {
    events.get("push").call(events, {label});
}

JSValue recorder(const JSValue& events, const char* label) {
    return JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        append(captures[0], captures[1]);
        return {};
    }, {events, label});
}

void pump() {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (hasPendingHostTasks()) {
        require(std::chrono::steady_clock::now() < deadline, "Timed out waiting for frame callbacks");
        if (drainHostTasks() == 0) std::this_thread::sleep_for(1ms);
    }
}

void checkFrameBatch() {
    const auto context = createNativeAnimationFrameContext();
    const auto peer = createNativeAnimationFrameContext();
    auto state = JSValue::object();
    const auto events = JSValue::array();
    const auto canceled = recorder(events, "canceled");
    const auto nextFrame = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        require(args.size() == 1, "A native frame supplies one timestamp");
        require(args[0].toNumber() > captures[0].get("timestamp").toNumber(), "A nested request gets a later timestamp");
        append(captures[1], "next");
        return {};
    }, {state, events});
    const auto first = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        require(args.size() == 1 && args[0].type() == JSValue::Type::Number, "A frame supplies a numeric timestamp");
        const auto timestamp = args[0].toNumber();
        auto state = captures[0];
        require(std::isfinite(timestamp) && timestamp >= state.get("before").toNumber() &&
            timestamp <= nativeHostPerformanceNow(), "Frame timestamp shares the performance.now() timeline");
        state.set("timestamp", args[0]);
        append(captures[1], "first");
        cancel(captures[2], state.get("cancelDuringFrame"));
        queueHostTask(recorder(captures[1], "ordinary"));
        request(captures[2], captures[3]);
        return {};
    }, {state, events, context, nextFrame});
    const auto second = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        require(args.at(0).strictEquals(captures[0].get("timestamp")), "Callbacks in one frame share a timestamp");
        append(captures[1], "second");
        return {};
    }, {state, events});
    state.set("before", nativeHostPerformanceNow());
    cancel(context, request(context, canceled));
    request(context, first);
    state.set("cancelDuringFrame", request(context, canceled));
    request(peer, second);
    require(events.length() == 0, "Frame registration is asynchronous");
    pump();
    require(events.get("join").call(events, {","}).strictEquals("first,second,ordinary,next"),
        "Canceled callbacks stay silent and a ready task runs before the next frame");
    closeNativeAnimationFrameContext(context);
    closeNativeAnimationFrameContext(peer);
}

void checkContextLifetime() {
    const auto first = createNativeAnimationFrameContext();
    const auto peer = createNativeAnimationFrameContext();
    const auto events = JSValue::array();
    const auto closing = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        append(captures[1], "closing");
        request(captures[0], recorder(captures[1], "future"));
        closeNativeAnimationFrameContext(captures[0]);
        return {};
    }, {first, events});
    request(first, closing);
    request(first, recorder(events, "same-frame"));
    request(peer, recorder(events, "peer"));
    pump();
    require(events.get("join").call(events, {","}).strictEquals("closing,peer"),
        "Closing a context cancels its current and future callbacks while leaving its peer runnable");
    cancel(peer, request(peer, recorder(events, "last")));
    require(!hasPendingHostTasks(), "Canceling the last callback removes its host timer");
    closeNativeAnimationFrameContext(first);
    closeNativeAnimationFrameContext(peer);
}
}

int main() {
    try {
        checkFrameBatch();
        checkContextLifetime();
        std::cout << "Native animation frame batching, cancellation, fairness and context lifetime passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
