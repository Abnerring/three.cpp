// Pinned examples/jsm/postprocessing/TexturePass.js SHA-256: 79fb45852c58756aa0d2097bd9e62816c1070b0e862d1ccf11055d139091e1de
#include "postprocessing/TexturePass.h"

#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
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

    pass.set("map", arg(args, 0));
    const auto opacity = arg(args, 1);
    pass.set("opacity", opacity.isUndefined() ? JSValue(1) : opacity);
    pass.set("needsSwap", false);
    pass.set("uniforms", uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")}));

    const auto parameters = JSValue::object();
    own(parameters, "uniforms", pass.get("uniforms"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    own(parameters, "depthTest", false);
    own(parameters, "depthWrite", false);
    own(parameters, "premultipliedAlpha", true);
    pass.set("material", captures[3].construct({parameters}));
    pass.set("_fsQuad", captures[4].construct({nullptr}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);

    pass.get("_fsQuad").set("material", pass.get("material"));
    pass.get("uniforms").get("opacity").set("value", pass.get("opacity"));
    pass.get("uniforms").get("tDiffuse").set("value", pass.get("map"));
    pass.get("material").set("transparent", JSOperators::less(pass.get("opacity"), 1.0));

    renderer.get("setRenderTarget").call(renderer, {
        pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : arg(args, 2)
    });
    if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    const auto quad = pass.get("_fsQuad");
    quad.get("render").call(quad, {renderer});

    renderer.set("autoClear", oldAutoClear);
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    const auto material = pass.get("material");
    material.get("dispose").call(material);
    const auto quad = pass.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

constexpr auto classSource =
    "class TexturePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new texture pass.\r\n"
    "\t *\r\n"
    "\t * @param {Texture} map - The texture to render.\r\n"
    "\t * @param {number} [opacity=1] - The opacity.\r\n"
    "\t */\r\n"
    "\tconstructor( map, opacity = 1 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\tconst shader = CopyShader;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The texture to render.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Texture}\r\n"
    "\t\t */\r\n"
    "\t\tthis.map = map;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The opacity.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.opacity = opacity;\r\n"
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
    "\t\t * The pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( shader.uniforms );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: shader.vertexShader,\r\n"
    "\t\t\tfragmentShader: shader.fragmentShader,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\tpremultipliedAlpha: true\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the texture pass.\r\n"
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
    "\t\tthis._fsQuad.material = this.material;\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'opacity' ].value = this.opacity;\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = this.map;\r\n"
    "\t\tthis.material.transparent = ( this.opacity < 1.0 );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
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
    "\t\tthis._fsQuad.material = this.material;\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'opacity' ].value = this.opacity;\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = this.map;\r\n"
    "\t\tthis.material.transparent = ( this.opacity < 1.0 );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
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

JSValue nativeTexturePassConstructor() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isConstructible()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "TexturePass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, CopyShader::nativeCopyShader().get("CopyShader"), nativeUniformsUtils(),
         nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()}, "TexturePass", 1);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "dispose", 0, dispose, disposeSource);
    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}
