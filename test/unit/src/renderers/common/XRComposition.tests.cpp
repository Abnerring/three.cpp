#include "core/JSGlobal.h"
#include "math/Vector3.h"
#include "math/Quaternion.h"
#include "renderers/common/XRManager.h"

#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue array(const Args& items) {
    auto result = JSValue::array();
    for (const auto& item : items) result.set(result.length(), item.isUndefined() ? JSValue("#undefined") : item);
    return result;
}

JSValue noOp(const JSValue&, const Args&, const Args&) { return {}; }

JSValue call(const JSValue& obj, const char* key, const Args& args = {}) {
    return obj.get(key).call(obj, args);
}

JSValue geometrySummary(const JSValue& plane, const JSValue& layer) {
    const auto geometry = plane.get("geometry");
    const auto target = layer.get("renderTarget");
    const auto material = layer.get("material");
    const auto map = material.get("map");
    Args keys;
    for (const auto& key : layer.keys()) keys.emplace_back(key);
    return array({plane.strictEquals(layer.get("plane")), geometry.get("type"), geometry.get("parameters"),
        call(plane.get("position"), "toArray"), call(plane.get("quaternion"), "toArray"),
        plane.get("material").get("side"), plane.get("material").strictEquals(material),
        target.get("isXRRenderTarget"), target.get("width"), layer.get("samples"),
        target.get("stencilBuffer"), map.strictEquals(target.get("texture")),
        map.get("offset").get("y"), map.get("repeat").get("y"), array(keys)});
}

void exercisePublic(JSValue result) {
    auto renderer = JSValue::object(), backend = JSValue::object(), context = JSValue::object();
    auto trace = JSValue::array(), holder = JSValue::object(), outputs = JSValue::array();
    renderer.set("samples", 3);
    renderer.set("toneMapping", 4);
    renderer.set("outputColorSpace", "srgb");
    renderer.set("contextNode", context);
    renderer.set("target", nullptr);
    renderer.set("backend", backend);
    auto method = [](JSValue obj, const char* name, JSValue::NativeFunction fn, const Args& captures = {}) {
        obj.set(name, JSValue::function(fn, captures));
    };
    method(renderer, "getSize", +[](const JSValue&, const Args& a, const Args&) { return call(a.at(0), "set", {40, 20}); });
    method(renderer, "getRenderTarget", +[](const JSValue& self, const Args&, const Args&) { return self.get("target"); });
    method(renderer, "setRenderTarget", +[](const JSValue& receiver, const Args& a, const Args& c) {
        auto self = receiver;
        self.set("target", a.at(0));
        return call(c[0], "push", {array({"set", a.at(0).isNull() ? JSValue(nullptr) : a[0].get("width")})});
    }, {trace});
    method(renderer, "_setXRLayerSize", +[](const JSValue&, const Args& a, const Args& c) {
        return call(c[0], "push", {array({"resize", a.at(0), a.at(1)})});
    }, {trace});
    method(backend, "setXRRenderTargetTextures", +[](const JSValue&, const Args& a, const Args& c) {
        return call(c[0], "push", {array({"attach", a.at(0).get("width"), a.at(1), a.at(2).isUndefined()})});
    }, {trace});
    method(context, "getFlowContextData", +[](const JSValue&, const Args&, const Args& c) {
        call(c[0], "push", {"flow"});
        auto flow = JSValue::object();
        flow.set("tag", 19);
        return flow;
    }, {trace});
    auto xr = nativeXRManagerConstructor().construct({renderer});
    const auto draw = JSValue::function(+[](const JSValue& layer, const Args&, const Args& c) {
        auto state = c[4];
        const auto node = c[1].get("contextNode"), value = node.get("value");
        const auto target = layer.get("renderTarget");
        call(c[0], "push", {array({"draw", layer.get("type"), target.strictEquals(c[1].get("target")), c[2].get("isPresenting"),
            target.get("isXRRenderTarget"), target.get("_hasExternalTextures"), node.strictEquals(c[3]),
            node.strictEquals(state.get("last")), value.isUndefined() ? JSValue(nullptr) : value.get("tag"),
            !value.isUndefined() && value.get("getOutput").isCallable() ? "function" : "undefined"})});
        state.set("last", node);
        if (!node.strictEquals(c[3])) {
            auto builder = JSValue::object(), material = JSValue::object();
            material.set("premultipliedAlpha", layer.get("type").strictEquals("quad"));
            builder.set("material", material);
            const auto generated = call(value, "getOutput", {nullptr, builder});
            call(c[5], "push", {array({generated.get("isRenderOutputNode"), generated.get("colorNode"),
                generated.get("_toneMapping"), generated.get("outputColorSpace"), generated.get("premultipliedAlpha")})});
        }
        return JSValue{};
    }, {trace, renderer, xr, context, holder, outputs});
    const auto position = nativeVector3Constructor().construct({1,2,3}), rotation = nativeQuaternionConstructor().construct();
    auto quad = call(xr, "createQuadLayer", {8, 4, position, rotation, 12, 8, draw});
    const auto first = xr.get("_layers").get("0");
    result.set("publicQuad", geometrySummary(quad, first));
    xr.set("isPresenting", true);
    call(xr, "renderLayers");
    auto session = JSValue::object(), renderState = JSValue::object(), binding = JSValue::object();
    renderState.set("layers", JSValue::array());
    session.set("renderState", renderState);
    method(session, "updateRenderState", +[](const JSValue& self, const Args& a, const Args& c) {
        return call(c[0], "push", {array({"layers", a.at(0).get("layers").strictEquals(self.get("renderState").get("layers"))})});
    }, {trace});
    xr.set("_session", session);
    xr.set("_sessionUsesLayers", true);
    method(binding, "createCylinderLayer", +[](const JSValue&, const Args& a, const Args& c) {
        call(c[0], "push", {array({"cylinder", a.at(0).hasOwn("aspectRatio"), a[0].get("aspectRatio").isUndefined()})});
        return JSValue::object();
    }, {trace});
    method(binding, "getSubImage", +[](const JSValue&, const Args& a, const Args& c) {
        call(c[0], "push", {array({"sub", call(a.at(0).get("transform").get("position"), "toArray"), a.at(1).strictEquals(c[1].get("_xrFrame"))})});
        auto sub = JSValue::object();
        sub.set("colorTexture", "color");
        return sub;
    }, {trace, xr});
    xr.set("_glBinding", binding);
    auto quadLayer = first;
    quadLayer.set("xrlayer", JSValue::object());
    auto attrs = JSValue::object();
    attrs.set("stencil", true);
    attrs.set("samples", 0);
    auto cylinder = call(xr, "createCylinderLayer", {2,1.25,2.5,position,rotation,20,10,draw,attrs});
    result.set("publicCylinder", geometrySummary(cylinder, xr.get("_layers").get("1")));
    call(xr, "renderLayers");
    result.set("trace", trace);
    result.set("after", array({renderer.get("target"), renderer.get("contextNode").strictEquals(context), xr.get("isPresenting")}));
    result.set("outputs", outputs);
    quadLayer.set("rendercall", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        throw std::runtime_error("draw failed");
    }));
    try {
        call(xr, "renderLayers");
    } catch (const std::runtime_error& error) {
        result.set("failed", array({error.what(), xr.get("isPresenting"),
            renderer.get("target").strictEquals(quadLayer.get("renderTarget")),
            renderer.get("contextNode").strictEquals(holder.get("last"))}));
    }
}

JSValue describeBindingCall(const JSValue& binding, const Args& args, const Args& captures) {
    const auto options = args.at(0);
    Args keys, values;
    for (const auto& name : options.keys()) {
        keys.emplace_back(name);
        values.push_back(options.get(name));
    }
    const auto layer = captures[0].get("currentLayer");
    return array({captures[1], binding.strictEquals(captures[0].get("_glBinding")), array(keys), array(values),
        options.get("transform").get("position").strictEquals(layer.get("translation")),
        options.get("transform").get("rotation").strictEquals(layer.get("quaternion")),
        options.get("space").strictEquals(captures[0].get("_referenceSpace"))});
}

JSValue restoredLayer(const JSValue& layer) {
    const auto target = layer.get("renderTarget");
    const auto depth = target.get("depthTexture");
    const auto map = layer.get("material").get("map");
    return array({layer.hasOwn("xrlayer"), target.get("width"), target.get("height"), target.get("samples"),
        target.get("isXRRenderTarget"), depth.get("type"), depth.get("format"), target.get("stencilBuffer"),
        target.get("resolveDepthBuffer"), target.get("resolveStencilBuffer"), target.get("storeMultisampledColorBuffer"),
        target.get("storeMultisampledDepthBuffer"), target.get("storeMultisampledStencilBuffer"),
        layer.get("plane").get("material").strictEquals(layer.get("material")), map.strictEquals(target.get("texture")),
        map.get("offset").get("y"), map.get("repeat").get("y")});
}

JSValue probe() {
    auto result = JSValue::object();
    auto renderer = JSValue::object(), animation = JSValue::object();
    renderer.set("backend", JSValue::object());
    const auto noop = JSValue::function(noOp);
    for (const auto* method : {"_resetXRState", "setPixelRatio", "setSize"}) renderer.set(method, noop);
    for (const auto* method : {"stop", "setAnimationLoop", "setContext", "start"}) animation.set(method, noop);
    renderer.set("_animation", animation);
    auto xr = nativeXRManagerConstructor().construct({renderer});
    nativeGlobalObject().set("XRRigidTransform", JSValue::constructor(+[](const JSValue& receiver, const Args& args, const Args&) {
        auto transform = receiver;
        transform.set("position", args.at(0));
        transform.set("rotation", args.at(1));
        return transform;
    }));
    auto space = JSValue::object(), binding = JSValue::object();
    space.set("space", "local");
    xr.set("_referenceSpace", space);
    binding.set("createQuadLayer", JSValue::function(describeBindingCall, {xr, "quad"}));
    binding.set("createCylinderLayer", JSValue::function(describeBindingCall, {xr, "cylinder"}));
    xr.set("_glBinding", binding);
    for (const auto* type : {"quad", "cylinder", "other"}) {
        auto layer = JSValue::object();
        layer.set("type", type);
        layer.set("width", "3");
        layer.set("height", 7);
        layer.set("radius", 1.5);
        layer.set("centralAngle", 2);
        layer.set("translation", array({2,3,4}));
        layer.set("quaternion", array({0,0,1,0}));
        layer.set("pixelwidth", 9);
        layer.set("pixelheight", 13);
        if (layer.get("type").strictEquals("cylinder")) layer.set("aspectRatio", 1.75);
        xr.set("currentLayer", layer);
        result.set(type, xr.get("_createXRLayer").call(JSValue::object(), {layer}));
    }

    auto session = JSValue::object();
    session.set("removeEventListener", noop);
    xr.set("_session", session);
    xr.set("_sessionUsesLayers", true);
    auto layers = xr.get("_layers");
    for (const bool stencil : {false, true}) {
        auto layer = JSValue::object();
        layer.set("pixelwidth", 5);
        layer.set("pixelheight", 3);
        layer.set("samples", 4);
        layer.set("stencilBuffer", stencil);
        for (const auto* field : {"xrlayer", "renderTarget", "material", "plane"}) layer.set(field, JSValue::object());
        layer.get("plane").set("material", JSValue::object());
        layers.set(layers.length(), layer);
    }
    xr.get("addEventListener").call(xr, {"sessionend", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) {
        auto output = captures[0];
        output.set("restored", array({restoredLayer(captures[1].get("0")), restoredLayer(captures[1].get("1"))}));
        return JSValue{};
    }, {result, layers})});
    xr.get("_onSessionEnd").call(JSValue::object());
    exercisePublic(result);
    return result;
}
}

int main() {
    try {
        std::cout << probe().toJSON()->dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
