// Pinned examples/jsm/postprocessing/AfterimagePass.js SHA-256: f002277259afe1b62ddbc170f2130c07ee637371c24c73e69d2799f5e5bd4b2b
#include "postprocessing/AfterimagePass.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/AfterimageShader.h"
#include "shaders/CopyShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue windowDimension(const char* name) {
    return nativeGlobalBinding("window").get(name);
}

JSValue temporalTarget(const JSValue& constructor) {
    const auto width = windowDimension("innerWidth");
    const auto height = windowDimension("innerHeight");
    const auto options = JSValue::object();
    own(options, "magFilter", NearestFilter);
    own(options, "type", HalfFloatType);
    own(options, "depthBuffer", false);
    return constructor.construct({width, height, options});
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto damp = arg(args, 0);
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& copyShader = captures[2];
    const auto& uniformsUtils = captures[3];
    const auto& material = captures[4];
    const auto& target = captures[5];
    const auto& quad = captures[6];

    pass.set("uniforms", uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")}));
    pass.set("damp", damp.isUndefined() ? JSValue(0.96) : damp);

    const auto compOptions = JSValue::object();
    own(compOptions, "uniforms", pass.get("uniforms"));
    own(compOptions, "vertexShader", shader.get("vertexShader"));
    own(compOptions, "fragmentShader", shader.get("fragmentShader"));
    pass.set("compFsMaterial", material.construct({compOptions}));

    const auto copyOptions = JSValue::object();
    own(copyOptions, "uniforms", uniformsUtils.get("clone").call(uniformsUtils, {copyShader.get("uniforms")}));
    own(copyOptions, "vertexShader", copyShader.get("vertexShader"));
    own(copyOptions, "fragmentShader", copyShader.get("fragmentShader"));
    own(copyOptions, "blending", NoBlending);
    own(copyOptions, "depthTest", false);
    own(copyOptions, "depthWrite", false);
    pass.set("copyFsMaterial", material.construct({copyOptions}));

    pass.set("_textureComp", temporalTarget(target));
    pass.set("_textureOld", temporalTarget(target));
    pass.set("_compFsQuad", quad.construct({pass.get("compFsMaterial")}));
    pass.set("_copyFsQuad", quad.construct({pass.get("copyFsMaterial")}));
    return pass;
}

JSValue getDamp(const JSValue& pass, const Args&, const Args&) {
    return pass.get("uniforms").get("damp").get("value");
}

JSValue setDamp(const JSValue& pass, const Args& args, const Args&) {
    pass.get("uniforms").get("damp").set("value", arg(args, 0));
    return {};
}

JSValue render(const JSValue& self, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    auto pass = self;

    pass.get("uniforms").get("tOld").set("value", pass.get("_textureOld").get("texture"));
    pass.get("uniforms").get("tNew").set("value", readBuffer.get("texture"));

    renderer.get("setRenderTarget").call(renderer, {pass.get("_textureComp")});
    const auto compQuad = pass.get("_compFsQuad");
    compQuad.get("render").call(compQuad, {renderer});

    pass.get("_copyFsQuad").get("material").get("uniforms").get("tDiffuse")
        .set("value", pass.get("_textureComp").get("texture"));

    if (pass.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {writeBuffer});
        if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    }
    const auto copyQuad = pass.get("_copyFsQuad");
    copyQuad.get("render").call(copyQuad, {renderer});

    const auto previous = pass.get("_textureOld");
    pass.set("_textureOld", pass.get("_textureComp"));
    pass.set("_textureComp", previous);
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    for (const auto* name : {"_textureComp", "_textureOld"}) {
        const auto target = pass.get(name);
        target.get("setSize").call(target, {width, height});
    }
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"_textureComp", "_textureOld", "compFsMaterial", "copyFsMaterial",
                             "_compFsQuad", "_copyFsQuad"}) {
        const auto resource = pass.get(name);
        resource.get("dispose").call(resource);
    }
    return {};
}

JSValue function(JSValue::NativeFunction callback, const char* name, unsigned arity, const char* source) {
    auto result = JSValue::function(callback, {}, name, arity);
    result.setFunctionSourceText(source);
    return result;
}

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, const char* source) {
    JSPropertyDescriptor descriptor;
    descriptor.value = function(callback, name, arity, source);
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

constexpr auto classSource =
    "class AfterimagePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new after image pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} [damp=0.96] - The damping intensity. A higher value means a stronger after image effect.\r\n"
    "\t */\r\n"
    "\tconstructor( damp = 0.96 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms. Use this object if you want to update the\r\n"
    "\t\t * `damp` value at runtime.\r\n"
    "\t\t * ```js\r\n"
    "\t\t * pass.uniforms.damp.value = 0.9;\r\n"
    "\t\t * ```\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( AfterimageShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis.damp = damp;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The composition material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.compFsMaterial = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: AfterimageShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: AfterimageShader.fragmentShader\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The copy material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.copyFsMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( CopyShader.uniforms ),\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._textureComp = new WebGLRenderTarget( window.innerWidth, window.innerHeight, {\r\n"
    "\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\ttype: HalfFloatType,\r\n"
    "\t\t\tdepthBuffer: false\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._textureOld = new WebGLRenderTarget( window.innerWidth, window.innerHeight, {\r\n"
    "\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\ttype: HalfFloatType,\r\n"
    "\t\t\tdepthBuffer: false\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._compFsQuad = new FullScreenQuad( this.compFsMaterial );\r\n"
    "\t\tthis._copyFsQuad = new FullScreenQuad( this.copyFsMaterial );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * The damping intensity, from 0.0 to 1.0. A higher value means a stronger after image effect.\r\n"
    "\t *\r\n"
    "\t * @type {number}\r\n"
    "\t */\r\n"
    "\tget damp() {\r\n"
    "\r\n"
    "\t\treturn this.uniforms[ 'damp' ].value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tset damp( value ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'damp' ].value = value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the after image pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive*/ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tOld' ].value = this._textureOld.texture;\r\n"
    "\t\tthis.uniforms[ 'tNew' ].value = readBuffer.texture;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._textureComp );\r\n"
    "\t\tthis._compFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\tthis._copyFsQuad.material.uniforms.tDiffuse.value = this._textureComp.texture;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._copyFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\r\n"
    "\t\t\tthis._copyFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Swap buffers.\r\n"
    "\t\tconst temp = this._textureOld;\r\n"
    "\t\tthis._textureOld = this._textureComp;\r\n"
    "\t\tthis._textureComp = temp;\r\n"
    "\t\t// Now textureOld contains the latest image, ready for the next frame.\r\n"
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
    "\t\tthis._textureComp.setSize( width, height );\r\n"
    "\t\tthis._textureOld.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis._textureComp.dispose();\r\n"
    "\t\tthis._textureOld.dispose();\r\n"
    "\r\n"
    "\t\tthis.compFsMaterial.dispose();\r\n"
    "\t\tthis.copyFsMaterial.dispose();\r\n"
    "\r\n"
    "\t\tthis._compFsQuad.dispose();\r\n"
    "\t\tthis._copyFsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto getDampSource =
    "get damp() {\r\n"
    "\r\n"
    "\t\treturn this.uniforms[ 'damp' ].value;\r\n"
    "\r\n"
    "\t}";

constexpr auto setDampSource =
    "set damp( value ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'damp' ].value = value;\r\n"
    "\r\n"
    "\t}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive*/ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tOld' ].value = this._textureOld.texture;\r\n"
    "\t\tthis.uniforms[ 'tNew' ].value = readBuffer.texture;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._textureComp );\r\n"
    "\t\tthis._compFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\tthis._copyFsQuad.material.uniforms.tDiffuse.value = this._textureComp.texture;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._copyFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\r\n"
    "\t\t\tthis._copyFsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Swap buffers.\r\n"
    "\t\tconst temp = this._textureOld;\r\n"
    "\t\tthis._textureOld = this._textureComp;\r\n"
    "\t\tthis._textureComp = temp;\r\n"
    "\t\t// Now textureOld contains the latest image, ready for the next frame.\r\n"
    "\r\n"
    "\t}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis._textureComp.setSize( width, height );\r\n"
    "\t\tthis._textureOld.setSize( width, height );\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis._textureComp.dispose();\r\n"
    "\t\tthis._textureOld.dispose();\r\n"
    "\r\n"
    "\t\tthis.compFsMaterial.dispose();\r\n"
    "\t\tthis.copyFsMaterial.dispose();\r\n"
    "\r\n"
    "\t\tthis._compFsQuad.dispose();\r\n"
    "\t\tthis._copyFsQuad.dispose();\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeAfterimagePassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "AfterimagePass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {
        home, AfterimageShader::nativeAfterimageShader().get("AfterimageShader"),
        CopyShader::nativeCopyShader().get("CopyShader"), nativeUniformsUtils(),
        nativeShaderMaterialConstructor(), nativeWebGLRenderTargetConstructor(),
        nativeFullScreenQuadConstructor()
    }, "AfterimagePass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));

    JSPropertyDescriptor damp;
    damp.getter = function(getDamp, "get damp", 0, getDampSource);
    damp.setter = function(setDamp, "set damp", 1, setDampSource);
    damp.configurable = true;
    prototype.defineProperty("damp", damp);
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    module.set("AfterimagePass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeAfterimagePassBinding(const std::string& name) {
    return nativeAfterimagePassModule().get(name);
}

JSValue nativeAfterimagePassConstructor() {
    return nativeAfterimagePassBinding("AfterimagePass");
}
