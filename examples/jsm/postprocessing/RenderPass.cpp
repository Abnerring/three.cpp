// Pinned examples/jsm/postprocessing/RenderPass.js SHA-256: 45498dbe5b68153cb73dcbf75c09a54c126289188fee7d2dcda884bdefd20156
#include "postprocessing/RenderPass.h"

#include "math/Color.h"
#include "postprocessing/Pass.h"

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t i) {
    return i < args.size() ? args[i] : JSValue{};
}

JSValue nullableArg(const Args& args, std::size_t i) {
    auto value = arg(args, i);
    return value.isUndefined() ? JSValue(nullptr) : value;
}

bool equalsTrue(const JSValue& value) {
    const auto primitive = value.toPrimitive();
    return !primitive.isNull() && !primitive.isUndefined() && !primitive.isSymbol() && primitive.toNumber() == 1;
}

JSValue constructRenderPass(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    pass.set("scene", arg(args, 0));
    pass.set("camera", arg(args, 1));
    pass.set("overrideMaterial", nullableArg(args, 2));
    pass.set("clearColor", nullableArg(args, 3));
    pass.set("clearAlpha", nullableArg(args, 4));
    pass.set("clear", true);
    pass.set("clearDepth", false);
    pass.set("needsSwap", false);
    pass.set("isRenderPass", true);
    pass.set("_oldClearColor", captures[1].construct());
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);
    JSValue oldClearAlpha, oldOverrideMaterial;

    if (!pass.get("overrideMaterial").isNull()) {
        oldOverrideMaterial = pass.get("scene").get("overrideMaterial");
        auto scene = pass.get("scene");
        scene.set("overrideMaterial", pass.get("overrideMaterial"));
    }
    if (!pass.get("clearColor").isNull()) {
        renderer.get("getClearColor").call(renderer, {pass.get("_oldClearColor")});
        renderer.get("setClearColor").call(renderer, {
            pass.get("clearColor"), renderer.get("getClearAlpha").call(renderer)
        });
    }
    if (!pass.get("clearAlpha").isNull()) {
        oldClearAlpha = renderer.get("getClearAlpha").call(renderer);
        renderer.get("setClearAlpha").call(renderer, {pass.get("clearAlpha")});
    }
    if (equalsTrue(pass.get("clearDepth"))) {
        renderer.get("clearDepth").call(renderer);
    }

    renderer.get("setRenderTarget").call(renderer, {
        pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : arg(args, 2)
    });
    if (pass.get("clear").strictEquals(true)) {
        renderer.get("clear").call(renderer, {
            renderer.get("autoClearColor"), renderer.get("autoClearDepth"), renderer.get("autoClearStencil")
        });
    }
    renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});

    if (!pass.get("clearColor").isNull()) {
        renderer.get("setClearColor").call(renderer, {pass.get("_oldClearColor")});
    }
    if (!pass.get("clearAlpha").isNull()) {
        renderer.get("setClearAlpha").call(renderer, {oldClearAlpha});
    }
    if (!pass.get("overrideMaterial").isNull()) {
        auto scene = pass.get("scene");
        scene.set("overrideMaterial", oldOverrideMaterial);
    }
    renderer.set("autoClear", oldAutoClear);
    return {};
}

constexpr auto classSource =
"class RenderPass extends Pass {\r\n"
"\r\n"
"\t/**\r\n"
"\t * Constructs a new render pass.\r\n"
"\t *\r\n"
"\t * @param {Scene} scene - The scene to render.\r\n"
"\t * @param {Camera} camera - The camera.\r\n"
"\t * @param {?Material} [overrideMaterial=null] - The override material. If set, this material is used\r\n"
"\t * for all objects in the scene.\r\n"
"\t * @param {?(number|Color|string)} [clearColor=null] - The clear color of the render pass.\r\n"
"\t * @param {?number} [clearAlpha=null] - The clear alpha of the render pass.\r\n"
"\t */\r\n"
"\tconstructor( scene, camera, overrideMaterial = null, clearColor = null, clearAlpha = null ) {\r\n"
"\r\n"
"\t\tsuper();\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The scene to render.\r\n"
"\t\t *\r\n"
"\t\t * @type {Scene}\r\n"
"\t\t */\r\n"
"\t\tthis.scene = scene;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The camera.\r\n"
"\t\t *\r\n"
"\t\t * @type {Camera}\r\n"
"\t\t */\r\n"
"\t\tthis.camera = camera;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The override material. If set, this material is used\r\n"
"\t\t * for all objects in the scene.\r\n"
"\t\t *\r\n"
"\t\t * @type {?Material}\r\n"
"\t\t * @default null\r\n"
"\t\t */\r\n"
"\t\tthis.overrideMaterial = overrideMaterial;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The clear color of the render pass.\r\n"
"\t\t *\r\n"
"\t\t * @type {?(number|Color|string)}\r\n"
"\t\t * @default null\r\n"
"\t\t */\r\n"
"\t\tthis.clearColor = clearColor;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The clear alpha of the render pass.\r\n"
"\t\t *\r\n"
"\t\t * @type {?number}\r\n"
"\t\t * @default null\r\n"
"\t\t */\r\n"
"\t\tthis.clearAlpha = clearAlpha;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * Overwritten to perform a clear operation by default.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @default true\r\n"
"\t\t */\r\n"
"\t\tthis.clear = true;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * If set to `true`, only the depth can be cleared when `clear` is to `false`.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @default false\r\n"
"\t\t */\r\n"
"\t\tthis.clearDepth = false;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * Overwritten to disable the swap.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @default false\r\n"
"\t\t */\r\n"
"\t\tthis.needsSwap = false;\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * This flag indicates that this pass renders the scene itself.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @readonly\r\n"
"\t\t * @default true\r\n"
"\t\t */\r\n"
"\t\tthis.isRenderPass = true;\r\n"
"\r\n"
"\t\tthis._oldClearColor = new Color();\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"\t/**\r\n"
"\t * Performs a beauty pass with the configured scene and camera.\r\n"
"\t *\r\n"
"\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
"\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
"\t * destination for the pass.\r\n"
"\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
"\t * previous pass from this buffer.\r\n"
"\t * @param {number} deltaTime - The delta time in seconds.\r\n"
"\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
"\t */\r\n"
"\trender( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
"\r\n"
"\t\tconst oldAutoClear = renderer.autoClear;\r\n"
"\t\trenderer.autoClear = false;\r\n"
"\r\n"
"\t\tlet oldClearAlpha, oldOverrideMaterial;\r\n"
"\r\n"
"\t\tif ( this.overrideMaterial !== null ) {\r\n"
"\r\n"
"\t\t\toldOverrideMaterial = this.scene.overrideMaterial;\r\n"
"\r\n"
"\t\t\tthis.scene.overrideMaterial = this.overrideMaterial;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearColor !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
"\t\t\trenderer.setClearColor( this.clearColor, renderer.getClearAlpha() );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearAlpha !== null ) {\r\n"
"\r\n"
"\t\t\toldClearAlpha = renderer.getClearAlpha();\r\n"
"\t\t\trenderer.setClearAlpha( this.clearAlpha );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearDepth == true ) {\r\n"
"\r\n"
"\t\t\trenderer.clearDepth();\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
"\r\n"
"\t\tif ( this.clear === true ) {\r\n"
"\r\n"
"\t\t\t// TODO: Avoid using autoClear properties, see https://github.com/mrdoob/three.js/pull/15571#issuecomment-465669600\r\n"
"\t\t\trenderer.clear( renderer.autoClearColor, renderer.autoClearDepth, renderer.autoClearStencil );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\t// restore\r\n"
"\r\n"
"\t\tif ( this.clearColor !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.setClearColor( this._oldClearColor );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearAlpha !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.setClearAlpha( oldClearAlpha );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.overrideMaterial !== null ) {\r\n"
"\r\n"
"\t\t\tthis.scene.overrideMaterial = oldOverrideMaterial;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.autoClear = oldAutoClear;\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"}";

constexpr auto renderSource =
"render( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
"\r\n"
"\t\tconst oldAutoClear = renderer.autoClear;\r\n"
"\t\trenderer.autoClear = false;\r\n"
"\r\n"
"\t\tlet oldClearAlpha, oldOverrideMaterial;\r\n"
"\r\n"
"\t\tif ( this.overrideMaterial !== null ) {\r\n"
"\r\n"
"\t\t\toldOverrideMaterial = this.scene.overrideMaterial;\r\n"
"\r\n"
"\t\t\tthis.scene.overrideMaterial = this.overrideMaterial;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearColor !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
"\t\t\trenderer.setClearColor( this.clearColor, renderer.getClearAlpha() );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearAlpha !== null ) {\r\n"
"\r\n"
"\t\t\toldClearAlpha = renderer.getClearAlpha();\r\n"
"\t\t\trenderer.setClearAlpha( this.clearAlpha );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearDepth == true ) {\r\n"
"\r\n"
"\t\t\trenderer.clearDepth();\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
"\r\n"
"\t\tif ( this.clear === true ) {\r\n"
"\r\n"
"\t\t\t// TODO: Avoid using autoClear properties, see https://github.com/mrdoob/three.js/pull/15571#issuecomment-465669600\r\n"
"\t\t\trenderer.clear( renderer.autoClearColor, renderer.autoClearDepth, renderer.autoClearStencil );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\t// restore\r\n"
"\r\n"
"\t\tif ( this.clearColor !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.setClearColor( this._oldClearColor );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.clearAlpha !== null ) {\r\n"
"\r\n"
"\t\t\trenderer.setClearAlpha( oldClearAlpha );\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tif ( this.overrideMaterial !== null ) {\r\n"
"\r\n"
"\t\t\tthis.scene.overrideMaterial = oldOverrideMaterial;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\trenderer.autoClear = oldAutoClear;\r\n"
"\r\n"
"\t}";
} // namespace

JSValue nativeRenderPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "RenderPass");

    const auto parent = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(constructRenderPass, {home, nativeColorConstructor()}, "RenderPass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));

    auto method = JSValue::function(render, {}, "render", 3);
    method.setFunctionSourceText(renderSource);
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    descriptor.enumerable = false;
    prototype.defineProperty("render", descriptor);

    auto module = JSValue::object();
    module.set("RenderPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeRenderPassBinding(const std::string& name) {
    return nativeRenderPassModule().get(name);
}

JSValue nativeRenderPassConstructor() {
    return nativeRenderPassBinding("RenderPass");
}
