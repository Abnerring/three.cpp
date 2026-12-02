// Port of src/renderers/common/RenderContexts.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/RenderContexts.h"

#include "core/JSModuleObject.h"
#include "renderers/common/RenderContext.h"

namespace {
using Args = std::vector<JSValue>;

// Source metadata for Function.prototype.toString.
constexpr char classSource[] =
    "class RenderContexts {\r\n\r\n"
    "\t/**\r\n\t * Constructs a new render context management component.\r\n\t *\r\n\t * @param {Renderer} renderer - The renderer.\r\n\t */\r\n\tconstructor( renderer ) {\r\n\r\n"
    "\t\t/**\r\n\t\t * The renderer.\r\n\t\t *\r\n\t\t * @type {Renderer}\r\n\t\t */\r\n\t\tthis.renderer = renderer;\r\n\r\n"
    "\t\t/**\r\n\t\t * A dictionary that manages render contexts.\r\n\t\t *\r\n\t\t * @type {Object<string,RenderContext>}\r\n\t\t */\r\n\t\tthis._renderContexts = {};\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Returns a render context for the given scene, camera and render target.\r\n\t *\r\n\t * @param {?RenderTarget} [renderTarget=null] - The active render target.\r\n\t * @param {?MRTNode} [mrt=null] - The MRT configuration\r\n\t * @param {?number} [callDepth=0] - The call depth of the renderer.\r\n\t * @return {RenderContext} The render context.\r\n\t */\r\n\tget( renderTarget = null, mrt = null, callDepth = 0 ) {\r\n\r\n"
    "\t\t//\r\n\r\n"
    "\t\tlet attachmentState;\r\n\r\n"
    "\t\tif ( renderTarget === null ) {\r\n\r\n"
    "\t\t\tattachmentState = 'default';\r\n\r\n"
    "\t\t} else {\r\n\r\n"
    "\t\t\tconst format = renderTarget.texture?.format;\r\n\t\t\tconst type = renderTarget.texture?.type;\r\n\t\t\tconst count = renderTarget.textures.length;\r\n\r\n"
    "\t\t\tattachmentState = `${ count }:${ format }:${ type }:${ renderTarget.samples }:${ renderTarget.depthBuffer }:${ renderTarget.stencilBuffer }`;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\t//\r\n\r\n"
    "\t\tconst mrtState = ( mrt !== null ) ? mrt.id : 'default';\r\n\r\n"
    "\t\t//\r\n\r\n"
    "\t\tconst renderStateKey = attachmentState + '-' + mrtState + '-' + callDepth;\r\n\r\n"
    "\t\tlet renderState = this._renderContexts[ renderStateKey ];\r\n\r\n"
    "\t\tif ( renderState === undefined ) {\r\n\r\n"
    "\t\t\trenderState = new RenderContext();\r\n\t\t\trenderState.mrt = mrt;\r\n\r\n"
    "\t\t\tthis._renderContexts[ renderStateKey ] = renderState;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tif ( renderTarget !== null ) renderState.sampleCount = renderTarget.samples === 0 ? 1 : renderTarget.samples;\r\n\r\n"
    "\t\trenderState.clearDepthValue = this.renderer.getClearDepth();\r\n\t\trenderState.clearStencilValue = this.renderer.getClearStencil();\r\n\r\n"
    "\t\treturn renderState;\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Frees internal resources.\r\n\t */\r\n\tdispose() {\r\n\r\n"
    "\t\tthis._renderContexts = {};\r\n\r\n"
    "\t}\r\n\r\n"
    "}";

JSValue argument(const Args& args, std::size_t index, const JSValue& fallback) {
    return index < args.size() && !args[index].isUndefined() ? args[index] : fallback;
}

std::string attachmentState(const JSValue& target) {
    if (target.isNull()) return "default";
    const auto textureField = [&](const char* field) {
        const auto texture = target.get("texture");
        return texture.isNull() || texture.isUndefined() ? JSValue{} : texture.get(field);
    };
    const auto format = textureField("format");
    const auto type = textureField("type");
    const auto count = target.get("textures").get("length");
    auto key = count.toString();
    key += ":" + format.toString();
    key += ":" + type.toString();
    key += ":" + target.get("samples").toString();
    key += ":" + target.get("depthBuffer").toString();
    key += ":" + target.get("stencilBuffer").toString();
    return key;
}

JSValue getContext(const JSValue& self, const Args& args, const Args& captures) {
    const auto renderTarget = argument(args, 0, nullptr);
    const auto mrt = argument(args, 1, nullptr);
    const auto callDepth = argument(args, 2, 0);
    auto key = attachmentState(renderTarget);
    const auto mrtState = mrt.isNull() ? JSValue("default") : mrt.get("id");
    key += "-" + mrtState.toPrimitive().toString();
    key += "-" + callDepth.toPrimitive().toString();
    auto renderState = self.get("_renderContexts").get(key);
    if (renderState.isUndefined()) {
        renderState = captures[0].construct();
        renderState.set("mrt", mrt);
        self.get("_renderContexts").set(key, renderState);
    }
    if (!renderTarget.isNull()) {
        const auto count = renderTarget.get("samples").strictEquals(0) ? JSValue(1) : renderTarget.get("samples");
        renderState.set("sampleCount", count);
    }
    const auto depthRenderer = self.get("renderer");
    renderState.set("clearDepthValue", depthRenderer.get("getClearDepth").call(depthRenderer));
    const auto stencilRenderer = self.get("renderer");
    renderState.set("clearStencilValue", stencilRenderer.get("getClearStencil").call(stencilRenderer));
    return renderState;
}

JSValue dispose(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    self.set("_renderContexts", JSValue::object());
    return {};
}
} // namespace

JSValue nativeRenderContextsConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RenderContexts");
    auto constructor = JSValue::constructor(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        auto self = receiver;
        self.set("renderer", argument(args, 0, {}));
        self.set("_renderContexts", JSValue::object());
        return {};
    }, {}, "RenderContexts", 1);
    const std::string source(classSource);
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    const auto install = [&](const char* name, JSValue::NativeFunction body, const Args& captures) {
        auto method = JSValue::function(body, captures, name, 0);
        const auto start = source.find(std::string("\n\t") + name + "(") + 2;
        const auto end = source.find("\n\t}", start) + 3;
        method.setFunctionSourceText(source.substr(start, end - start));
        JSPropertyDescriptor descriptor;
        descriptor.value = method;
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    install("get", getContext, {nativeRenderContextConstructor()});
    install("dispose", dispose, {});
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
