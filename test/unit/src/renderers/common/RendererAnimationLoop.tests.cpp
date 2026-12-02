#include "cameras/OrthographicCamera.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "core/RenderTarget.h"
#include "math/Color.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"

#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using Args = std::vector<JSValue>;
using namespace std::chrono_literals;

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void record(const JSValue& trace, const Args& fields) {
    auto entry = JSValue::array();
    for (const auto& value : fields) entry.set(entry.length(), value);
    call(trace, "push", {entry});
}

JSValue observe(JSValue promise) {
    auto result = JSValue::object();
    auto listener = [&](const char* key) {
        return JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto result = captures[0];
            result.set(captures[1], args.at(0));
            return {};
        }, {result, key});
    };
    awaitNativePromise(promise, listener("value"), listener("error"));
    return result;
}

template<class Predicate> void pumpUntil(Predicate done) {
    const auto deadline = std::chrono::steady_clock::now() + 8s;
    while (!done()) {
        if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Timed out waiting for an animation or readback");
        if (!drainMicrotasks() && !drainHostTasks()) std::this_thread::sleep_for(1ms);
    }
}

JSValue awaitResult(JSValue promise) {
    const auto result = observe(promise);
    pumpUntil([&] { return result.has("value") || result.has("error"); });
    if (result.has("error")) throw std::runtime_error(result.get("error").toString());
    return result.get("value");
}

JSValue probe() {
    WebGPURenderer renderer(VulkanRendererParameters{8, 8});
    auto runtime = renderer.object(), trace = JSValue::array();
    record(trace, {"arity", runtime.get("getAnimationLoop").get("length"), runtime.get("setAnimationLoop").get("length")});
    try { renderer.getAnimationLoop(); }
    catch (...) { record(trace, {"cold getter", nativeExceptionValue(std::current_exception()).get("name")}); }
    const auto gate = createNativePromiseCapability();
    runtime.set("init", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
        record(c[0], {"init", self.strictEquals(c[1])});
        return c[2];
    }, {trace, runtime, gate.promise}));
    auto noop = +[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; };
    const auto first = JSValue::function(noop), second = JSValue::function(noop);
    const auto a = renderer.setAnimationLoop(first), b = call(runtime, "setAnimationLoop", {second});
    record(trace, {"pending", isNativePromise(a), !a.strictEquals(b)});
    drainMicrotasks();
    auto manager = JSValue::object();
    manager.set("current", nullptr);
    manager.set("getAnimationLoop", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
        record(c[0], {"get", self.strictEquals(c[1])});
        return self.get("current");
    }, {trace, manager}));
    manager.set("setAnimationLoop", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& c) -> JSValue {
        auto self = receiver;
        const auto callback = args.at(0);
        const auto name = callback.strictEquals(c[2]) ? "first" : callback.strictEquals(c[3]) ? "second" : callback.toString();
        record(c[0], {"set", self.strictEquals(c[1]), name});
        self.set("current", callback);
        return 42;
    }, {trace, manager, first, second}));
    runtime.set("_animation", manager);
    runtime.set("_initialized", true);
    gate.resolve.call({}, {runtime});
    const auto resultA = awaitResult(a), resultB = awaitResult(b);
    record(trace, {"ready", resultA.isUndefined(), resultB.isUndefined(), renderer.getAnimationLoop().strictEquals(second)});
    const auto cleared = renderer.setAnimationLoop(nullptr);
    const auto immediate = renderer.getAnimationLoop().isNull();
    record(trace, {"cleared immediately", immediate, awaitResult(cleared).isUndefined()});
    const auto omitted = call(runtime, "setAnimationLoop");
    const bool sawUndefined = renderer.getAnimationLoop().isUndefined();
    record(trace, {"omitted", sawUndefined, awaitResult(omitted).isUndefined()});
    auto reason = JSValue::object();
    manager.set("setAnimationLoop", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
        record(c[0], {"manager throw", self.strictEquals(c[1])});
        throw JSThrownValue(c[2]);
    }, {trace, manager, reason}));
    const auto rejectedManager = observe(renderer.setAnimationLoop(first));
    drainMicrotasks();
    record(trace, {"manager rejection", rejectedManager.get("error").strictEquals(reason)});
    runtime.set("_initialized", false);
    runtime.set("init", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
        record(c[0], {"init rejects", self.strictEquals(c[1])});
        return rejectNativePromise(c[2]);
    }, {trace, runtime, reason}));
    const auto rejectedInit = observe(renderer.setAnimationLoop(first));
    drainMicrotasks();
    record(trace, {"init rejection", rejectedInit.get("error").strictEquals(reason)});
    return trace;
}

JSValue frameProvider() {
    auto provider = JSValue::object();
    provider.set("requests", 0);
    provider.set("pending", JSValue::object(nullptr));
    provider.set("invalidCancel", false);
    provider.set("requestAnimationFrame", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        auto provider = self;
        const auto id = provider.get("requests").toNumber() + 1;
        provider.set("requests", id);
        provider.get("pending").set(JSValue(id), args.at(0));
        return id;
    }));
    provider.set("cancelAnimationFrame", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        auto pending = self.get("pending");
        const auto id = args.at(0);
        if (!pending.hasOwn(id)) {
            auto provider = self;
            provider.set("invalidCancel", true);
        }
        pending.erase(id);
        return {};
    }));
    return provider;
}

void testExternalFrameProvider(VulkanRenderer& backend) {
    auto provider = frameProvider(), next = frameProvider();
    const auto unrelated = JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; });
    // Both providers allocate their own numeric handles. These belong to another caller.
    call(next, "requestAnimationFrame", {unrelated});
    call(next, "requestAnimationFrame", {unrelated});
    nativeGlobalObject().set("self", provider);
    {
        WebGPURenderer scoped(backend);
        const auto xrFrame = JSValue::object();
        auto seen = JSValue::object();
        const auto loop = JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            auto result = c[0];
            result.set("time", args.at(0));
            result.set("frame", args.at(1));
            return {};
        }, {seen});
        awaitResult(scoped.setAnimationLoop(loop));
        check(provider.get("requests").strictEquals(1), "Renderer must schedule its first frame on the supplied provider");
        auto pending = provider.get("pending");
        const auto frame = pending.get(JSValue(1));
        pending.erase(JSValue(1)); // Delivered requests are one-shot.
        frame.call(provider, {12.5, xrFrame});
        check(provider.get("requests").strictEquals(2), "Provider frame schedules a new request");
        check(seen.get("time").strictEquals(12.5) && seen.get("frame").strictEquals(xrFrame),
              "External frame time and XR frame identity must reach the callback");
        const auto animation = scoped.object().get("_animation");
        call(animation, "setContext", {next});
        call(animation, "start");
        call(animation, "start");
        check(next.get("pending").hasOwn(JSValue(3)) && next.get("pending").hasOwn(JSValue(4)),
              "Separate starts must retain separate pending callbacks");
    }
    nativeGlobalObject().erase("self");
    check(!provider.get("pending").hasOwn(JSValue(2)) && !provider.get("invalidCancel").toBoolean(),
          "Destruction must cancel only the pending frame on the original provider");
    const auto pending = next.get("pending");
    check(!pending.hasOwn(JSValue(3)) && !pending.hasOwn(JSValue(4)) && !next.get("invalidCancel").toBoolean(),
          "Destruction must cancel every frame started on the new provider");
    check(pending.get(JSValue(1)).strictEquals(unrelated) && pending.get(JSValue(2)).strictEquals(unrelated),
          "Matching handle numbers on another provider belong to that provider's caller");
}

void pixels(bool validation) {
    check(nativeGlobalObject().get("self").isUndefined(), "Test requires the native frame host");
    WebGPURenderer renderer(VulkanRendererParameters{8, 8, validation});
    auto runtime = renderer.object(), state = JSValue::object();
    auto scene = nativeSceneConstructor().construct();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    const auto target = nativeRenderTargetConstructor().construct({8, 8});
    state.set("count", 0);
    renderer.setRenderTarget(target);
    const auto loop = JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto runtime = c[0];
        auto state = c[1], scene = c[2];
        const auto count = state.get("count").toNumber() + 1;
        check(self.strictEquals(runtime.get("_animation")), "Frame callback receiver is the animation manager");
        check(args.size() == 2 && args[1].isUndefined(), "Native frame callback receives timestamp and undefined XR frame");
        const auto time = args[0].toNumber();
        check(std::isfinite(time) && time >= 0 && (count == 1 || time > state.get("time").toNumber()),
              "Native frame timestamps must increase");
        check(runtime.get("_initialized").strictEquals(true), "Renderer must be initialized before the first callback");
        const auto info = runtime.get("info");
        check(info.get("frame").strictEquals(runtime.get("_nodes").get("nodeFrame").get("frameId")), "Node and renderer frame IDs diverged");
        check(info.get("render").get("frameCalls").strictEquals(0), "Each user frame starts with reset render counters");
        scene.set("background", nativeColorConstructor().construct({count == 1 ? 0xff0000 : 0x00ff00}));
        call(runtime, "render", {scene, c[3]});
        check(info.get("render").get("frameCalls").strictEquals(1), "Frame draw must be counted");
        const auto read = call(runtime, "readRenderTargetPixelsAsync", {c[4], 4, 4, 1, 1});
        state.set(count == 1 ? "red" : "green", read);
        state.set("time", time);
        state.set("count", count);
        if (count == 2) call(runtime, "setAnimationLoop", {nullptr});
        return {};
    }, {runtime, state, scene, camera, target});
    const auto installed = renderer.setAnimationLoop(loop);
    check(awaitResult(installed).isUndefined(), "Animation setter promise must resolve to undefined");
    check(renderer.getAnimationLoop().strictEquals(loop), "First frame should have scheduled the application callback");
    check(renderer.info.get("frame").strictEquals(1), "Initialization runs one frame before installing the application callback");
    check(renderer.vulkanBackend().getInfo().validationEnabled || !validation, "Validation was requested but not enabled");
    pumpUntil([&] { return state.get("count").strictEquals(2); });
    check(renderer.getAnimationLoop().isNull(), "Callback can unset itself during a frame");
    for (const char* key : {"red", "green"}) {
        const auto pixel = awaitResult(state.get(key));
        const std::array channels{key[0] == 'r' ? 255 : 0, key[0] == 'g' ? 255 : 0, 0, 255};
        for (unsigned i = 0; i < channels.size(); ++i)
            check(pixel.get(JSValue(i)).strictEquals(channels[i]), "GPU pixel differs from the frame submitted by its callback");
    }
    const auto frame = renderer.info.get("frame").toNumber();
    pumpUntil([&] { return renderer.info.get("frame").toNumber() > frame; });
    check(state.get("count").strictEquals(2), "Clearing a user callback must allow internal frames to continue");
    testExternalFrameProvider(renderer.vulkanBackend());
    for (const auto& message : renderer.vulkanBackend().getValidationMessages()) throw std::runtime_error(message);
    awaitResult(renderer.dispose());
    const auto stopped = renderer.info.get("frame");
    auto barrier = createNativePromiseCapability();
    queueHostTask(barrier.resolve, 60);
    awaitResult(barrier.promise);
    check(renderer.info.get("frame").strictEquals(stopped) && state.get("count").strictEquals(2),
          "Disposal must cancel internal frames and user callbacks");
}
}

int main(int argc, char** argv) {
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--gpu") {
            pixels(argc > 2 && std::string_view(argv[2]) == "--validation");
            std::cout << "Native animation frames rendered red and green; cancellation passed\n";
        } else {
            std::cout << probe().toJSON()->dump() << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
