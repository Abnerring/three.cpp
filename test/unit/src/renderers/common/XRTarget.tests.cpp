#include "core/RenderTarget.h"
#include "math/Vector2.h"
#include "renderers/common/XRRenderTarget.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "textures/DepthTexture.h"

#include <iostream>
#include <utility>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (const auto& value : values)
        result.set(result.length(), value.isUndefined() ? JSValue("#undefined") : value);
    return result;
}

JSValue fields(const JSValue& object, std::initializer_list<const char*> keys) {
    Args values;
    for (const auto* key : keys) values.push_back(object.get(key));
    return array(values);
}

JSValue flags(const JSValue& target) {
    return fields(target, {"isRenderTarget", "isXRRenderTarget", "_hasExternalTextures",
                            "_autoAllocateDepthBuffer", "_isOpaqueFramebuffer"});
}

void targetProbe(JSValue result) {
    const auto ctor = nativeXRRenderTargetConstructor(), base = nativeRenderTargetConstructor();
    auto destination = ctor.construct();
    result.set("default", flags(destination));
    result.set("default size", fields(destination, {"width", "height", "depth", "samples"}));
    result.set("inheritance", array({ctor.getPrototype().strictEquals(base),
        destination.instanceOf(base), ctor.get("prototype").get("clone").strictEquals(base.get("prototype").get("clone")),
        !ctor.get("prototype").get("copy").strictEquals(base.get("prototype").get("copy"))}));

    auto options = JSValue::object();
    options.set("depth", 2);
    options.set("count", 2);
    options.set("samples", 4);
    options.set("multiview", true);
    options.set("depthTexture", nativeDepthTextureConstructor().construct({8, 6}));
    auto source = ctor.construct({8, 6, options});
    source.set("_hasExternalTextures", true);
    source.set("_autoAllocateDepthBuffer", false);
    source.set("_isOpaqueFramebuffer", true);
    source.set("isXRRenderTarget", false);
    call(source.get("viewport"), "set", {1, 2, 3, 4});
    result.set("copy return", call(destination, "copy", {source}).strictEquals(destination));
    const auto clone = call(source, "clone");
    for (const auto& pair : {std::pair{"copy", destination}, std::pair{"clone", clone}}) {
        const auto& target = pair.second;
        auto summary = JSValue::object();
        summary.set("flags", flags(target));
        summary.set("base", fields(target, {"width", "height", "depth", "samples", "multiview"}));
        summary.set("viewport", fields(target.get("viewport"), {"x", "y", "z", "w"}));
        const auto attachments = target.get("textures"), origin = source.get("textures");
        summary.set("attachments", array({target.instanceOf(ctor), attachments.length(),
            !attachments.strictEquals(origin), !attachments.get("0").strictEquals(origin.get("0")),
            !attachments.get("1").get("image").strictEquals(origin.get("1").get("image")),
            attachments.get("1").get("renderTarget").strictEquals(target),
            !source.get("depthTexture").strictEquals(target.get("depthTexture")),
            target.get("depthTexture").get("renderTarget").strictEquals(target)}));
        result.set(pair.first, summary);
    }
    call(destination, "copy", {base.construct()});
    result.set("base source", flags(destination));
}

void canvasProbe(JSValue result, JSValue renderer) {
    const auto canvas = call(renderer, "getCanvasTarget"), element = canvas.get("domElement");
    call(renderer, "setPixelRatio", {2});
    call(renderer, "setScissor", {3, 1, 5, 4});
    call(renderer, "setViewport", {1, 1, 2, 2, .25, .75});
    auto resizes = JSValue::array();
    call(canvas, "addEventListener", {"resize", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        call(c[0], "push", {"resize"});
        return {};
    }, {resizes})});
    renderer.get("xr").set("isPresenting", true);
    result.set("layer size return", call(renderer, "_setXRLayerSize", {17, 11}).isUndefined());
    result.set("canvas", fields(canvas, {"_width", "_height", "_pixelRatio"}));
    result.set("element", fields(element, {"width", "height"}));
    result.set("viewport", fields(canvas.get("_viewport"), {"x", "y", "z", "w", "minDepth", "maxDepth"}));
    result.set("scissor", fields(canvas.get("_scissor"), {"x", "y", "z", "w"}));
    result.set("physical", fields(call(renderer, "getDrawingBufferSize", {nativeVector2Constructor().construct()}), {"x", "y"}));
    result.set("resize events", resizes);
    renderer.get("xr").set("isPresenting", false);
}

void wrapResetCall(JSValue object, const char* name, const JSValue& trace) {
    object.set(name, JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        call(c[0], "push", {array({c[1], self.strictEquals(c[2]), args.size() == 1 && args.front().isNull()})});
        return c[3].call(self, args);
    }, {trace, name, object, object.get(name)}));
}

void resetProbe(JSValue result, JSValue renderer) {
    const auto cache = renderer.get("_frameBufferTargets"), quads = renderer.get("_quadCache");
    const auto canvas = call(renderer, "getCanvasTarget"), canvasBuffer = call(renderer, "_getFrameBufferTarget");
    const auto destination = nativeXRRenderTargetConstructor().construct({4, 3});
    destination.get("texture").set("colorSpace", "srgb");
    call(renderer, "setOutputRenderTarget", {destination});
    const auto outputBuffer = call(renderer, "_getFrameBufferTarget");
    call(renderer, "setRenderTarget", {destination, 2, 4});
    auto trace = JSValue::array(), skipped = JSValue::object(), late = JSValue::object();
    for (auto key : {skipped, late}) {
        key.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& c) -> JSValue {
            call(c[0], "push", {c[1]});
            call(c[2], "delete", {self});
            return {};
        }, {trace, key.strictEquals(late) ? "late" : "skipped", cache}));
    }
    call(cache, "set", {skipped, true});
    call(canvasBuffer, "addEventListener", {"dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        call(c[0], "push", {array({"canvas attachment", call(c[1], "has", {c[2]})})});
        call(c[1], "delete", {c[3]});
        call(c[1], "set", {c[4], true});
        return {};
    }, {trace, cache, canvas, skipped, late})});
    call(outputBuffer, "addEventListener", {"dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        call(c[0], "push", {array({"output attachment", call(c[1], "has", {c[2]})})});
        return {};
    }, {trace, cache, destination})});
    auto data = JSValue::object(), quad = JSValue::object(), material = JSValue::object();
    material.set("dispose", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        call(c[0], "push", {array({"quad material", call(c[1], "has", {c[2]}), call(c[3], "has", {c[4]})})});
        return {};
    }, {trace, cache, destination, quads, outputBuffer}));
    quad.set("material", material);
    data.set("quad", quad);
    call(quads, "set", {outputBuffer, data});
    wrapResetCall(renderer.get("backend"), "setXRTarget", trace);
    wrapResetCall(renderer, "setOutputRenderTarget", trace);
    wrapResetCall(renderer, "setRenderTarget", trace);
    result.set("reset return", call(renderer, "_resetXRState").isUndefined());
    result.set("after reset", array({call(renderer, "getOutputRenderTarget"), call(renderer, "getRenderTarget"),
        call(renderer, "getActiveCubeFace"), call(renderer, "getActiveMipmapLevel"), cache.get("size"), quads.get("size")}));
    call(renderer, "_resetXRState");
    result.set("reset order", trace);
}
} // namespace

int main() {
    try {
        auto result = JSValue::object();
        targetProbe(result);
        WebGPURenderer renderer(VulkanRendererParameters{8, 4});
        canvasProbe(result, renderer.object());
        resetProbe(result, renderer.object());
        std::cout << result.toJSON()->dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
