#include "animation/AnimationUtils.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "renderers/common/XRManager.h"

#include <iostream>
#include <iterator>
#include <map>

namespace {
using Args = std::vector<JSValue>;
using Keys = std::initializer_list<const char*>;

JSValue call(const JSValue& obj, const char* key, const Args& args = {}) {
    return obj.get(key).call(obj, args);
}
JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (const auto& value : values) result.set(result.length(), value);
    return result;
}
JSValue object(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto result = JSValue::object();
    for (const auto& [key, value] : fields) result.set(key, value);
    return result;
}
JSValue fields(const JSValue& obj, Keys keys) {
    Args values;
    for (const auto* key : keys) {
        const auto value = obj.get(key);
        values.push_back(value.isUndefined() ? JSValue("#undefined") : value);
    }
    return array(values);
}
JSValue targetFields(const JSValue& target) {
    return fields(target, {"isXRRenderTarget","width","height","depth","samples","multiview","_hasExternalTextures",
        "_isOpaqueFramebuffer","depthBuffer","stencilBuffer","resolveDepthBuffer","resolveStencilBuffer",
        "storeMultisampledColorBuffer","storeMultisampledDepthBuffer","storeMultisampledStencilBuffer"});
}
void log(const JSValue& ctx, const JSValue& name, Args args = {}) {
    args.insert(args.begin(), name);
    call(ctx.get("trace"), "push", {array(args)});
    if (ctx.get("step").get("fail").strictEquals(name)) throw JSThrownValue(ctx.get("failure"));
}
void methods(JSValue owner, Keys keys, JSValue::NativeFunction handler, const JSValue& ctx) {
    for (const auto* key : keys) owner.set(key, JSValue::function(handler, {ctx, key}));
}
JSValue sessionCall(const JSValue&, const Args& args, const Args& c) {
    const auto& ctx = c[0];
    auto listeners = ctx.get("listeners");
    const auto key = c[1].string();
    if (key == "addEventListener") {
        log(ctx, "add", {args.at(0), args.at(1).isCallable()});
        listeners.set(args[0], args[1]);
    } else if (key == "removeEventListener") {
        log(ctx, "remove", {args.at(0), args.at(1).strictEquals(listeners.get(args.at(0)))});
        listeners.erase(args[0]);
    } else if (key == "requestReferenceSpace") {
        log(ctx, "reference", {args.at(0)});
        return ctx.get("reference");
    } else {
        const auto state = args.at(0), layers = state.get("layers");
        if (layers.isUndefined()) log(ctx, "renderState", {state.get("baseLayer").get("id")});
        else {
            Args ids;
            for (size_t i = 0; i < layers.length(); ++i) ids.push_back(layers.get(JSValue(i)).get("id"));
            log(ctx, "renderState", {array(ids)});
        }
    }
    return {};
}
JSValue constructHost(const JSValue&, const Args& args, const Args& c) {
    const auto& ctx = c[0];
    const auto key = c[1].string();
    if (key == "transform") {
        const auto id = args.at(0).get("id");
        log(ctx, key, {id,args.at(1).get("id")});
        return object({{"id",id}});
    }
    Args values{args.at(0).strictEquals(ctx.get("session")),
        args.at(1).strictEquals(ctx.get(key == "gpuBinding" ? "device" : "gl"))};
    if (key == "base") values.push_back(fields(args.at(2), {"antialias","alpha","depth","stencil","framebufferScaleFactor"}));
    log(ctx, key, values);
    return ctx.get(key == "base" ? "base" : "binding");
}
JSValue bindingCall(const JSValue&, const Args& args, const Args& c) {
    const auto& ctx = c[0];
    const auto key = c[1].string();
    if (key == "getPreferredColorFormat") {
        log(ctx, "preferred");
        return "bgra8unorm";
    }
    const auto& opts = args.at(0);
    if (key == "createProjectionLayer") {
        log(ctx, "projection", {fields(opts, {"colorFormat","depthFormat","scaleFactor","clearOnAccess","textureType"})});
        return ctx.get("projection");
    }
    log(ctx, key, {fields(opts, {"width","height","radius","centralAngle","aspectRatio","viewPixelWidth",
        "viewPixelHeight","clearOnAccess"}), opts.get("space").strictEquals(ctx.get("space")), opts.get("transform").get("id")});
    return object({{"id",key}});
}
JSValue animationCall(const JSValue&, const Args& args, const Args& c) {
    auto ctx = c[0];
    const auto key = c[1].string();
    if (key == "getAnimationLoop" || key == "getContext") {
        const bool loop = key == "getAnimationLoop";
        log(ctx, loop ? "getLoop" : "getCtx");
        return ctx.get(loop ? "loop" : "context");
    }
    if (key == "setAnimationLoop" || key == "setContext") {
        const bool loop = key == "setAnimationLoop";
        log(ctx, loop ? "setLoop" : "setCtx", {args.at(0).strictEquals(ctx.get(loop ? "originalLoop" : "originalContext")),
            args[0].strictEquals(loop ? ctx.get("xr").get("_onAnimationFrame") : ctx.get("session"))});
        ctx.set(loop ? "loop" : "context", args[0]);
    } else log(ctx, key, {ctx.get("xr").get("isPresenting")});
    return {};
}
JSValue rendererCall(const JSValue&, const Args& args, const Args& c) {
    const auto& ctx = c[0];
    const auto key = c[1].string();
    if (key == "getSize") {
        log(ctx, key);
        return call(args.at(0), "set", {73,37});
    }
    log(ctx, key == "getPixelRatio" ? JSValue("getRatio") : c[1], args);
    if (key == "init") return ctx.get("init");
    if (key == "getContext") return ctx.get("gl");
    if (key == "getPixelRatio") return 1.25;
    if (key == "hasFeature") return true;
    return {};
}
JSValue backendCall(const JSValue&, const Args& args, const Args& c) {
    const auto& ctx = c[0];
    const auto key = c[1].string();
    if (key == "makeXRCompatible") {
        log(ctx, "compat");
        return ctx.get("compat");
    }
    if (key == "getContextAttributes") {
        log(ctx, "attributes");
        return object({{"antialias",ctx.get("renderer").get("samples").number() > 0}});
    }
    if (key == "dispose") {
        log(ctx, "contexts.dispose");
        return {};
    }
    const auto target = ctx.get("xr").get("_xrRenderTarget");
    log(ctx, key == "destroyTexture" ? JSValue("destroy") : c[1], {args.at(0).strictEquals(key == "delete" ? target : target.get("texture"))});
    return key == "has" ? JSValue(true) : JSValue{};
}
void setup(JSValue ctx) {
    const auto step = ctx.get("step");
    const auto mode = step.get("mode").string();
    const bool gpu = mode == "gpu";
    for (const char* name : {"failure","space","device","originalContext","listeners","binding"}) ctx.set(name, JSValue::object());
    ctx.set("originalLoop", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {return {};}));
    ctx.set("context",ctx.get("originalContext"));
    ctx.set("loop",ctx.get("originalLoop"));
    ctx.set("settled","pending");
    ctx.set("trace",JSValue::array());
    ctx.set("stages",JSValue::array());
    ctx.set("projection",object({{"id","projection"},{"textureWidth",40},{"textureHeight",22},
        {"ignoreDepthValues",step.get("ignoreDepth").toBoolean()}}));
    ctx.set("base",object({{"id","base"},{"framebufferWidth",53},{"framebufferHeight",19}}));
    auto gl = object({{"RGBA8",32856},{"DEPTH_COMPONENT24",33190},{"DEPTH24_STENCIL8",35056}});
    methods(gl, {"getContextAttributes"}, backendCall, ctx);
    ctx.set("gl",gl);
    auto features = step.get("features");
    if (features.isUndefined()) features = gpu ? array({"webgpu"}) : JSValue::array();
    auto session = object({{"enabledFeatures",features}});
    methods(session, {"addEventListener","removeEventListener","requestReferenceSpace","updateRenderState"},sessionCall,ctx);
    ctx.set("session",session);
    const auto binding = ctx.get("binding");
    methods(binding, {"getPreferredColorFormat","createProjectionLayer","createQuadLayer","createCylinderLayer"}, bindingCall, ctx);
    auto global = nativeGlobalObject();
    global.set("XRGPUBinding", JSValue::constructor(constructHost, {ctx,"gpuBinding"}));
    global.erase("XRWebGLBinding");
    if (mode == "projection") {
        auto constructor = JSValue::constructor(constructHost,{ctx,"glBinding"});
        constructor.get("prototype").set("createProjectionLayer",binding.get("createProjectionLayer"));
        global.set("XRWebGLBinding",constructor);
    }
    global.set("XRWebGLLayer",JSValue::constructor(constructHost,{ctx,"base"}));
    global.set("XRRigidTransform",JSValue::constructor(constructHost,{ctx,"transform"}));
    auto animation = JSValue::object();
    methods(animation, {"getAnimationLoop","getContext","setAnimationLoop","setContext","start","stop"}, animationCall, ctx);
    auto backend = object({{"device",ctx.get("device")},{"isWebGPUBackend",gpu}});
    methods(backend, {"makeXRCompatible","has","destroyTexture","delete"},backendCall,ctx);
    auto contexts = JSValue::object();
    methods(contexts, {"dispose"},backendCall,ctx);
    const auto samples = step.get("samples").isUndefined() ? JSValue(4) : step.get("samples");
    auto renderer = object({{"initialized",!step.get("init").toBoolean()},{"backend",backend},{"_animation",animation},
        {"outputColorSpace","srgb"},{"depth",!step.get("noDepth").toBoolean()},{"stencil",step.get("stencil").toBoolean()},
        {"samples",samples},{"currentSamples",samples},{"_renderContexts",contexts}});
    methods(renderer, {"init","getContext","getPixelRatio","getSize","hasFeature","setPixelRatio","setSize","_setXRLayerSize","_resetXRState"},
        rendererCall, ctx);
    ctx.set("renderer",renderer);
    const auto xr = nativeXRManagerConstructor().construct({renderer,step.get("multiview").toBoolean()});
    ctx.set("xr",xr);
    call(xr,"setFramebufferScaleFactor",{0.75});
    call(xr,"setReferenceSpaceType",{"bounded-floor"});
    const auto listener = JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        const auto& ctx = c[0];
        const auto xr = ctx.get("xr");
        log(ctx,args.at(0).get("type"),{xr.get("isPresenting"),args[0].get("target").strictEquals(xr),
            ctx.get("context").strictEquals(ctx.get("session")),ctx.get("loop").strictEquals(ctx.get("originalLoop"))});
        return {};
    }, {ctx});
    for (const auto* key : {"sessionstart","sessionend"}) call(xr,"addEventListener",{key,listener});
    if (step.get("layers").toBoolean()) for (const std::string type : {"quad","cylinder"}) {
        const auto material = JSValue::object();
        const auto layer = object({{"type",type},{"translation",object({{"id",type}})},{"quaternion",object({{"id","rotation"}})},
            {"width",12},{"height",4},{"radius",3},{"centralAngle",1.5},{"aspectRatio",2},{"pixelwidth",32},{"pixelheight",16},
            {"samples",2},{"stencilBuffer",type == "cylinder"},{"material",material},{"plane",object({{"material",material}})}});
        call(xr.get("_layers"),"push",{layer});
    }
}
void snapshot(const JSValue& ctx, const char* stage) {
    const auto xr = ctx.get("xr"), t = xr.get("_xrRenderTarget"), base = call(xr,"getBaseLayer");
    JSValue target = nullptr;
    if (t.toBoolean()) {
        const auto depth = t.get("depthTexture");
        target = array({targetFields(t),fields(t.get("texture"),{"isArrayTexture","format","type","minFilter","magFilter"}),
            depth.toBoolean() ? fields(depth,{"format","type"}) : JSValue(nullptr)});
    }
    Args records;
    const auto layers = xr.get("_layers");
    for (size_t i = 0; i < layers.length(); ++i) {
        const auto layer = layers.get(JSValue(i)), material = layer.get("plane").get("material"), original = layer.get("material");
        const auto native = layer.get("xrlayer"), renderTarget = layer.get("renderTarget"), map = original.get("map");
        records.push_back(array({material.strictEquals(original),fields(material,{"side","blending","blendEquation","blendSrc","blendDst"}),
            native.toBoolean() ? native.get("id") : JSValue(nullptr), renderTarget.toBoolean() ? targetFields(renderTarget) : JSValue(nullptr),
            map.toBoolean() ? map.get("offset").get("y") : JSValue(nullptr),map.toBoolean() ? map.get("repeat").get("y") : JSValue(nullptr)}));
    }
    call(ctx.get("stages"), "push", {array({stage,ctx.get("trace").length(),ctx.get("settled"),xr.get("isPresenting"),
        call(xr,"getSession").strictEquals(ctx.get("session")),xr.get("_gl").strictEquals(ctx.get("gl")),
        base.toBoolean() ? base.get("id") : JSValue(nullptr), call(xr,"getReferenceSpace").strictEquals(ctx.get("space")),
        call(xr,"useMultiview"),ctx.get("listeners").keys().size(),target,array(records)})});
}
void endSession(const JSValue& ctx) {
    auto xr = ctx.get("xr");
    auto listeners = ctx.get("listeners");
    const auto source = JSValue::object(), ray = call(xr,"getController",{0});
    const auto disconnect = JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        log(c[0],"disconnect",{args.at(0).get("data").strictEquals(c[1]),c[0].get("xr").get("_controllerInputSources").get("0").isNull()});
        return {};
    }, {ctx,source});
    call(ray,"addEventListener",{"disconnected",disconnect});
    call(listeners,"inputsourceschange",{object({{"added",array({source})},{"removed",JSValue::array()}})});
    auto camera = JSValue::object();
    methods(camera, {"updateProjectionMatrix"}, +[](const JSValue& receiver, const Args&, const Args& c) -> JSValue {
        log(c[0],"restoreCamera",{receiver.get("fov"),receiver.get("zoom")});
        return {};
    }, ctx);
    xr.set("_currentCameraSettings",object({{"camera",camera},{"fov",63},{"zoom",1.7}}));
    call(xr.get("_xrRenderTarget"),"addEventListener",{"dispose",JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        log(c[0],"target.dispose");
        return {};
    }, {ctx})});
    try { call(listeners,"end"); }
    catch (const JSThrownValue& error) {
        if (!error.value.strictEquals(ctx.get("failure"))) throw;
        log(ctx,"end failed");
    }
    snapshot(ctx,"ended");
}
JSValue run(const JSValue& step) {
    auto ctx = object({{"step",step}});
    std::map<std::string,JSPromiseCapability> gates;
    for (const auto* name : {"init","compat","reference"}) {
        const auto gate = createNativePromiseCapability();
        ctx.set(name,gate.promise);
        gates.emplace(name,gate);
    }
    setup(ctx);
    const auto xr = ctx.get("xr");
    const auto promise = call(xr,"setSession",{step.get("mode").strictEquals("null") ? JSValue(nullptr) : ctx.get("session")});
    if (!isNativePromise(promise)) throw std::runtime_error("setSession did not return a Promise");
    const auto settle = +[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        auto ctx = c[0];
        const auto value = args.at(0);
        if (c[1].toBoolean()) ctx.set("settled",value.isUndefined() ? "fulfilled" : "unexpected result");
        else ctx.set("settled",value.strictEquals(ctx.get("failure")) ? JSValue("provider failure") : fields(value,{"name","message"}));
        return {};
    };
    awaitNativePromise(promise,JSValue::function(settle,{ctx,true}),JSValue::function(settle,{ctx,false}));
    snapshot(ctx,"returned");
    for (const std::string name : {"init","compat","reference"}) {
        const auto& gate = gates.at(name);
        if (step.get("reject").strictEquals(name)) gate.reject.call({}, {ctx.get("failure")});
        else gate.resolve.call({}, {name == "reference" ? ctx.get("space") : JSValue{}});
        drainMicrotasks();
        snapshot(ctx,name.c_str());
    }
    if (xr.get("isPresenting").toBoolean()) {
        if (step.get("clear").toBoolean()) {
            call(xr,"setSession",{nullptr});
            drainMicrotasks();
            snapshot(ctx,"set null");
        } else endSession(ctx);
    }
    return object({{"trace",ctx.get("trace")},{"stages",ctx.get("stages")}});
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        const auto steps = Animation_detail::parseJSON(input);
        Args rows;
        for (size_t i = 0; i < steps.length(); ++i) rows.push_back(run(steps.get(JSValue(i))));
        std::cout << array(rows).toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
