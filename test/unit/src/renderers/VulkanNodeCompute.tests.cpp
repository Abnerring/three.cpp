#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "nodes/accessors/StorageBufferNode.h"
#include "nodes/core/IndexNode.h"
#include "nodes/tsl/TSLBase.h"
#include "renderers/common/StorageBufferAttribute.h"
#include "renderers/webgpu/WebGPURenderer.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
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

JSValue await(const JSValue& promise) {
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
    drainMicrotasks();
    if (outcome.get("status").strictEquals("rejected")) {
        const auto reason = outcome.get("value");
        const auto message = reason.isObject() ? reason.get("message") : reason;
        throw std::runtime_error("Promise rejected with " + message.toString());
    }
    require(outcome.get("status").strictEquals("fulfilled"), "Expected promise to settle at the microtask checkpoint");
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
    renderer.compute(compute);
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
