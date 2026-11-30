// Pinned examples/jsm/postprocessing/SavePass.js SHA-256: 6edd6a5595119c2096356ade089087ca3de7f6ad47d3742e5d0a546e95462f3a
#include "postprocessing/SavePass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];

    pass.set("uniforms", uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")}));
    const auto parameters = JSValue::object();
    own(parameters, "uniforms", pass.get("uniforms"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    own(parameters, "blending", NoBlending);
    pass.set("material", captures[3].construct({parameters}));

    pass.set("renderTarget", arg(args, 0));
    if (pass.get("renderTarget").isUndefined()) {
        const auto options = JSValue::object();
        own(options, "type", HalfFloatType);
        own(options, "depthBuffer", false);
        pass.set("renderTarget", captures[4].construct({1, 1, options}));
        pass.get("renderTarget").get("texture").set("name", "SavePass.rt");
    }
    pass.set("needsSwap", false);
    pass.set("_fsQuad", captures[5].construct({pass.get("material")}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);
    pass.get("uniforms").get("tDiffuse").set("value", readBuffer.get("texture"));

    renderer.get("setRenderTarget").call(renderer, {pass.get("renderTarget")});
    if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    const auto quad = pass.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const auto target = pass.get("renderTarget");
    target.get("setSize").call(target, {arg(args, 0), arg(args, 1)});
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    const auto target = pass.get("renderTarget");
    target.get("dispose").call(target);
    const auto material = pass.get("material");
    material.get("dispose").call(material);
    const auto quad = pass.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

constexpr auto classSource =
    "class SavePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new save pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderTarget} [renderTarget] - The render target for saving the read buffer.\r\n"
    "\t * If not provided, the pass automatically creates a render target.\r\n"
    "\t */\r\n"
    "\tconstructor( renderTarget ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( CopyShader.uniforms );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The render target which is used to save the read buffer.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {WebGLRenderTarget}\r\n"
    "\t\t */\r\n"
    "\t\tthis.renderTarget = renderTarget;\r\n"
    "\r\n"
    "\t\tif ( this.renderTarget === undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTarget = new WebGLRenderTarget( 1, 1, { type: HalfFloatType, depthBuffer: false } ); // will be resized later\r\n"
    "\t\t\tthis.renderTarget.texture.name = 'SavePass.rt';\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten to disable the swap.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.needsSwap = false;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the save pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTarget );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the size of the pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} width - The width to set.\r\n"
    "\t * @param {number} height - The height to set.\r\n"
    "\t */\r\n"
    "\tsetSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.renderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis.renderTarget.dispose();\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTarget );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.renderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.renderTarget.dispose();\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction body, const char* source) {
    auto function = JSValue::function(body, {}, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeSavePassConstructor() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isConstructible()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "SavePass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, CopyShader::nativeCopyShader().get("CopyShader"), nativeUniformsUtils(),
         nativeShaderMaterialConstructor(), nativeWebGLRenderTargetConstructor(), nativeFullScreenQuadConstructor()}, "SavePass", 1);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);
    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}
