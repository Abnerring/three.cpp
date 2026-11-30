#include "cameras/OrthographicCamera.h"
#include "core/JSGlobal.h"
#include "core/JSJobs.h"
#include "core/JSPromise.h"
#include "core/NativeArray.h"
#include "core/RenderTarget.h"
#include "geometries/PlaneGeometry.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "nodes/accessors/StorageBufferNode.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/core/IndexNode.h"
#include "nodes/tsl/TSLBase.h"
#include "objects/Mesh.h"
#include "renderers/common/ReadbackBuffer.h"
#include "renderers/common/StorageBufferAttribute.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "scenes/Scene.h"
#include "textures/DataTexture.h"
#include "textures/DepthTexture.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
constexpr std::size_t storageCount = 16;
constexpr std::size_t initialCount = 10;
constexpr std::size_t reducedCount = 5;

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue observe(const JSValue& promise) {
    require(isNativePromise(promise), "Expected a native promise");
    auto outcome = JSValue::object();
    awaitNativePromise(promise, JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("status", "fulfilled");
        state.set("value", args.at(0));
        return {};
    }, {outcome}), JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("status", "rejected");
        state.set("value", args.at(0));
        return {};
    }, {outcome}));
    return outcome;
}

void settle(const JSValue& outcome) {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!outcome.has("status")) {
        require(std::chrono::steady_clock::now() < deadline, "Timed out waiting for the native GPU promise");
        if (hasPendingMicrotasks() && drainMicrotasks() != 0) continue;
        if (hasPendingHostTasks() && drainHostTasks() != 0) continue;
        std::this_thread::sleep_for(1ms);
    }
}

JSValue await(const JSValue& promise) {
    const auto outcome = observe(promise);
    settle(outcome);
    if (outcome.get("status").strictEquals("rejected")) {
        const auto reason = outcome.get("value");
        const auto message = reason.isObject() ? reason.get("message") : reason;
        throw std::runtime_error("Promise rejected with " + message.toString());
    }
    return outcome.get("value");
}

JSValue expectRejected(const JSValue& promise, const char* message) {
    const auto outcome = observe(promise);
    settle(outcome);
    require(outcome.get("status").strictEquals("rejected"), message);
    return outcome.get("value");
}

JSValue makeIncrementKernel(const JSValue& attribute) {
    const auto tsl = nativeTSLBase();
    const auto storage = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "uint", storageCount});
    const auto index = nativeIndexNodeBinding("instanceIndex");
    const auto one = tsl.get("uint").call({}, {1});
    const auto fn = tsl.get("Fn").call({}, {JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto element = call(captures[0], "element", {captures[1]});
            call(element, "assign", {call(element, "add", {captures[2]})});
            return {};
        }, {storage, index, one})});
    auto workgroupSize = JSValue::array();
    call(workgroupSize, "push", {8});
    return call(fn.call(), "compute", {initialCount, workgroupSize});
}

void expectStorage(WebGPURenderer& renderer, const JSValue& attribute, bool secondDispatch) {
    const auto buffer = await(renderer.getArrayBufferAsync(attribute));
    require(buffer.get("byteLength").strictEquals(storageCount * sizeof(std::uint32_t)),
            "Unexpected readback size");
    const auto values = nativeGlobalBinding("Uint32Array").construct({buffer});
    for (std::size_t index = 0; index < storageCount; ++index) {
        const auto expected = 1000 + index + (index < initialCount ? 1 : 0) +
            (secondDispatch && index < reducedCount ? 1 : 0);
        if (!values.get(JSValue(index)).strictEquals(expected)) {
            throw std::runtime_error("GPU storage element " + std::to_string(index) + " expected " +
                std::to_string(expected) + ", got " + values.get(JSValue(index)).toString());
        }
    }
}

void expectDetached(const JSValue& buffer, const JSValue& view) {
    require(buffer.get("byteLength").strictEquals(0), "Old mapped ArrayBuffer still exposes bytes");
    require(view.get("length").strictEquals(0) && view.get("byteLength").strictEquals(0) &&
                view.get("0").isUndefined(),
            "Old mapped Uint32Array still exposes elements");
}

void expectReadbackBuffer(WebGPURenderer& renderer, const JSValue& attribute) {
    ReadbackBuffer readback(16);
    auto target = readback.object();
    const auto memory = renderer.object().get("info").get("memory");
    const double baseTotal = memory.get("total").toNumber();
    const auto expectMemory = [&](int buffers, int bytes) {
        require(memory.get("readbackBuffers").strictEquals(buffers) &&
                    memory.get("readbackBuffersSize").strictEquals(bytes) &&
                    memory.get("total").strictEquals(baseTotal + bytes),
                "Renderer memory counters differ from the active ReadbackBuffer allocation");
    };
    expectMemory(0, 0);
    require(target.get("buffer").isNull(), "ReadbackBuffer starts unmapped");
    expectRejected(renderer.getArrayBufferAsync(attribute, target, 2, 4), "Readback accepted an unaligned offset");
    expectRejected(renderer.getArrayBufferAsync(attribute, target, 0, 6), "Readback accepted an unaligned count");
    require(await(renderer.getArrayBufferAsync(attribute, target, 8, 8)).strictEquals(target),
            "Mapped readback did not resolve to the supplied ReadbackBuffer");
    expectMemory(1, 16);

    const auto uints = nativeGlobalBinding("Uint32Array");
    const auto firstBuffer = target.get("buffer");
    const auto firstView = uints.construct({firstBuffer});
    require(firstView.get("length").strictEquals(2) && firstView.get("0").strictEquals(1004) &&
                firstView.get("1").strictEquals(1005),
            "First mapped segment has incorrect length or words");
    expectRejected(renderer.getArrayBufferAsync(attribute, target, 0, 4), "Readback was allowed while still mapped");
    require(target.get("buffer").strictEquals(firstBuffer) && firstView.get("0").strictEquals(1004),
            "Rejected readback disturbed the current mapping");

    readback.release();
    require(target.get("buffer").isNull(), "release() did not clear the ReadbackBuffer");
    expectDetached(firstBuffer, firstView);
    expectMemory(1, 16);

    // The fixed backend reads maxByteLength when allocating the staging buffer.
    // A released allocation is reused, even if that property changes before the next map.
    target.set("maxByteLength", 4);
    constexpr std::size_t storageBytes = storageCount * sizeof(std::uint32_t);
    require(await(renderer.getArrayBufferAsync(attribute, target, storageBytes - 12)).strictEquals(target),
            "The ReadbackBuffer did not remap with the default count");
    expectMemory(1, 16);
    const auto secondBuffer = target.get("buffer");
    const auto secondView = uints.construct({secondBuffer});
    require(!secondBuffer.strictEquals(firstBuffer) && secondView.get("length").strictEquals(3) &&
                secondView.get("0").strictEquals(1013) && secondView.get("2").strictEquals(1015),
            "Cached allocation did not return the remaining words in a fresh mapping");
    expectDetached(firstBuffer, firstView);

    readback.dispose();
    require(target.get("buffer").isNull(), "dispose() did not clear the ReadbackBuffer");
    expectDetached(secondBuffer, secondView);
    expectMemory(0, 0);
    expectRejected(renderer.getArrayBufferAsync(attribute, target, 0, 8),
                   "Readback exceeded the reduced capacity after dispose()");
    readback.dispose();
    expectRejected(renderer.getArrayBufferAsync(attribute, target, storageBytes, 4),
                   "Readback exceeded the storage buffer length");
    readback.dispose();

    require(await(renderer.getArrayBufferAsync(attribute, target, storageBytes - 4, 4)).strictEquals(target),
            "ReadbackBuffer did not allocate again after dispose()");
    expectMemory(1, 4);
    const auto finalView = uints.construct({target.get("buffer")});
    require(finalView.get("length").strictEquals(1) && finalView.get("0").strictEquals(1015),
            "ReadbackBuffer did not return a word at the end of the storage buffer");
    readback.dispose();

    for (const bool dispose : {false, true}) {
        const auto pending = observe(renderer.getArrayBufferAsync(attribute, target, 0, 4));
        drainMicrotasks();
        require(!pending.has("status") && target.get("buffer").isNull(),
                "GPU readback should still be pending before the host task runs");

        if (dispose) readback.dispose();
        else readback.release();
        require(target.get("buffer").isNull(), "Canceling a pending readback exposed a mapping");
        const auto remap = renderer.getArrayBufferAsync(attribute, target, 4, 4);
        settle(pending);
        require(pending.get("status").strictEquals("rejected"),
                dispose ? "dispose() did not cancel a pending readback" : "release() did not cancel a pending readback");
        require(await(remap).strictEquals(target), "ReadbackBuffer did not remap after cancellation");
        const auto remapped = uints.construct({target.get("buffer")});
        require(remapped.get("length").strictEquals(1) && remapped.get("0").strictEquals(1003),
                "A canceled readback disturbed the new mapping");
        readback.release();
    }
    readback.dispose();
    expectMemory(0, 0);
}

void expectReadbackSubmissionOrder(WebGPURenderer& renderer, const JSValue& attribute, const JSValue& compute) {
    constexpr auto wordBytes = sizeof(std::uint32_t);
    const auto beforeWrite = renderer.getArrayBufferAsync(attribute, nullptr, 0, wordBytes);
    renderer.compute(compute);
    const auto afterWrite = renderer.getArrayBufferAsync(attribute, nullptr, 0, wordBytes);

    const auto uints = nativeGlobalBinding("Uint32Array");
    const auto before = uints.construct({await(beforeWrite)});
    const auto after = uints.construct({await(afterWrite)});
    require(before.get("0").strictEquals(1002), "The earlier copy saw the later compute write");
    require(after.get("0").strictEquals(1003), "The later copy missed the compute write");
}

void expectReadbackAllocationReentry(WebGPURenderer& renderer, const JSValue& attribute) {
    ReadbackBuffer readback(8);
    auto target = readback.object();
    // Register memory accounting without allocating a staging buffer.
    expectRejected(renderer.getArrayBufferAsync(attribute, target, 2, 4), "Unaligned readback offset was accepted");
    const auto state = JSValue::object();
    JSPropertyDescriptor descriptor;
    descriptor.configurable = true;
    descriptor.getter = JSValue::function(+[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
        auto target = receiver;
        JSPropertyDescriptor capacity;
        capacity.value = 8;
        capacity.writable = capacity.enumerable = capacity.configurable = true;
        target.defineProperty("maxByteLength", capacity);
        call(target, "dispose");
        auto state = captures[2];
        state.set("nested", call(captures[0], "getArrayBufferAsync", {captures[1], target, 4, 4}));
        return 8;
    }, {renderer.object(), attribute, state});
    target.defineProperty("maxByteLength", descriptor);

    expectRejected(renderer.getArrayBufferAsync(attribute, target, 0, 4),
                   "A readback disposed during allocation completed");
    require(await(state.get("nested")).strictEquals(target), "Readback allocation reentry did not return the target");
    const auto buffer = target.get("buffer");
    const auto words = nativeGlobalBinding("Uint32Array").construct({buffer});
    require(words.get("length").strictEquals(1) && words.get("0").strictEquals(1003),
            "The canceled allocation disturbed the nested mapping");
    readback.release();
    require(target.get("buffer").isNull(), "release() did not clear the nested mapping");
    expectDetached(buffer, words);
    readback.dispose();
}

void expectDetachedReadbackTarget(WebGPURenderer& renderer, const JSValue& attribute) {
    const auto buffer = nativeArrayBufferConstructor().construct({4});
    const auto pending = renderer.getArrayBufferAsync(attribute, buffer, 0, 4);
    detachArrayBuffer(buffer);
    const auto reason = expectRejected(pending, "Readback completed after the target detached");
    require(reason.get("name").strictEquals("TypeError"), "A detached target must reject with TypeError");
    const auto emptyReason = expectRejected(renderer.getArrayBufferAsync(attribute, buffer, 0, 0),
                                            "An empty readback completed into a detached target");
    require(emptyReason.get("name").strictEquals("TypeError"), "An empty readback still requires an attached target");
}

void expectTextureGather(WebGPURenderer& renderer) {
    const auto tsl = nativeTSLBase();
    const auto texture = nativeTextureNodeBinding("texture");
    const auto center = tsl.get("vec2").call({}, {.5, .5});
    const auto floats = nativeGlobalBinding("Float32Array");
    const auto attribute = nativeStorageBufferAttributeConstructor().construct({1, 4, floats});
    const auto output = nativeStorageBufferNodeBinding("storage").call({}, {attribute, "vec4", 1});

    const auto expectGather = [&](const JSValue& node, const std::array<double, 4>& expected, const char* label) {
        const auto fn = tsl.get("Fn").call({}, {JSValue::function(
            +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                call(call(captures[0], "element", {0}), "assign", {captures[1]});
                return {};
            }, {output, node})});
        renderer.compute(call(fn.call(), "compute", {1}));
        const auto values = floats.construct({await(renderer.getArrayBufferAsync(attribute))});
        require(values.get("length").strictEquals(4), "Unexpected compute gather result length");
        for (std::size_t i = 0; i < expected.size(); ++i) {
            const double actual = values.get(JSValue(i)).toNumber();
            if (!(std::abs(actual - expected[i]) <= 1e-6)) {
                throw std::runtime_error(std::string(label) + " component " + std::to_string(i) +
                    " expected " + std::to_string(expected[i]) + ", got " + std::to_string(actual));
            }
        }
    };

    auto bytes = nativeGlobalBinding("Uint8Array").construct({16});
    const std::array<int, 4> greens{16, 80, 112, 176};
    for (std::size_t i = 0; i < greens.size(); ++i) bytes.set(JSValue(i * 4 + 1), greens[i]);
    auto color = nativeDataTextureConstructor().construct({bytes, 2, 2});
    color.set("needsUpdate", true);
    const auto colorGather = call(texture.call({}, {color, center}), "gather", {1});
    expectGather(colorGather, {112. / 255., 176. / 255., 80. / 255., 16. / 255.}, "Nearest RGBA8 compute gather");

    auto depth = nativeDepthTextureConstructor().construct({2, 2, FloatType});
    depth.set("compareFunction", LessEqualCompare);
    auto options = JSValue::object();
    options.set("depthTexture", depth);
    const auto target = nativeRenderTargetConstructor().construct({2, 2, options});
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 1, 5});
    call(camera.get("position"), "set", {0, 0, 4});
    auto material = nativeMeshBasicNodeMaterialConstructor().construct();
    material.set("fragmentNode", tsl.get("vec4").call({}, {1, 1, 1, 1}));
    const auto geometry = nativePlaneGeometryConstructor().construct({1, 2});
    const auto mesh = nativeMeshConstructor().construct({geometry, material});
    call(mesh.get("position"), "set", {-.5, 0, 2});
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    renderer.setRenderTarget(target);
    renderer.render(scene, camera);
    renderer.setRenderTarget(nullptr);

    // The left column holds depth .25 and the right column retains the clear value 1.
    const auto comparison = call(texture.call({}, {depth, center}), "compare", {.5});
    expectGather(call(comparison, "gather"), {0, 1, 1, 0}, "Depth comparison compute gather");
}

void run(bool validation) {
    VulkanRendererParameters parameters;
    parameters.width = parameters.height = 8;
    parameters.validation = validation;
    WebGPURenderer renderer(parameters);
    const auto rendererObject = renderer.object();
    require(await(renderer.init()).strictEquals(rendererObject), "init() did not resolve to the renderer");
    const auto& backend = renderer.vulkanBackend();
    require(!validation || backend.getInfo().validationEnabled, "Khronos validation layer was not enabled");

    auto attribute = nativeStorageBufferAttributeConstructor().construct(
        {storageCount, 1, nativeGlobalBinding("Uint32Array")});
    auto values = attribute.get("array");
    for (std::size_t index = 0; index < storageCount; ++index) {
        values.set(JSValue(index), 1000 + index);
    }
    auto compute = makeIncrementKernel(attribute);
    auto initState = JSValue::object();
    initState.set("calls", 0);
    call(compute, "onInit", {JSValue::function(
        +[](const JSValue& node, const Args& args, const Args& captures) -> JSValue {
            require(node.strictEquals(captures[0]), "onInit receiver differs from the compute node");
            require(args.at(0).get("renderer").strictEquals(captures[1]), "onInit renderer identity differs");
            auto state = captures[2];
            state.set("calls", state.get("calls").toNumber() + 1);
            return {};
        }, {compute, rendererObject, initState})});

    const auto pipelinesBefore = backend.getInfo().computePipelines;
    {
        ReadbackBuffer readback(4);
        const auto target = readback.object();
        expectRejected(renderer.getArrayBufferAsync(attribute, target, 0, 4), "Readback of unuploaded storage succeeded");
        require(target.get("_mapped").strictEquals(false) && target.get("buffer").isNull(),
                "Readback of unuploaded storage left the target mapped");
        renderer.compute(compute);
        require(await(renderer.getArrayBufferAsync(attribute, target, 0, 4)).strictEquals(target),
                "The readback target could not be reused after uploading the storage attribute");
        const auto words = nativeGlobalBinding("Uint32Array").construct({target.get("buffer")});
        require(words.get("0").strictEquals(1001), "Retry did not read the uploaded GPU storage");
        readback.dispose();
    }
    expectStorage(renderer, attribute, false);
    const auto pipelinesAfter = backend.getInfo().computePipelines;
    require(pipelinesAfter == pipelinesBefore + 1, "The first dispatch did not build a GPU compute pipeline");

    compute.set("count", reducedCount);
    await(renderer.computeAsync(compute));
    expectStorage(renderer, attribute, true);
    require(backend.getInfo().computePipelines == pipelinesAfter, "Changing count rebuilt the compute pipeline");
    require(initState.get("calls").strictEquals(1), "onInit ran more than once for the same compute node");
    require(values.get("0").strictEquals(1000), "GPU writes modified the backing CPU array");

    const auto target = nativeGlobalBinding("ArrayBuffer").construct({12});
    auto targetWords = nativeGlobalBinding("Uint32Array").construct({target});
    targetWords.set("2", 19);
    require(await(renderer.getArrayBufferAsync(attribute, target, 8, 8)).strictEquals(target),
            "Readback did not resolve to the supplied ArrayBuffer");
    require(targetWords.get("0").strictEquals(1004) && targetWords.get("1").strictEquals(1005) &&
                targetWords.get("2").strictEquals(19),
            "Partial readback did not preserve the rest of the target");
    expectReadbackBuffer(renderer, attribute);
    expectReadbackAllocationReentry(renderer, attribute);
    expectDetachedReadbackTarget(renderer, attribute);
    expectReadbackSubmissionOrder(renderer, attribute, compute);
    expectTextureGather(renderer);
    for (const auto& message : backend.getValidationMessages()) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Native TSL Vulkan compute scenarios passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Native TSL Vulkan compute failed: " << error.what() << '\n';
        return 1;
    }
}
