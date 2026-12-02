// Port of src/renderers/common/RenderContext.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/RenderContext.h"

#include "core/JSIterator.h"
#include "core/JSModuleObject.h"
#include "math/Vector4.h"
#include "nodes/core/NodeUtils.h"

namespace {
using Args = std::vector<JSValue>;

// Source metadata for Function.prototype.toString.
constexpr char classSource[] =
    "class RenderContext {\r\n\r\n"
    "\t/**\r\n\t * Constructs a new render context.\r\n\t */\r\n\tconstructor() {\r\n\r\n"
    "\t\t/**\r\n\t\t * The context's ID.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t */\r\n\t\tthis.id = _id ++;\r\n\r\n"
    "\t\t/**\r\n\t\t * The MRT configuration.\r\n\t\t *\r\n\t\t * @type {?MRTNode}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.mrt = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the current active framebuffer has a color attachment.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.color = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the color attachment should be cleared or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.clearColor = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * The clear color value.\r\n\t\t *\r\n\t\t * @type {Object}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.clearColorValue = { r: 0, g: 0, b: 0, a: 1 };\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the current active framebuffer has a depth attachment.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.depth = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the depth attachment should be cleared or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.clearDepth = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * The clear depth value.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 1\r\n\t\t */\r\n\t\tthis.clearDepthValue = 1;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the current active framebuffer has a stencil attachment.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.stencil = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the stencil attachment should be cleared or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.clearStencil = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * The clear stencil value.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 1\r\n\t\t */\r\n\t\tthis.clearStencilValue = 1;\r\n\r\n"
    "\t\t/**\r\n\t\t * By default the viewport encloses the entire framebuffer If a smaller\r\n\t\t * viewport is manually defined, this property is to `true` by the renderer.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.viewport = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * The viewport value. This value is in physical pixels meaning it incorporates\r\n\t\t * the renderer's pixel ratio. The viewport property of render targets or\r\n\t\t * the renderer is in logical pixels.\r\n\t\t *\r\n\t\t * @type {Vector4}\r\n\t\t */\r\n\t\tthis.viewportValue = new Vector4();\r\n\r\n"
    "\t\t/**\r\n\t\t * When the scissor test is active and scissor rectangle smaller than the\r\n\t\t * framebuffers dimensions, this property is to `true` by the renderer.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.scissor = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * The scissor rectangle.\r\n\t\t *\r\n\t\t * @type {Vector4}\r\n\t\t */\r\n\t\tthis.scissorValue = new Vector4();\r\n\r\n"
    "\t\t/**\r\n\t\t * The active render target.\r\n\t\t *\r\n\t\t * @type {?RenderTarget}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.renderTarget = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * The textures of the active render target.\r\n\t\t * `null` when no render target is set.\r\n\t\t *\r\n\t\t * @type {?Array<Texture>}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.textures = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * The depth texture of the active render target.\r\n\t\t * `null` when no render target is set.\r\n\t\t *\r\n\t\t * @type {?DepthTexture}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.depthTexture = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * The active cube face.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.activeCubeFace = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * The active mipmap level.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.activeMipmapLevel = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * The number of MSAA samples. This value is always `1` when\r\n\t\t * MSAA isn't used.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 1\r\n\t\t */\r\n\t\tthis.sampleCount = 1;\r\n\r\n"
    "\t\t/**\r\n\t\t * The active render target's width in physical pixels.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.width = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * The active render target's height in physical pixels.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.height = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * The occlusion query count.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.occlusionQueryCount = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * The current clipping context.\r\n\t\t *\r\n\t\t * @type {?ClippingContext}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.clippingContext = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * The current camera.\r\n\t\t *\r\n\t\t * @type {?Camera}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.camera = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether a fullscreen pass is rendered or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.fullscreenPass = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * This flag can be used for type testing.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @readonly\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.isRenderContext = true;\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Returns the cache key of this render context.\r\n\t *\r\n\t * @return {number} The cache key.\r\n\t */\r\n\tgetCacheKey() {\r\n\r\n"
    "\t\treturn getCacheKey( this );\r\n\r\n"
    "\t}\r\n\r\n"
    "}";

void dataProperty(JSValue& object, const JSValue& key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(key, descriptor);
}

JSValue construct(const JSValue& receiver, const Args&, const Args& captures) {
    auto self = receiver;
    auto state = captures[0];
    const auto id = state.get("id").toNumber();
    state.set("id", id + 1);
    self.set("id", id);
    self.set("mrt", nullptr);
    self.set("color", true);
    self.set("clearColor", true);
    auto clear = JSValue::object();
    dataProperty(clear, "r", 0);
    dataProperty(clear, "g", 0);
    dataProperty(clear, "b", 0);
    dataProperty(clear, "a", 1);
    self.set("clearColorValue", clear);
    self.set("depth", true);
    self.set("clearDepth", true);
    self.set("clearDepthValue", 1);
    self.set("stencil", false);
    self.set("clearStencil", true);
    self.set("clearStencilValue", 1);
    self.set("viewport", false);
    self.set("viewportValue", captures[1].construct());
    self.set("scissor", false);
    self.set("scissorValue", captures[1].construct());
    self.set("renderTarget", nullptr);
    self.set("textures", nullptr);
    self.set("depthTexture", nullptr);
    self.set("activeCubeFace", 0);
    self.set("activeMipmapLevel", 0);
    self.set("sampleCount", 1);
    self.set("width", 0);
    self.set("height", 0);
    self.set("occlusionQueryCount", 0);
    self.set("clippingContext", nullptr);
    self.set("camera", nullptr);
    self.set("fullscreenPass", false);
    self.set("isRenderContext", true);
    return {};
}
} // namespace

JSValue nativeRenderContextCacheKey(const JSValue& renderContext) {
    const auto textures = renderContext.get("textures");
    const auto face = renderContext.get("activeCubeFace");
    const auto mip = renderContext.get("activeMipmapLevel");
    auto values = JSValue::array();
    dataProperty(values, 0, face);
    dataProperty(values, 1, mip);
    auto iterator = getJSIterator(textures);
    while (const auto texture = stepJSIterator(iterator)) {
        try {
            const auto push = values.get("push");
            push.call(values, {texture->get("id")});
        } catch (...) {
            closeJSIterator(iterator, std::current_exception());
        }
    }
    return nativeNodeUtilsBinding("hashArray").call({}, {values});
}

JSValue nativeRenderContextConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RenderContext");
    auto state = JSValue::object(nullptr);
    state.set("id", 0);
    auto constructor = JSValue::constructor(construct, {state, nativeVector4Constructor()}, "RenderContext", 0);
    constructor.setFunctionSourceText(classSource);
    auto method = JSValue::function(+[](const JSValue& self, const Args&, const Args&) {
        return nativeRenderContextCacheKey(self);
    }, {}, "getCacheKey", 0);
    method.setFunctionSourceText("getCacheKey() {\r\n\r\n\t\treturn getCacheKey( this );\r\n\r\n\t}");
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    constructor.get("prototype").defineProperty("getCacheKey", descriptor);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
