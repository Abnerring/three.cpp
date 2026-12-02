#include "renderers/webgpu/WebGPURenderer.h"
#include "utils.h"

#include <exception>
#include <iostream>
#include <utility>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (const auto& value : values) result.set(result.length(), value);
    return result;
}

void observe(JSValue owner, const char* method, const JSValue& trace) {
    owner.set(method, JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        Args row{captures[1], self.strictEquals(captures[0])};
        for (const auto& value : args)
            row.push_back(value.isObject() ? value.get("label") : value);
        call(captures[2], "push", {array(row)});
        if (self.get("fail").toBoolean()) throw JSTypeError("provider failure");
        return self.get("result");
    }, {owner, method, trace}));
}

JSValue labeled(const char* name) {
    auto object = JSValue::object();
    object.set("label", name);
    return object;
}

JSValue foveationCalls(JSValue renderer, JSValue xr) {
    auto trace = JSValue::array(), target = labeled("target");
    target.set("isPostProcessingRenderTarget", true);
    target.set("texture", labeled("texture"));
    auto textureData = JSValue::object(), backend = JSValue::object(), state = JSValue::object();
    auto textures = JSValue::object(), binding = JSValue::object();
    observe(backend, "get", trace);
    observe(textures, "updateRenderTarget", trace);
    observe(state, "bindTexture", trace);
    observe(state, "unbindTexture", trace);
    observe(binding, "foveateBoundTexture", trace);
    backend.set("result", textureData);
    renderer.set("_textures", textures);
    auto attempt = [&](const char* name, const JSValue& input) {
        const auto value = call(xr, "foveateBoundTexture", {input});
        const auto cached = input.isObject() ? input.get("_xrFoveationTextureGPU") : JSValue{};
        call(trace, "push", {array({name, value.isUndefined(), cached.isObject() ? cached.get("label") : JSValue(nullptr)})});
    };
    attempt("null target", nullptr);
    attempt("ordinary target", JSValue::object());
    attempt("no presentation", target);
    xr.set("isPresenting", true);
    attempt("no projection", target);
    xr.set("_glProjLayer", JSValue::object());
    renderer.set("backend", backend);
    attempt("non-WebGL backend", target);
    backend.set("isWebGLBackend", true);
    backend.set("state", nullptr);
    attempt("no state", target);
    backend.set("state", state);
    attempt("no output", target);
    call(renderer, "setOutputRenderTarget", {JSValue::object()});
    attempt("ordinary output", target);
    auto output = JSValue::object();
    output.set("isXRRenderTarget", true);
    call(renderer, "setOutputRenderTarget", {output});
    attempt("no binding", target);
    xr.set("_glBinding", JSValue::object());
    attempt("no binding method", target);
    xr.set("_glBinding", binding);
    attempt("no texture", target);
    textureData.set("textureGPU", labeled("gpu-A"));
    attempt("no texture type", target);
    textureData.set("glTextureType", 3553);
    attempt("first texture", target);
    attempt("cached texture", target);
    textureData.set("textureGPU", labeled("gpu-B"));
    attempt("replaced texture", target);
    const auto oldConsole = ThreeUtils::getConsoleFunction();
    const auto logger = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        call(captures[0], "push", {array(args)});
        return {};
    }, {trace});
    ThreeUtils::setConsoleFunction(logger);
    try {
        binding.set("fail", true);
        textureData.set("textureGPU", labeled("gpu-C"));
        attempt("failure", target);
        attempt("cached after failure", target);
        textureData.set("textureGPU", labeled("gpu-D"));
        attempt("repeated failure", target);
    } catch (...) {
        ThreeUtils::setConsoleFunction(oldConsole);
        throw;
    }
    ThreeUtils::setConsoleFunction(oldConsole);
    return trace;
}

JSValue controllerEvents(JSValue xr) {
    auto trace = JSValue::array();
    const auto sources = xr.get("_controllerInputSources");
    const auto a = labeled("A"), b = labeled("B"), c = labeled("C");
    const auto space = labeled("space"), frame = labeled("frame");
    const auto detachedChange = xr.get("_onInputSourcesChange");
    const auto detachedEvent = xr.get("_onSessionEvent");
    auto change = [&](const Args& added, const Args& removed) {
        auto event = JSValue::object();
        event.set("added", array(added));
        event.set("removed", array(removed));
        detachedChange.call(nullptr, {event});
        auto ids = JSValue::array();
        for (std::size_t i = 0; i < sources.length(); ++i) {
            const auto source = sources.get(JSValue(i));
            call(ids, "push", {source.isNull() ? JSValue(nullptr) : source.get("label")});
        }
        call(trace, "push", {array({"slots", ids})});
    };
    change({a}, {});
    for (int slot = 0; slot < 2; ++slot) {
        const auto ray = call(xr, "getController", {slot});
        const auto fn = JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& c) -> JSValue {
            const auto event = args.at(0);
            call(c[0], "push", {array({c[1], event.get("type"), event.get("data").get("label"),
                call(c[2], "indexOf", {event.get("data")}), receiver.strictEquals(c[3])})});
            return {};
        }, {trace, slot, sources, ray});
        for (const char* type : {"connected", "disconnected", "selectend"}) call(ray, "addEventListener", {type, fn});
    }
    change({a, b, c, a}, {});
    change({b}, {c});
    change({c}, {a, a});
    auto event = JSValue::object();
    event.set("inputSource", a);
    event.set("frame", frame);
    event.set("type", "select");
    detachedEvent.call(nullptr, {event});
    call(xr, "setReferenceSpace", {space});
    auto controller = call(xr, "_getController", {0});
    controller.set("update", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        call(captures[0], "push", {array({"update", receiver.strictEquals(captures[1]), args.at(0).strictEquals(captures[2]),
            args.at(1).strictEquals(captures[3]), args.at(2).strictEquals(captures[4])})});
        auto current = captures[5];
        current.set("type", "selectend");
        return {};
    }, {trace, controller, c, frame, space, event}));
    event.set("inputSource", c);
    detachedEvent.call(nullptr, {event});
    change({}, {b, c});
    return trace;
}

JSValue probe() {
    WebGPURenderer first(VulkanRendererParameters{8, 8}), second(VulkanRendererParameters{.width = 8, .height = 8, .multiview = true});
    auto renderer = first.object(), xr = first.xr, other = second.xr;
    auto result = JSValue::object();
    auto record = [&](const char* name, const JSValue& value) {
        result.set(name, value.isUndefined() ? JSValue("#undefined") : value);
    };
    for (const auto* key : {"enabled", "isPresenting", "cameraAutoUpdate", "_currentDepthNear", "_currentDepthFar",
         "_xrRenderTarget", "_sessionUsesLayers", "_supportsGlBinding", "_supportsWebGPUBinding", "_gl",
         "_currentAnimationContext", "_currentAnimationLoop", "_currentPixelRatio", "_currentCameraSettings",
         "_referenceSpace", "_customReferenceSpace", "_session", "_glBaseLayer", "_glBinding", "_webgpuBinding",
         "_glProjLayer", "_xrFrame", "_supportsLayers", "_useMultiviewIfPossible", "_useMultiview"}) record(key, xr.get(key));

    for (const auto* name : {"getFoveation", "getFramebufferScaleFactor", "getReferenceSpaceType", "getReferenceSpace",
         "getSession", "getFrame", "getBaseLayer", "getBinding", "getWebGPUBinding", "getEnvironmentBlendMode", "useMultiview"})
        record(name, call(xr, name));
    for (const auto* key : {"_controllers", "_controllerInputSources", "_layers"}) {
        const auto value = xr.get(key);
        record(key, array({value.type() == JSValue::Type::Array, value.get("length")}));
    }
    const auto size = xr.get("_currentSize");
    record("size", array({size.get("isVector2"), size.get("x"), size.get("y")}));

    record("requested multiview", array({other.get("_useMultiviewIfPossible"), call(other, "useMultiview")}));
    const auto camera = call(xr, "getCamera"), left = xr.get("_cameraL"), right = xr.get("_cameraR");
    const auto eyes = xr.get("_cameras"), views = camera.get("cameras");
    record("identity", array({renderer.get("xr").strictEquals(xr), xr.get("_renderer").strictEquals(renderer),
        !other.strictEquals(xr), call(xr, "getCamera").strictEquals(camera), xr.get("_cameraXR").strictEquals(camera),
        !call(other, "getCamera").strictEquals(camera)}));
    record("array camera", array({camera.get("isArrayCamera"), camera.get("isMultiViewCamera"), camera.get("matrixWorldAutoUpdate"),
        views.type() == JSValue::Type::Array, views.get("length"), !views.strictEquals(eyes)}));
    record("eye identities", array({!left.strictEquals(right), eyes.get("length"), eyes.get("0").strictEquals(left),
        eyes.get("1").strictEquals(right), !left.get("viewport").strictEquals(right.get("viewport"))}));
    for (const auto& [name, eye] : {std::pair{"left", left}, std::pair{"right", right}}) {
        const auto v = eye.get("viewport");
        record(name, array({eye.get("isPerspectiveCamera"), eye.get("type"), eye.get("matrixWorldAutoUpdate"),
            eye.get("near"), eye.get("far"), eye.get("fov"), eye.get("layers").get("mask"), v.get("isVector4"),
            v.get("x"), v.get("y"), v.get("z"), v.get("w")}));
    }

    xr.set("enabled", true);
    xr.set("cameraAutoUpdate", false);
    record("config setters", array({call(xr, "setFoveation", {1.25}).isUndefined(),
        call(xr, "setFramebufferScaleFactor", {0.625}).isUndefined(),
        call(xr, "setReferenceSpaceType", {"bounded-floor"}).isUndefined()}));
    record("config", array({xr.get("enabled"), xr.get("cameraAutoUpdate"), xr.get("isPresenting"),
        call(xr, "getFoveation"), call(xr, "getFramebufferScaleFactor"), call(xr, "getReferenceSpaceType")}));
    record("other config", array({other.get("enabled"), other.get("cameraAutoUpdate"), call(other, "getFoveation"),
        call(other, "getFramebufferScaleFactor"), call(other, "getReferenceSpaceType")}));
    const auto space = JSValue::object(), replacement = JSValue::object();
    record("set space", call(xr, "setReferenceSpace", {space}));
    record("custom space", call(xr, "getReferenceSpace").strictEquals(space));
    call(xr, "setReferenceSpace", {replacement});
    record("replaced space", call(xr, "getReferenceSpace").strictEquals(replacement));
    call(xr, "setReferenceSpace", {false});
    record("falsy space", call(xr, "getReferenceSpace"));
    call(xr, "setReferenceSpace", {nullptr});
    record("cleared space", call(xr, "getReferenceSpace"));

    record("updateCamera(null)", call(xr, "updateCamera", {nullptr}));
    record("after update", array({call(xr, "getCamera").strictEquals(camera), camera.get("cameras").get("length"),
        camera.get("near"), camera.get("far"), renderer.get("_initialized")}));

    auto event = JSValue::object(), calls = JSValue::array();
    event.set("type", "probe");
    const auto listener = JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& received = args.at(0);
        call(captures[2], "push", {array({self.strictEquals(captures[0]), received.strictEquals(captures[1]),
            received.get("target").strictEquals(captures[0])})});
        return {};
    }, {xr, event, calls});
    record("before listening", call(xr, "hasEventListener", {"probe", listener}));
    call(xr, "addEventListener", {"probe", listener});
    call(xr, "addEventListener", {"probe", listener});
    record("listening", call(xr, "hasEventListener", {"probe", listener}));
    record("dispatch", call(xr, "dispatchEvent", {event}));
    record("target after dispatch", event.get("target"));
    call(xr, "removeEventListener", {"probe", listener});
    call(xr, "dispatchEvent", {event});
    record("after removal", call(xr, "hasEventListener", {"probe", listener}));
    record("event calls", calls);
    record("input source events", controllerEvents(other));
    record("dispose without session", call(xr, "_disposeWebGPUSession"));
    record("foveation calls", foveationCalls(renderer, xr));
    return result;
}
}

int main() {
    try {
        std::cout << probe().toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
