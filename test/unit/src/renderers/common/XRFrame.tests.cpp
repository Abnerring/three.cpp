#include "animation/AnimationUtils.h"
#include "core/JSPromise.h"
#include "renderers/webgpu/WebGPURenderer.h"

#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& owner, const char* name, const Args& args = {}) {
    return owner.get(name).call(owner, args);
}
JSValue array(const Args& items) {
    auto result = JSValue::array();
    for (const auto& item : items) result.set(result.length(), item);
    return result;
}
JSValue field(const char* name, const JSValue& value) {
    auto object = JSValue::object();
    object.set(name, value);
    return object;
}
JSValue at(const JSValue& sequence, unsigned i) { return sequence.get(std::to_string(i)); }
JSValue id(const JSValue& object) { return object.isObject() ? object.get("id") : JSValue(nullptr); }
JSValue activeFrame(const JSValue& ctx) {
    const auto frame = call(ctx.get("xr"), "getFrame");
    return frame.isNull() ? frame : frame.get("number");
}
void log(const JSValue& ctx, const Args& row) {
    call(ctx.get("trace"), "push", {array(row)});
    if (ctx.get("step").get("fail").strictEquals(row[0])) throw JSThrownValue(ctx.get("failure"));
}
JSValue cameraList(const JSValue& ctx) {
    const auto cameras = ctx.get("camera").get("cameras"), pool = ctx.get("xr").get("_cameras");
    Args indices;
    for (unsigned i = 0; i < cameras.length(); ++i) indices.push_back(call(pool, "indexOf", {at(cameras, i)}));
    return array(indices);
}
JSValue identityList(const JSValue& ctx, const JSValue& sequence, const char* fieldName) {
    const auto views = ctx.get("views");
    Args ids;
    for (unsigned i = 0; i < sequence.length(); ++i) {
        JSValue found = nullptr;
        for (unsigned j = 0; j < views.length(); ++j) {
            const auto view = at(views, j);
            if (view.get(fieldName).strictEquals(at(sequence, i))) { found = view.get("id"); break; }
        }
        ids.push_back(found);
    }
    return array(ids);
}
void method(JSValue owner, const char* name, JSValue::NativeFunction function, const JSValue& ctx, JSValue extra = {}) {
    owner.set(name, JSValue::function(function, {ctx, owner, extra}));
}

JSValue binding(const JSValue& ctx, const char* api) {
    auto host = JSValue::object();
    method(host, "getViewSubImage", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto& ctx = c[0];
        const auto& view = args.at(1);
        const auto name = view.get("id").string();
        log(ctx, {"sub:" + name, c[2], self.strictEquals(c[1]), args.at(0).strictEquals(ctx.get("projection"))});
        const auto step = ctx.get("step"), resources = ctx.get("resources");
        const bool emptyColor = step.get("noColor").toBoolean() ||
            (step.get("nullFirst").toBoolean() && view.strictEquals(at(ctx.get("selected"), 0)));
        auto sub = field("viewport", view.get("viewport"));
        sub.set("depthStencilTexture", resources.get("depth" + name));
        sub.set("colorTexture", emptyColor ? JSValue(nullptr) : resources.get(step.get("sharedColor").toBoolean() ? "shared" : "color" + name));
        if (view.get("descriptor").toBoolean()) {
            method(sub, "getViewDescriptor", +[](const JSValue& self, const Args&, const Args& c) -> JSValue {
                log(c[0], {"descriptor", self.strictEquals(c[1]), c[2].get("id")});
                return c[2].get("descriptor");
            }, ctx, view);
        }
        return sub;
    }, ctx, api);
    return host;
}

void install(JSValue ctx) {
    auto backend = ctx.get("backend"), renderer = ctx.get("renderer"), xr = ctx.get("xr"), base = ctx.get("base");
    method(base, "getViewport", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        log(c[0], {"viewport", self.strictEquals(c[1]), args.at(0).get("id")});
        return args.at(0).get("viewport");
    }, ctx);
    method(backend, "setXRTarget", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        log(c[0], {"framebuffer", self.strictEquals(c[1]), args.at(0).strictEquals(c[0].get("resources").get("fb"))});
        return {};
    }, ctx);
    method(backend, "setXRRenderTargetTextures", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto& extra = args.at(2);
        const auto details = extra.type() == JSValue::Type::Array ? identityList(c[0], extra, "descriptor") :
            (extra.isObject() ? id(extra) : JSValue("#undefined"));
        log(c[0], {"textures", self.strictEquals(c[1]), args.at(0).strictEquals(c[0].get("output")), id(args.at(1)),
            details, cameraList(c[0])});
        return {};
    }, ctx);
    renderer.set("backend", backend);
    renderer.set("_samples", 4);
    method(renderer, "_getFrameBufferTarget", +[](const JSValue& self, const Args&, const Args& c) -> JSValue {
        log(c[0], {"frameBufferTarget", self.strictEquals(c[1]), call(self, "getOutputRenderTarget").strictEquals(c[0].get("output"))});
        return c[0].get("step").get("intermediate").toBoolean() ? c[0].get("intermediate") : JSValue(nullptr);
    }, ctx);
    method(xr, "foveateBoundTexture", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto output = c[0].get("output");
        log(c[0], {"foveate", self.strictEquals(c[1]), args.at(0).strictEquals(c[0].get("intermediate")),
            args.at(0).isNull(), output.get("samples"), output.get("depthBuffer")});
        return {};
    }, ctx);
    call(xr, "setReferenceSpace", {ctx.get("reference")});
    xr.set("_xrRenderTarget", ctx.get("output"));
    xr.set("_glBinding", binding(ctx, "gl"));
    xr.set("_webgpuBinding", binding(ctx, "gpu"));
    xr.set("_session", field("enabledFeatures", array({"webgpu"})));
    for (int i = 0; i <= 2; ++i) {
        auto controller = call(xr, "_getController", {i});
        method(controller, "update", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
            const auto& ctx = c[0];
            log(ctx, {c[2], self.strictEquals(c[1]), args.at(0).strictEquals(ctx.get("source")), args.at(0).isUndefined(),
                args.at(1).strictEquals(ctx.get("frame")), args.at(2).strictEquals(ctx.get("reference")), activeFrame(ctx)});
            return {};
        }, ctx, "control" + std::to_string(i));
    }
    xr.get("_controllerInputSources").set("0", ctx.get("source"));
    xr.get("_controllerInputSources").set("1", nullptr);
    method(xr, "_currentAnimationLoop", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        log(c[0], {"loop", self.strictEquals(c[1]), args.at(0), args.at(1).strictEquals(c[0].get("frame")),
            activeFrame(c[0]), cameraList(c[0])});
        return {};
    }, ctx);
    ctx.set("loop", xr.get("_currentAnimationLoop"));
    auto listener = JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto event = args.at(0);
        log(c[0], {"planes", self.strictEquals(c[1]), event.get("target").strictEquals(c[1]),
            event.get("data").strictEquals(c[0].get("frame")), activeFrame(c[0])});
        return {};
    }, {ctx, xr});
    call(xr, "addEventListener", {"planesdetected", listener});
}

JSValue eyeState(const JSValue& eye) {
    Args data{eye.get("isPerspectiveCamera"), eye.get("matrixWorldAutoUpdate"), eye.get("layers").get("mask")};
    for (const auto* key : {"viewport", "matrix", "position", "quaternion", "scale", "projectionMatrix", "projectionMatrixInverse"})
        data.push_back(call(eye.get(key), "toArray"));
    return array(data);
}

JSValue runStep(JSValue ctx, const JSValue& step, unsigned number) {
    auto xr = ctx.get("xr"), camera = ctx.get("camera"), output = ctx.get("output"), backend = ctx.get("backend");
    ctx.set("step", step);
    xr.set("_currentAnimationLoop", step.get("noLoop").toBoolean() ? JSValue(nullptr) : ctx.get("loop"));
    const auto mode = step.get("mode");
    backend.set("isWebGPUBackend", mode.strictEquals("gpu"));
    xr.set("_glBaseLayer", mode.strictEquals("base") ? ctx.get("base") : JSValue(nullptr));
    xr.set("_glProjLayer", ctx.get("projection"));
    xr.set("_supportsLayers", mode.strictEquals("layers"));
    xr.set("_useMultiview", step.get("multiview").toBoolean());
    ctx.get("projection").set("ignoreDepthValues", step.get("ignoreDepth").toBoolean());
    if (step.get("reverseCameras").toBoolean()) call(camera.get("cameras"), "reverse");
    auto selected = JSValue::array();
    const auto indices = step.get("eyes");
    if (!indices.isUndefined())
        for (unsigned i = 0; i < indices.length(); ++i) call(selected, "push", {ctx.get("views").get(at(indices, i))});
    ctx.set("selected", selected);
    auto frame = field("number", number);
    frame.set("detectedPlanes", step.get("planes"));
    method(frame, "getViewerPose", +[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto& ctx = c[0];
        log(ctx, {"viewer", self.strictEquals(c[1]), args.at(0).strictEquals(ctx.get("reference")), activeFrame(ctx)});
        return ctx.get("step").get("eyes").isUndefined() ? JSValue(nullptr) : field("views", ctx.get("selected"));
    }, ctx);
    ctx.set("frame", frame);
    JSValue outcome;
    try {
        if (step.get("direct").toBoolean()) {
            const auto data = call(xr, "_getWebGPUViewData", {selected});
            outcome = array({id(data.get("colorTexture")), identityList(ctx, data.get("viewports"), "viewport"),
                identityList(ctx, data.get("viewDescriptors"), "descriptor")});
        } else {
            const auto result = xr.get("_onAnimationFrame").call(nullptr, {number + 0.25, step.get("absent").toBoolean() ? JSValue{} : frame});
            outcome = array({result.isUndefined()});
        }
    } catch (const JSThrownValue& error) {
        if (!error.value.strictEquals(ctx.get("failure"))) throw;
        outcome = array({"threw"});
    }
    const auto pool = xr.get("_cameras");
    Args eyes;
    for (unsigned i = 0; i < pool.length(); ++i) eyes.push_back(eyeState(at(pool, i)));
    return array({step.get("name"), outcome, call(ctx.get("trace"), "splice", {0}), activeFrame(ctx),
        at(pool, 0).strictEquals(xr.get("_cameraL")), at(pool, 1).strictEquals(xr.get("_cameraR")), cameraList(ctx),
        call(camera.get("matrix"), "toArray"), call(camera.get("position"), "toArray"), call(camera.get("quaternion"), "toArray"),
        call(camera.get("scale"), "toArray"), array(eyes), output.get("samples"), output.get("depthBuffer")});
}

JSValue probe(const JSValue& input) {
    WebGPURenderer renderer(VulkanRendererParameters{8, 8});
    auto ctx = JSValue::object();
    ctx.set("xr", renderer.xr);
    ctx.set("renderer", renderer.object());
    ctx.set("camera", call(renderer.xr, "getCamera"));
    ctx.set("trace", JSValue::array());
    ctx.set("views", input.get("views"));
    for (const auto* name : {"backend","intermediate","output","reference","projection","source","failure"})
        ctx.set(name, JSValue::object());
    auto output = ctx.get("output");
    output.set("depthBuffer", false);
    output.set("samples", 7);
    auto resources = JSValue::object();
    for (const auto* name : {"fb", "shared", "colorL", "depthL", "colorR", "depthR", "colorT", "depthT"}) resources.set(name, field("id", name));
    ctx.set("resources", resources);
    ctx.set("base", field("framebuffer", resources.get("fb")));
    install(ctx);
    auto result = JSValue::array();
    const auto steps = input.get("steps");
    for (unsigned i = 0; i < steps.length(); ++i) call(result, "push", {runStep(ctx, at(steps, i), i + 1)});
    return result;
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        std::cout << probe(Animation_detail::parseJSON(input)).toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
