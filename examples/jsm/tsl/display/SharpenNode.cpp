#include "tsl/display/SharpenNode.h"

#include "constants.h"
#include "core/RenderTarget.h"
#include "materials/nodes/NodeMaterial.h"
#include "math/Vector2.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/accessors/TextureSizeNode.h"
#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/core/constants.h"
#include "nodes/display/PassNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/RTTNode.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "renderers/common/QuadMesh.h"
#include "renderers/common/RendererUtils.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue rcas(const JSValue&, const Args&, const Args& captures) {
    const auto& self = captures[0];
    const auto& image = captures[1];
    const auto& tsl = captures[2];
    const auto call = [&](const char* name, const Args& args) { return tsl.get(name).call({}, args); };
    const auto constant = [](const JSValue& value) { return invoke(value, "toConst")(); };
    const auto min = [&](const JSValue& a, const JSValue& b) { return call("min", {a, b}); };
    const auto max = [&](const JSValue& a, const JSValue& b) { return call("max", {a, b}); };
    const auto add = [](const JSValue& a, const JSValue& b) { return invoke(a, "add")({b}); };
    const auto sub = [](const JSValue& a, const JSValue& b) { return invoke(a, "sub")({b}); };
    const auto mul = [](const JSValue& a, const JSValue& b) { return invoke(a, "mul")({b}); };
    const auto div = [](const JSValue& a, const JSValue& b) { return invoke(a, "div")({b}); };

    const auto uv = nativeUVBinding("uv").call();
    const auto load = nativeTextureNodeBinding("textureLoad");
    const auto texSize = nativeTextureSizeNodeBinding("textureSize").call({}, {load.call({}, {image})});
    const auto coordinate = [&](const char* axis) {
        return call("int", {call("floor", {mul(uv.get(axis), texSize.get(axis))})});
    };
    const auto p = constant(call("ivec2", {coordinate("x"), coordinate("y")}));
    const auto neighbor = [&](int x, int y) {
        return load.call({}, {image, add(p, call("ivec2", {x, y}))});
    };
    const auto e = load.call({}, {image, p});
    const auto b = neighbor(0, -1), d = neighbor(-1, 0), f = neighbor(1, 0), h = neighbor(0, 1);
    const auto luma = [&](const JSValue& s) {
        return add(s.get("g"), mul(add(s.get("b"), s.get("r")), .5));
    };
    const auto bL = luma(b), dL = luma(d), eL = luma(e), fL = luma(f), hL = luma(h);

    const auto con = constant(call("exp2", {invoke(self.get("sharpness"), "negate")()}));
    // TSL records expressions on the active stack in evaluation order.
    const auto minBD = min(b.get("rgb"), d.get("rgb")), minFH = min(f.get("rgb"), h.get("rgb"));
    const auto mn4 = constant(min(minBD, minFH));
    const auto maxBD = max(b.get("rgb"), d.get("rgb")), maxFH = max(f.get("rgb"), h.get("rgb"));
    const auto mx4 = constant(max(maxBD, maxFH));
    const auto limit = constant(call("float", {.25 - 1.0 / 16.0}));
    const auto minCenter = min(mn4, e.get("rgb"));
    const auto hitMin = constant(div(minCenter, mul(mx4, 4)));
    const auto white = call("vec3", {1});
    const auto headroom = sub(white, max(mx4, e.get("rgb")));
    const auto hitMax = constant(div(headroom, sub(mul(mn4, 4), 4)));
    const auto lobeRGB = constant(max(invoke(hitMin, "negate")(), hitMax));
    const auto lowerLimit = invoke(limit, "negate")();
    const auto peak = max(lobeRGB.get("r"), max(lobeRGB.get("g"), lobeRGB.get("b")));
    const auto lobe = constant(mul(max(lowerLimit, min(peak, call("float", {0}))), con));

    const auto nz = constant(sub(mul(add(add(add(bL, dL), fL), hL), .25), eL));
    const auto highBD = max(bL, dL);
    const auto high = max(highBD, max(eL, max(fL, hL)));
    const auto lowBD = min(bL, dL);
    const auto low = min(lowBD, min(eL, min(fL, hL)));
    const auto range = constant(sub(high, low));
    const auto one = call("float", {1});
    const auto absoluteNoise = call("abs", {nz});
    const auto noise = div(absoluteNoise, max(range, call("float", {1.0 / 65536.0})));
    const auto nzFactor = constant(sub(one, mul(invoke(noise, "saturate")(), .5)));
    const auto denoise = invoke(self.get("denoise"), "equal")({true});
    const auto weight = constant(invoke(denoise, "select")({mul(lobe, nzFactor), lobe}));
    const auto ring = add(add(add(b.get("rgb"), d.get("rgb")), f.get("rgb")), h.get("rgb"));
    const auto weighted = add(mul(ring, weight), e.get("rgb"));
    const auto result = constant(div(weighted, add(mul(weight, 4), 1)));
    return call("vec4", {result, e.get("a")});
}

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = superConstruct(target, captures, {"vec4"});
    self.set("isSharpenNode", true);
    self.set("textureNode", arg(args, 0));
    const auto wrap = nativeTSLBaseBinding("nodeObject");
    self.set("sharpness", wrap.call({}, {arg(args, 1, .2)}));
    self.set("denoise", wrap.call({}, {arg(args, 2, false)}));
    auto options = JSValue::object();
    own(options, "depthBuffer", false);
    own(options, "type", static_cast<double>(HalfFloatType));
    const auto renderTarget = nativeRenderTargetConstructor().construct({1, 1, options});
    self.set("_renderTarget", renderTarget);
    renderTarget.get("texture").set("name", "SharpenNode.output");
    self.set("_textureNode", nativePassNodeBinding("passTexture").call({}, {self, renderTarget.get("texture")}));
    self.set("_material", nullptr);
    self.set("updateBeforeType", nativeNodeConstantsBinding("NodeUpdateType").get("FRAME"));
    return self;
}

JSValue method(const JSValue& receiver, const Args& args, const Args& captures) {
    const auto& name = captures[0];
    auto self = receiver;
    if (name.strictEquals("getTextureNode")) return self.get("_textureNode");
    if (name.strictEquals("setSize")) {
        invoke(self.get("_renderTarget"), "setSize")({arg(args, 0), arg(args, 1)});
    } else if (name.strictEquals("updateBefore")) {
        auto scope = captures[2];
        const auto renderer = arg(args, 0).get("renderer");
        scope.set("rendererState", nativeRendererUtilsBinding("resetRendererState").call({}, {renderer, scope.get("rendererState")}));
        const auto size = scope.get("size");
        invoke(renderer, "getDrawingBufferSize")({size});
        invoke(self, "setSize")({size.get("x"), size.get("y")});
        invoke(renderer, "setRenderTarget")({self.get("_renderTarget")});
        auto quad = scope.get("quad");
        quad.set("material", self.get("_material"));
        quad.set("name", "Sharpen [ RCAS ]");
        invoke(quad, "render")({renderer});
        nativeRendererUtilsBinding("restoreRendererState").call({}, {renderer, scope.get("rendererState")});
    } else if (name.strictEquals("setup")) {
        const auto builder = arg(args, 0);
        const auto texture = self.get("textureNode");
        const auto tsl = nativeTSLBase();
        const auto shader = tsl.get("Fn").call({}, {JSValue::function(rcas, {self, texture.get("value"), tsl}, "", 0)});
        auto material = self.get("_material");
        if (!material.toBoolean()) {
            material = nativeNodeMaterialConstructor().construct();
            self.set("_material", material);
        }
        material.set("contextNode", tsl.get("context").call({}, {invoke(builder, "getSharedContext")()}));
        material.set("fragmentNode", shader.call());
        material.set("name", "Sharpen_RCAS");
        material.set("needsUpdate", true);
        invoke(builder, "getNodeProperties")({self}).set("textureNode", texture);
        return self.get("_textureNode");
    } else if (name.strictEquals("dispose")) {
        superMethod(self, "dispose", captures, {});
        invoke(self.get("_renderTarget"), "dispose")();
        const auto material = self.get("_material");
        if (!material.isNull()) invoke(material, "dispose")();
    }
    return {};
}
}

JSValue nativeSharpenNodeModule() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue cached;
    if (auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope init(initializing, "SharpenNode module");
    auto scope = JSValue::object(nullptr);
    own(scope, "quad", nativeQuadMeshConstructor().construct());
    own(scope, "size", nativeVector2Constructor().construct());
    const auto ctor = makeConstructor("SharpenNode", 1, construct,
        {{"setSize", 2}, {"updateBefore", 1}, {"getTextureNode", 0}, {"setup", 1}, {"dispose", 0}}, method, {scope});
    auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "sharpen", JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        const auto texture = captures[1].call({}, {arg(args, 0)});
        return captures[0].construct({texture, arg(args, 1), arg(args, 2)});
    }, {ctor, nativeRTTNodeBinding("convertToTexture")}, "sharpen", 3));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeSharpenNodeBinding(const std::string& name) { return nativeSharpenNodeModule().get(name); }
JSValue nativeSharpenNodeConstructor() { return nativeSharpenNodeBinding("default"); }
