#include "core/JSAnimationFrame.h"
#include "core/JSHostPerformance.h"
#include "core/JSHostTask.h"
#include "core/JSIterator.h"
#include "core/JSJobs.h"
#include "core/JSMap.h"
#include <cmath>
#include <cstdint>
#include <exception>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
constexpr auto providerSlot = "AnimationFrame.provider";
constexpr double interval = 1000.0 / 60.0;

// A realm has one frame clock. Every outstanding request keeps its owning
// context and callback reachable through the queued host task.
JSValue frameClock() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    auto clock = JSValue::object(nullptr);
    clock.set("requests", createNativeMap());
    clock.set("lastId", 0);
    clock.set("dispatching", false);
    cached = JSWeakValue(clock);
    return clock;
}

std::vector<JSValue> requestIds(const JSMap& requests) {
    std::vector<JSValue> result;
    result.reserve(requests.size());
    const auto keys = requests.keys();
    for (;;) {
        const auto item = JSIterator::next(keys, JSIterator::Brand::Map);
        if (item.get("done").toBoolean()) return result;
        result.push_back(item.get("value"));
    }
}

void armFrame(const JSValue& clock);

JSValue dispatchFrame(const JSValue&, const Args&, const Args& captures) {
    auto clock = captures[0];
    clock.set("task", {});
    clock.set("dispatching", true);
    const auto time = nativeHostPerformanceNow();
    JSMap requests(clock.get("requests"));
    std::exception_ptr firstError;
    // Snapshot handles, not callbacks: cancelAnimationFrame can remove a later
    // callback during this very frame. Requests made this frame run next time.
    for (const auto& id : requestIds(requests)) {
        const auto request = requests.get(id);
        if (request.isUndefined()) continue;
        requests.remove(id);
        try { request.get("callback").call(request.get("context"), {time}); }
        catch (...) { if (!firstError) firstError = std::current_exception(); }
        try { drainMicrotasks(); }
        catch (...) { if (!firstError) firstError = std::current_exception(); }
    }
    clock.set("dispatching", false);
    armFrame(clock);
    if (firstError) std::rethrow_exception(firstError);
    return {};
}

void armFrame(const JSValue& clock) {
    if (clock.get("dispatching").toBoolean() || !clock.get("task").isUndefined() ||
        JSMap(clock.get("requests")).size() == 0) return;
    const auto task = JSValue::function(dispatchFrame, {clock});
    // Always wait for the next refresh deadline, skipping missed frames after
    // slow callbacks. The host loop remains available for input and GPU reads.
    const double delay = interval - std::fmod(nativeHostPerformanceNow(), interval);
    queueHostTask(task, delay);
    auto state = clock;
    state.set("task", task);
}

void disarmIfEmpty(JSValue clock) {
    const auto task = clock.get("task");
    if (!task.isUndefined() && JSMap(clock.get("requests")).size() == 0) {
        cancelHostTask(task);
        clock.set("task", {});
    }
}

JSValue provider(const JSValue& context) {
    const auto clock = context.getInternalSlot(providerSlot);
    if (!clock.isObject()) throw JSTypeError("Illegal animation frame receiver");
    return clock;
}

JSValue requestFrame(const JSValue& context, const Args& args, const Args&) {
    auto clock = provider(context);
    if (args.empty() || !args[0].isCallable()) throw JSTypeError("Animation frame callback must be callable");
    if (context.getInternalSlot("closed").toBoolean()) return 0;
    JSMap requests(clock.get("requests"));
    auto id = static_cast<std::uint32_t>(clock.get("lastId").number());
    do { ++id; } while (id == 0 || requests.has(id));
    clock.set("lastId", id);
    auto request = JSValue::object(nullptr);
    request.set("context", context);
    request.set("callback", args[0]);
    requests.set(id, request);
    armFrame(clock);
    return id;
}

JSValue cancelFrame(const JSValue& context, const Args& args, const Args&) {
    auto clock = provider(context);
    const double number = args.empty() ? 0.0 : args[0].toNumber();
    // Web IDL unsigned long.
    double id = std::isfinite(number) ? std::fmod(std::trunc(number), 4294967296.0) : 0.0;
    if (id < 0) id += 4294967296.0;
    JSMap requests(clock.get("requests"));
    const auto request = requests.get(id);
    if (!request.isUndefined() && request.get("context").strictEquals(context)) {
        requests.remove(id);
        disarmIfEmpty(clock);
    }
    return {};
}
}

JSValue createNativeAnimationFrameContext() {
    auto context = JSValue::object();
    context.setInternalSlot(providerSlot, frameClock());
    context.set("requestAnimationFrame", JSValue::function(requestFrame, {}, "requestAnimationFrame", 1));
    context.set("cancelAnimationFrame", JSValue::function(cancelFrame, {}, "cancelAnimationFrame", 1));
    return context;
}

void closeNativeAnimationFrameContext(const JSValue& context) {
    if (!context.isObject()) return;
    const auto clock = context.getInternalSlot(providerSlot);
    if (!clock.isObject()) return;
    auto target = context;
    target.setInternalSlot("closed", true);
    JSMap requests(clock.get("requests"));
    for (const auto& id : requestIds(requests))
        if (requests.get(id).get("context").strictEquals(context)) requests.remove(id);
    disarmIfEmpty(clock);
}
