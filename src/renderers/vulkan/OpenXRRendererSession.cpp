#include "renderers/vulkan/OpenXRRendererSession.h"
#include "core/EventDispatcher.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "math/Matrix4.h"
#include "math/Quaternion.h"
#include "math/Vector3.h"
#include "renderers/common/Renderer.h"
#include "renderers/common/XRManager.h"
#include <cmath>
#include <stdexcept>

namespace {
using Args = std::vector<JSValue>;
JSValue arg(const Args& args, size_t n) {
    return n < args.size() ? args[n] : JSValue{};
}
JSValue call(const JSValue& obj, const char* key, const Args& args = {}) {
    return obj.get(key).call(obj, args);
}
JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto result = JSValue::object();
    for (const auto& [key, value] : fields)
        result.set(key, value);
    return result;
}
JSValue array(const Args& items) {
    auto result = JSValue::array();
    for (const auto& item : items)
        result.set(result.length(), item);
    return result;
}
JSValue matrixArray(const Matrix4& matrix) {
    auto result = nativeGlobalBinding("Float32Array").construct({16});
    auto values = matrix.elements();
    for (unsigned i = 0; i < 16; ++i)
        result.set(i, values[i]);
    return result;
}
JSValue rejection(const char* message) {
    return rejectNativePromise(nativeGlobalBinding("Error").construct({message}));
}

void finishEnd(const JSValue& session, JSValue state) {
    if (state.get("ended").toBoolean())
        return;
    state.set("ending", true);
    if (state.get("starting").toBoolean() || state.get("dispatching").toBoolean())
        return;
    state.set("ended", true);
    state.set("renderer", {});
    JSMap(state.get("callbacks")).clear();
    const auto done = state.get("endResolve");
    try {
        call(session, "dispatchEvent", {fields({{"type", "end"}, {"session", session}})});
    } catch (...) {
        if (done.isCallable())
            state.get("endReject").call({}, {nativeExceptionValue(std::current_exception())});
        throw;
    }
    if (done.isCallable())
        done.call({});
}

void setSessionMethods(JSValue session, JSValue state) {
    session.set(
        "requestReferenceSpace",
        JSValue::function(
            +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                if (c[0].get("ended").toBoolean())
                    return rejection("The OpenXR session has ended");
                if (!arg(args, 0).strictEquals(c[0].get("referenceSpaceType")))
                    return rejection(
                        "This OpenXR session does not provide the requested reference space");
                return resolveNativePromise(c[0].get("space"));
            },
            {state}));
    session.set(
        "updateRenderState",
        JSValue::function(
            +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                auto state = c[0];
                if (state.get("ended").toBoolean())
                    throw JSTypeError("The OpenXR session has ended");
                const auto init = arg(args, 0), pending = state.get("pendingState");
                auto next = fields({});
                for (const auto* name : {"depthNear", "depthFar", "layers"}) {
                    const auto value = init.get(name);
                    next.set(name, value.isUndefined() ? pending.get(name) : value);
                }
                double near = next.get("depthNear").toNumber(),
                       far = next.get("depthFar").toNumber();
                if (!std::isfinite(near) || !std::isfinite(far) || near <= 0 || far <= near)
                    throw JSRangeError("OpenXR near and far must be finite, positive, and ordered");
                const auto layers = next.get("layers");
                if (layers.length() != 0 &&
                    (layers.length() != 1 || !layers.get("0").strictEquals(state.get("layer"))))
                    throw JSTypeError("Unsupported OpenXR projection layer");
                state.set("pendingState", next);
                return {};
            },
            {state}));
    session.set("requestAnimationFrame",
                JSValue::function(
                    +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        auto state = c[0];
                        if (state.get("ended").toBoolean())
                            return 0;
                        const auto callback = arg(args, 0);
                        if (!callback.isCallable())
                            throw JSTypeError("Expected an OpenXR frame callback");
                        const auto id = state.get("nextId").toNumber();
                        state.set("nextId", id + 1);
                        JSMap(state.get("callbacks")).set(id, callback);
                        return id;
                    },
                    {state}));
    session.set("cancelAnimationFrame",
                JSValue::function(
                    +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        JSMap(c[0].get("callbacks")).remove(arg(args, 0));
                        return {};
                    },
                    {state}));
    session.set("end", JSValue::function(
                           +[](const JSValue& session, const Args&, const Args& c) -> JSValue {
                               auto state = c[0];
                               if (!state.get("endPromise").isUndefined())
                                   return state.get("endPromise");
                               if (state.get("ended").toBoolean())
                                   return resolveNativePromise();
                               const auto cap = createNativePromiseCapability();
                               state.set("endPromise", cap.promise);
                               state.set("endResolve", cap.resolve);
                               state.set("endReject", cap.reject);
                               finishEnd(session, state);
                               return cap.promise;
                           },
                           {state}));
}

void setBinding(JSValue session, JSValue state, const JSValue& device, const JSValue& format) {
    auto binding = JSValue::object();
    binding.set(
        "getPreferredColorFormat",
        JSValue::function(
            +[](const JSValue&, const Args&, const Args& c) -> JSValue { return c[0]; }, {format}));
    binding.set("createProjectionLayer",
                JSValue::function(
                    +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        if (!arg(args, 0).get("colorFormat").strictEquals(c[1]))
                            throw JSTypeError("Unsupported OpenXR projection format");
                        return c[0].get("layer");
                    },
                    {state, format}));
    binding.set("getViewSubImage",
                JSValue::function(
                    +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        const auto active = c[0].get("active");
                        if (!active.isObject() || !arg(args, 0).strictEquals(c[0].get("layer")))
                            throw JSTypeError(
                                "OpenXR subimages require the active frame and projection layer");
                        auto sub = JSMap(active.get("subImages")).get(arg(args, 1));
                        if (sub.isUndefined())
                            throw JSTypeError("View does not belong to the active OpenXR frame");
                        return sub;
                    },
                    {state}));
    session.setInternalSlot(
        xrSessionWebGPUBindingSlot,
        JSValue::function(
            +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                if (!arg(args, 0).strictEquals(c[1]))
                    throw JSTypeError("OpenXR session was created for a different Vulkan device");
                return c[0];
            },
            {binding, device}));
}

JSValue makeView(const XrView& eye, unsigned layer, bool stereo, double near, double far,
                 bool reversed) {
    const auto& p = eye.pose.position;
    const auto& q = eye.pose.orientation;
    Matrix4 transform;
    transform.compose(Vector3(p.x, p.y, p.z), Quaternion(q.x, q.y, q.z, q.w), Vector3(1, 1, 1));
    const auto& f = eye.fov;
    Matrix4 projection;
    projection.makePerspective(
        near * std::tan(double(f.angleLeft)), near * std::tan(double(f.angleRight)),
        near * std::tan(double(f.angleUp)), near * std::tan(double(f.angleDown)), near, far,
        WebGPUCoordinateSystem, reversed);
    return fields(
        {{"eye", stereo ? (layer ? "right" : "left") : "none"},
         {"projectionMatrix", matrixArray(projection)},
         {"transform",
          fields({{"matrix", matrixArray(transform)},
                  {"position", fields({{"x", p.x}, {"y", p.y}, {"z", p.z}, {"w", 1}})},
                  {"orientation", fields({{"x", q.x}, {"y", q.y}, {"z", q.z}, {"w", q.w}})}})}});
}

void addSubImage(JSValue active, const JSValue& view, uint32_t layer, const JSValue& viewport) {
    const auto descriptor =
        fields({{"dimension", "2d"}, {"baseArrayLayer", layer}, {"arrayLayerCount", 1}});
    auto sub = fields({{"viewport", viewport}, {"imageIndex", layer}});
    sub.set("getViewDescriptor", JSValue::function(
                                     +[](const JSValue&, const Args&, const Args& c) -> JSValue {
                                         if (!c[0].get("live").toBoolean())
                                             throw JSTypeError("OpenXR frame has expired");
                                         return c[1];
                                     },
                                     {active, descriptor}));
    JSPropertyDescriptor texture;
    texture.getter = JSValue::function(
        +[](const JSValue&, const Args&, const Args& c) -> JSValue {
            if (!c[0].get("live").toBoolean())
                throw JSTypeError("OpenXR frame has expired");
            return c[0].get("color");
        },
        {active});
    sub.defineProperty("colorTexture", texture);
    JSMap(active.get("subImages")).set(view, sub);
}

} // namespace

struct OpenXRRendererSession::Impl {
    OpenXRProjection projection;
    JSValue session = EventDispatcher::runtimeConstructor().construct();
    JSValue state = JSValue::object();
    XrTime origin;

    Impl(const JSValue& device, const OpenXRProjectionConfig& config, std::string spaceType,
         XrTime timeOrigin)
        : projection(device, config), origin(timeOrigin) {
        if (spaceType.empty())
            throw std::invalid_argument("A WebXR reference space type is required");
        const auto blend = config.blendMode;
        session.set("environmentBlendMode", blend == XR_ENVIRONMENT_BLEND_MODE_ADDITIVE ? "additive"
                                            : blend == XR_ENVIRONMENT_BLEND_MODE_ALPHA_BLEND
                                                ? "alpha-blend"
                                                : "opaque");
        session.set("enabledFeatures", array({"webgpu", spaceType}));
        session.set("inputSources", JSValue::array());
        session.set("renderState",
                    fields({{"depthNear", 0.1}, {"depthFar", 1000}, {"layers", JSValue::array()}}));
        state.set("pendingState", session.get("renderState"));
        state.set("layer", fields({{"textureWidth", config.swapchainInfo.width},
                                   {"textureHeight", config.swapchainInfo.height},
                                   {"textureArrayLength", config.swapchainInfo.arraySize}}));
        state.set("referenceSpaceType", spaceType);
        state.set("space", JSValue::object());
        state.set("nextId", 1);
        state.set("callbacks", JSMap::create(nullptr));
        setSessionMethods(session, state);
        setBinding(session, state, device, projection.colorFormat());
    }

    void deliver(const OpenXRProjectionFrame& image) {
        if (image.views.size() > 2)
            throw std::invalid_argument("The three.js WebGPU projection target supports at most two views");
        const auto params = state.get("pendingState");
        session.set("renderState", params);
        const double near = params.get("depthNear").toNumber(),
                     far = params.get("depthFar").toNumber();
        const auto renderer = state.get("renderer");
        const bool reversed =
            renderer.isObject() && renderer.get("reversedDepthBuffer").strictEquals(true);
        auto views = JSValue::array();
        auto active = fields(
            {{"live", true}, {"color", image.colorTexture}, {"subImages", JSMap::create(nullptr)}});
        const auto layer = state.get("layer");
        for (unsigned i = 0; i < image.views.size(); ++i) {
            const auto view =
                makeView(image.views[i], i, image.views.size() == 2, near, far, reversed);
            views.set(i, view);
            addSubImage(active, view, i,
                        fields({{"x", 0},
                                {"y", 0},
                                {"width", layer.get("textureWidth")},
                                {"height", layer.get("textureHeight")}}));
        }
        const double time = double(image.displayTime / 1000000 - origin / 1000000) +
                            double(image.displayTime % 1000000 - origin % 1000000) / 1000000.0;
        auto frame = fields({{"session", session}, {"predictedDisplayTime", time}});
        const auto pose = fields(
            {{"views", views},
             {"emulatedPosition", !(image.viewStateFlags & XR_VIEW_STATE_POSITION_TRACKED_BIT)}});
        frame.set("getViewerPose",
                  JSValue::function(
                      +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
                          if (!c[0].get("live").toBoolean())
                              throw JSTypeError("OpenXR frame has expired");
                          if (!arg(args, 0).strictEquals(c[1]))
                              throw JSTypeError(
                                  "Reference space does not belong to this OpenXR session");
                          return c[2];
                      },
                      {active, state.get("space"), pose}));
        state.set("active", active);
        state.set("dispatching", true);
        struct Invalidate {
            JSValue state, frame;
            ~Invalidate() {
                frame.set("live", false);
                frame.set("color", {});
                JSMap(frame.get("subImages")).clear();
                state.set("active", {});
                state.set("dispatching", false);
            }
        } invalidate{state, active};
        JSMap callbacks(state.get("callbacks"));
        std::vector<JSValue> keys;
        auto iterator = getJSIterator(callbacks.keys());
        while (auto key = stepJSIterator(iterator))
            keys.push_back(*key);
        std::exception_ptr firstFailure;
        for (const auto& key : keys) {
            if (state.get("ending").toBoolean())
                break;
            const auto callback = callbacks.get(key);
            if (!callbacks.remove(key))
                continue;
            try {
                callback.call({}, {time, frame});
            } catch (...) {
                if (!firstFailure)
                    firstFailure = std::current_exception();
            }
        }
        if (firstFailure)
            std::rethrow_exception(firstFailure);
    }
};

OpenXRRendererSession::OpenXRRendererSession(const JSValue& device,
                                             const OpenXRProjectionConfig& config,
                                             std::string spaceType, XrTime timeOrigin)
    : impl(std::make_shared<Impl>(device, config, std::move(spaceType), timeOrigin)) {}
OpenXRRendererSession::~OpenXRRendererSession() {
    try {
        end();
    } catch (...) {
    }
}
JSValue OpenXRRendererSession::object() const {
    return impl->session;
}

JSValue OpenXRRendererSession::start(Renderer& renderer) {
    auto state = impl->state;
    if (state.get("ending").toBoolean() || state.get("started").toBoolean())
        return rejection("OpenXR session already started or ended");
    if (!call(renderer.xr, "getSession").isNull())
        return rejection("Renderer already has an XR session");
    if (!call(renderer.xr, "getReferenceSpaceType").strictEquals(state.get("referenceSpaceType")))
        return rejection(
            "Renderer requested a reference space not provided by this OpenXR session");
    state.set("started", true);
    state.set("starting", true);
    state.set("renderer", renderer.object());
    auto promise = call(renderer.xr, "setSession", {impl->session});
    auto settled = JSValue::function(
        +[](const JSValue&, const Args&, const Args& c) -> JSValue {
            auto state = c[0];
            state.set("starting", false);
            if (state.get("ending").toBoolean())
                finishEnd(c[1], state);
            return {};
        },
        {state, impl->session});
    awaitNativePromise(promise, settled, settled);
    return promise;
}

XrResult OpenXRRendererSession::renderFrame(XrDuration timeout) {
    // An application may release its adapter inside the animation callback.
    const auto current = impl;
    if (current->state.get("ending").toBoolean())
        return XR_ERROR_SESSION_NOT_RUNNING;
    if (current->state.get("starting").toBoolean() || !JSMap(current->state.get("callbacks")).size())
        return XR_ERROR_CALL_ORDER_INVALID;
    try {
        auto result = current->projection.renderSessionFrame([&](const OpenXRProjectionFrame& frame) {
            current->deliver(frame);
            return !current->state.get("ending").toBoolean();
        }, timeout);
        if (current->state.get("ending").toBoolean())
            finishEnd(current->session, current->state);
        return result;
    } catch (...) {
        if (current->state.get("ending").toBoolean())
            finishEnd(current->session, current->state);
        throw;
    }
}
void OpenXRRendererSession::end() {
    const auto current = impl;
    finishEnd(current->session, current->state);
}
