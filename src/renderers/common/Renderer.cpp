#include "renderers/common/Renderer.h"

#include "core/JSPromise.h"
#include "core/JSWeakMap.h"
#include "core/NativeArray.h"
#include "nodes/core/ContextNode.h"
#include "nodes/core/NodeFrame.h"
#include "renderers/common/InspectorBase.h"
#include "renderers/common/RendererComputeProgram.h"
#include "renderers/vulkan/VulkanCompute.h"
#include "utils.h"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace {
using Args = std::vector<JSValue>;

JSValue argument(const Args& args, std::size_t i, JSValue fallback = {}) {
    return i >= args.size() || args[i].isUndefined() ? fallback : args[i];
}

template <typename Function>
JSValue asyncResult(Function&& function) {
    try {
        return resolveNativePromise(function());
    } catch (...) {
        return rejectNativePromise(nativeExceptionValue(std::current_exception()));
    }
}

void initializeCounters(JSValue target, std::initializer_list<const char*> counters) {
    for (const auto* name : counters) target.set(name, 0);
}

JSValue makeInfo() {
    auto info = JSValue::object();
    auto render = JSValue::object();
    auto compute = JSValue::object();
    initializeCounters(info, {"frame", "calls"});
    initializeCounters(render, {"calls", "frameCalls", "drawCalls", "triangles", "points", "lines", "timestamp"});
    initializeCounters(compute, {"calls", "frameCalls", "timestamp"});
    info.set("autoReset", true);
    info.set("render", render);
    info.set("compute", compute);
    return info;
}

void increment(JSValue target, const char* name) {
    target.set(name, target.get(name).toNumber() + 1);
}

std::size_t byteIndex(double value) {
    if (value < 0 || std::trunc(value) != value || !std::isfinite(value) ||
        value > 9007199254740991.0 || value >= static_cast<double>(std::numeric_limits<std::size_t>::max()))
        throw JSRangeError("Invalid compute readback byte range");
    return static_cast<std::size_t>(value);
}
}

struct Renderer::State {
    using Token = std::weak_ptr<State>;
    static constexpr auto tokenType = "Renderer.State";
    VulkanRendererParameters parameters;
    VulkanRenderer* backend;
    std::unique_ptr<VulkanRenderer> ownedBackend;
    NodeFrame frame;
    JSWeakMap programs;
    JSValue initPromise;

    State(VulkanRendererParameters parameters, VulkanRenderer* backend) : parameters(parameters), backend(backend) {}

    static std::shared_ptr<State> lock(const JSValue& token) {
        const auto weak = std::static_pointer_cast<Token>(token.hostPayload(tokenType));
        const auto state = weak ? weak->lock() : nullptr;
        if (!state) throw std::logic_error("Renderer has been destroyed");
        return state;
    }

    static JSValue init(const JSValue& renderer, const JSValue& token) {
        auto state = lock(token);
        if (!state->initPromise.isUndefined()) return state->initPromise;
        const auto capability = createNativePromiseCapability();
        state->initPromise = capability.promise;
        queueMicrotask(JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto renderer = captures[0];
            try {
                const auto state = lock(captures[1]);
                if (!state->backend) {
                    state->ownedBackend = std::make_unique<VulkanRenderer>(state->parameters);
                    state->backend = state->ownedBackend.get();
                }
                auto nodes = JSValue::object();
                nodes.set("nodeFrame", state->frame.object());
                renderer.set("_nodes", nodes);
                renderer.set("_initialized", true);
            } catch (...) {
                captures[3].call({}, {nativeExceptionValue(std::current_exception())});
                return {};
            }
            captures[2].call({}, {renderer});
            return {};
        }, {renderer, token, capability.resolve, capability.reject}));
        return capability.promise;
    }

    static JSValue computeAsync(const JSValue& renderer, const JSValue& nodes, const JSValue& size) {
        if (renderer.get("_initialized").strictEquals(true)) {
            return asyncResult([&] {
                renderer.get("compute").call(renderer, {nodes, size});
                return JSValue{};
            });
        }
        const auto capability = createNativePromiseCapability();
        try {
            auto begin = JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
                try {
                    c[0].get("compute").call(c[0], {c[1], c[2]});
                    c[3].call({});
                } catch (...) {
                    c[4].call({}, {nativeExceptionValue(std::current_exception())});
                }
                return {};
            }, {renderer, nodes, size, capability.resolve, capability.reject});
            awaitNativePromise(renderer.get("init").call(renderer), begin, capability.reject);
        } catch (...) {
            capability.reject.call({}, {nativeExceptionValue(std::current_exception())});
        }
        return capability.promise;
    }

    void setFrame(const JSValue& renderer, const JSValue& computeNode = nullptr) {
        frame.renderer = renderer;
        frame.scene = nullptr;
        frame.objectReference = nullptr;
        frame.camera = nullptr;
        frame.material = nullptr;
        frame.compute = computeNode;
    }

    JSValue programFor(const JSValue& node, const JSValue& renderer) {
        auto program = programs.get(node);
        if (!program.isUndefined()) {
            if (program.get("version").strictEquals(node.get("version"))) return program;
            program = buildRendererComputeProgram(node, renderer);
            program.set("version", node.get("version"));
            programs.set(node, program);
            return program;
        }
        // The listener is kept by the node. Capturing the map weakly avoids
        // retaining renderer state from a node which outlives the renderer.
        const auto map = std::make_shared<JSWeakValue>(programs.object());
        auto self = JSValue::object();
        const auto listener = JSValue::function(+[](const JSValue& node, const Args&, const Args& c) -> JSValue {
            node.get("removeEventListener").call(node, {"dispose", c[1].get("listener")});
            const auto map = std::static_pointer_cast<JSWeakValue>(c[0].hostPayload("Renderer.ComputePrograms"));
            if (const auto value = map->lock()) JSWeakMap(*value).remove(node);
            return {};
        }, {JSValue::hostObject(map, map.get(), "Renderer.ComputePrograms"), self});
        self.set("listener", listener);
        node.get("addEventListener").call(node, {"dispose", listener});
        try {
            if (const auto onInit = node.get("onInitFunction"); !onInit.isNull()) {
                auto event = JSValue::object();
                event.set("renderer", renderer);
                onInit.call(node, {event});
            }
            program = buildRendererComputeProgram(node, renderer);
            program.set("version", node.get("version"));
            programs.set(node, program);
            return program;
        } catch (...) {
            node.get("removeEventListener").call(node, {"dispose", listener});
            throw;
        }
    }

    void updateNodes(const JSValue& renderer, const JSValue& computeNode, const JSValue& list,
                     void (NodeFrame::*update)(JSValue)) {
        const auto count = list.get("length").toNumber();
        for (double i = 0; i < count; ++i) {
            setFrame(renderer, computeNode);
            (frame.*update)(list.get(JSValue(i)));
        }
    }

    JSValue compute(const JSValue& renderer, const JSValue& nodes, const JSValue& overrideSize) {
        if (renderer.get("_isDeviceLost").strictEquals(true)) return {};
        if (renderer.get("_initialized").strictEquals(false)) {
            ThreeUtils::warn({"Renderer: \".compute()\" called before the backend is initialized. Try using \".computeAsync()\" instead."});
            return renderer.get("computeAsync").call(renderer, {nodes, overrideSize});
        }

        const auto info = renderer.get("info");
        const auto computeInfo = info.get("compute");
        increment(info, "calls");
        increment(computeInfo, "calls");
        increment(computeInfo, "frameCalls");
        struct RestoreRenderId {
            NodeFrame& frame;
            JSValue previous;
            ~RestoreRenderId() { frame.renderId = previous; }
        } restore{frame, JSValue(frame.renderId)};
        frame.renderId = info.get("calls");

        const bool array = nodes.type() == JSValue::Type::Array;
        const auto count = array ? nodes.get("length").toNumber() : 1;
        const auto getNode = [&](double i) { return array ? nodes.get(JSValue(i)) : nodes; };
        std::string ids;
        for (double i = 0; i < count; ++i) {
            if (i) ids += ',';
            const auto node = getNode(i);
            if (node.isObject()) ids += node.get("id").toString();
        }
        const auto timestamp = "c:" + computeInfo.get("frameCalls").toString() + ':' + ids + ":f" +
                               info.get("frame").toString();
        const auto inspector = renderer.get("inspector");
        inspector.get("beginCompute").call(inspector, {timestamp, nodes});
        if (count == 0 || !getNode(0).isObject() || !getNode(0).get("isComputeNode").strictEquals(true))
            throw std::invalid_argument("THREE.Renderer: .compute() expects a ComputeNode.");

        for (double i = 0; i < count; ++i) {
            const auto node = getNode(i);
            const auto program = programFor(node, renderer);
            updateNodes(renderer, node, program.get("updateBeforeNodes"), &NodeFrame::updateBeforeNode);
            setFrame(renderer);
            const auto updates = program.get("updateNodes");
            const auto updateCount = updates.get("length").toNumber();
            for (double j = 0; j < updateCount; ++j) frame.updateNode(updates.get(JSValue(j)));
            auto dispatchSize = overrideSize;
            if (dispatchSize.isNull()) {
                dispatchSize = node.get("dispatchSize");
                if (!dispatchSize.toBoolean()) dispatchSize = node.get("count");
            }
            dispatchRendererComputeProgram(*backend, program, dispatchSize);
            updateNodes(renderer, node, program.get("updateAfterNodes"), &NodeFrame::updateAfterNode);
        }
        frame.renderId = restore.previous;
        inspector.get("finishCompute").call(inspector, {timestamp});
        return {};
    }

    JSValue readback(const Args& args) {
        return asyncResult([&] {
            if (!backend) throw std::logic_error("Renderer has not been initialized");
            const auto attribute = argument(args, 0);
            const auto target = argument(args, 1, nullptr);
            const double offset = argument(args, 2, 0).toNumber();
            const double count = argument(args, 3, -1).toNumber();
            if (std::fmod(offset, 4) != 0 || (count > 0 && std::fmod(count, 4) != 0))
                throw std::invalid_argument("THREE.Renderer: \"getArrayBufferAsync()\" offset and count must be a multiple of 4.");
            const auto bytes = VulkanCompute::readStorage(*backend, attribute, byteIndex(offset),
                                                          count == -1 ? std::dynamic_extent : byteIndex(count));
            auto buffer = target.isNull() ? ArrayBuffer(bytes.size()) : arrayBuffer(target);
            if (bytes.size() > std::size_t(buffer.byteLength)) throw JSRangeError("Readback target is too small");
            Uint8Array values(buffer, 0, double(bytes.size()));
            for (std::size_t i = 0; i < bytes.size(); ++i) values[i] = std::to_integer<std::uint8_t>(bytes[i]);
            return target.isNull() ? nativeArrayBuffer(buffer) : target;
        });
    }
};

Renderer::Renderer(const VulkanRendererParameters& parameters, bool webgpu)
    : Renderer(parameters, nullptr, webgpu) {}

Renderer::Renderer(VulkanRenderer& backend, bool webgpu) : Renderer({}, &backend, webgpu) {}

Renderer::Renderer(VulkanRendererParameters parameters, VulkanRenderer* backend, bool webgpu)
    : info(makeInfo()), state_(std::make_shared<State>(parameters, backend)), object_(JSValue::object()) {
    object_.set("info", info);
    object_.set("_initialized", false);
    object_.set("_isDeviceLost", false);
    object_.set("_nodes", nullptr);
    object_.set("coordinateSystem", WebGPUCoordinateSystem);
    if (webgpu) object_.set("isWebGPURenderer", true);
    object_.set("contextNode", nativeContextNodeBinding("context").call());
    auto debug = JSValue::object();
    auto diagnostics = JSValue::object();
    diagnostics.set("keywords", false);
    debug.set("checkShaderErrors", true);
    debug.set("diagnostics", diagnostics);
    debug.set("onNodeBuilderCreated", nullptr);
    debug.set("onShaderError", nullptr);
    object_.set("debug", debug);
    auto backendObject = JSValue::object();
    backendObject.set("isVulkanBackend", true);
    object_.set("backend", backendObject);
    const auto inspector = nativeInspectorBaseConstructor().construct();
    inspector.get("setRenderer").call(inspector, {object_});
    object_.set("inspector", inspector);
    const auto weak = std::make_shared<State::Token>(state_);
    const auto token = JSValue::hostObject(weak, weak.get(), State::tokenType);
    for (const auto* name : {"init", "compute", "computeAsync", "getArrayBufferAsync"}) {
        object_.set(name, JSValue::function(+[](const JSValue& renderer, const Args& args, const Args& c) -> JSValue {
            const auto method = c[1];
            if (method.strictEquals("init")) return State::init(renderer, c[0]);
            if (method.strictEquals("computeAsync"))
                return State::computeAsync(renderer, argument(args, 0), argument(args, 1, nullptr));
            const auto state = State::lock(c[0]);
            if (method.strictEquals("compute"))
                return state->compute(renderer, argument(args, 0), argument(args, 1, nullptr));
            return state->readback(args);
        }, {token, name}, name, std::string_view(name) == "init" ? 0 : 1));
    }
}

Renderer::~Renderer() = default;

JSValue Renderer::init() { return object_.get("init").call(object_); }

JSValue Renderer::compute(JSValue nodes, JSValue size) {
    return object_.get("compute").call(object_, {nodes, size});
}

JSValue Renderer::computeAsync(JSValue nodes, JSValue size) {
    return object_.get("computeAsync").call(object_, {nodes, size});
}

JSValue Renderer::getArrayBufferAsync(JSValue attribute, JSValue target, JSValue offset, JSValue count) {
    return object_.get("getArrayBufferAsync").call(object_, {attribute, target, offset, count});
}

VulkanRenderer& Renderer::vulkanBackend() {
    if (!state_->backend) throw std::logic_error("Renderer has not been initialized");
    return *state_->backend;
}
