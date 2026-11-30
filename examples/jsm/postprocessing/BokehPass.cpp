// Pinned examples/jsm/postprocessing/BokehPass.js SHA-256: 83f5b2e2d88299de7421a2d45ba2e1161de030e3e3cda952dede955a5df1ea57
#include "postprocessing/BokehPass.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshDepthMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/BokehShader.h"

#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

JSValue parameter(const JSValue& params, const char* name, double fallback) {
    return params.get(name).isUndefined() ? JSValue(fallback) : params.get(name);
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto scene = arg(args, 0);
    const auto camera = arg(args, 1);
    const auto params = arg(args, 2);
    pass.set("scene", scene);
    pass.set("camera", camera);

    const auto focus = parameter(params, "focus", 1.0);
    const auto aperture = parameter(params, "aperture", 0.025);
    const auto maxblur = parameter(params, "maxblur", 1.0);

    auto targetOptions = JSValue::object();
    own(targetOptions, "minFilter", NearestFilter);
    own(targetOptions, "magFilter", NearestFilter);
    own(targetOptions, "type", HalfFloatType);
    pass.set("_renderTargetDepth", captures[3].construct({1, 1, targetOptions}));
    pass.get("_renderTargetDepth").get("texture").set("name", "BokehPass.depth");

    pass.set("_materialDepth", captures[4].construct());
    pass.get("_materialDepth").set("depthPacking", RGBADepthPacking);
    pass.get("_materialDepth").set("blending", NoBlending);

    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];
    auto uniforms = uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")});
    uniforms.get("tDepth").set("value", pass.get("_renderTargetDepth").get("texture"));
    uniforms.get("focus").set("value", focus);
    uniforms.get("aspect").set("value", camera.get("aspect"));
    uniforms.get("aperture").set("value", aperture);
    uniforms.get("maxblur").set("value", maxblur);
    uniforms.get("nearClip").set("value", camera.get("near"));
    uniforms.get("farClip").set("value", camera.get("far"));

    const auto object = nativeGlobalBinding("Object");
    auto bokehOptions = JSValue::object();
    own(bokehOptions, "defines", object.get("assign").call(object, {JSValue::object(), shader.get("defines")}));
    own(bokehOptions, "uniforms", uniforms);
    own(bokehOptions, "vertexShader", shader.get("vertexShader"));
    own(bokehOptions, "fragmentShader", shader.get("fragmentShader"));
    pass.set("materialBokeh", captures[5].construct({bokehOptions}));
    pass.set("uniforms", uniforms);
    pass.set("_fsQuad", captures[6].construct({pass.get("materialBokeh")}));
    pass.set("_oldClearColor", captures[7].construct());
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);

    pass.get("scene").set("overrideMaterial", pass.get("_materialDepth"));
    renderer.get("getClearColor").call(renderer, {pass.get("_oldClearColor")});
    const auto oldClearAlpha = renderer.get("getClearAlpha").call(renderer);
    const auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);
    renderer.get("setClearColor").call(renderer, {0xffffff});
    renderer.get("setClearAlpha").call(renderer, {1.0});
    renderer.get("setRenderTarget").call(renderer, {pass.get("_renderTargetDepth")});
    renderer.get("clear").call(renderer);
    renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});

    pass.get("uniforms").get("tColor").set("value", readBuffer.get("texture"));
    pass.get("uniforms").get("nearClip").set("value", pass.get("camera").get("near"));
    pass.get("uniforms").get("farClip").set("value", pass.get("camera").get("far"));
    if (pass.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {writeBuffer});
        renderer.get("clear").call(renderer);
    }

    const auto quad = pass.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    pass.get("scene").set("overrideMaterial", nullptr);
    renderer.get("setClearColor").call(renderer, {pass.get("_oldClearColor")});
    renderer.get("setClearAlpha").call(renderer, {oldClearAlpha});
    renderer.set("autoClear", oldAutoClear);
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    pass.get("materialBokeh").get("uniforms").get("aspect").set("value", binary("/", width, height));
    const auto target = pass.get("_renderTargetDepth");
    target.get("setSize").call(target, {width, height});
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"_renderTargetDepth", "_materialDepth", "materialBokeh", "_fsQuad"}) {
        const auto resource = pass.get(name);
        resource.get("dispose").call(resource);
    }
    return {};
}

constexpr char classSource[] =
    "class BokehPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new Bokeh pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to render the DOF for.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {BokehPass~Options} params - The pass options.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, params ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render the DOF for.\r\n"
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
    "\t\tconst focus = ( params.focus !== undefined ) ? params.focus : 1.0;\r\n"
    "\t\tconst aperture = ( params.aperture !== undefined ) ? params.aperture : 0.025;\r\n"
    "\t\tconst maxblur = ( params.maxblur !== undefined ) ? params.maxblur : 1.0;\r\n"
    "\r\n"
    "\t\t// render targets\r\n"
    "\r\n"
    "\t\tthis._renderTargetDepth = new WebGLRenderTarget( 1, 1, { // will be resized later\r\n"
    "\t\t\tminFilter: NearestFilter,\r\n"
    "\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\ttype: HalfFloatType\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._renderTargetDepth.texture.name = 'BokehPass.depth';\r\n"
    "\r\n"
    "\t\t// depth material\r\n"
    "\r\n"
    "\t\tthis._materialDepth = new MeshDepthMaterial();\r\n"
    "\t\tthis._materialDepth.depthPacking = RGBADepthPacking;\r\n"
    "\t\tthis._materialDepth.blending = NoBlending;\r\n"
    "\r\n"
    "\t\t// bokeh material\r\n"
    "\r\n"
    "\t\tconst bokehUniforms = UniformsUtils.clone( BokehShader.uniforms );\r\n"
    "\r\n"
    "\t\tbokehUniforms[ 'tDepth' ].value = this._renderTargetDepth.texture;\r\n"
    "\r\n"
    "\t\tbokehUniforms[ 'focus' ].value = focus;\r\n"
    "\t\tbokehUniforms[ 'aspect' ].value = camera.aspect;\r\n"
    "\t\tbokehUniforms[ 'aperture' ].value = aperture;\r\n"
    "\t\tbokehUniforms[ 'maxblur' ].value = maxblur;\r\n"
    "\t\tbokehUniforms[ 'nearClip' ].value = camera.near;\r\n"
    "\t\tbokehUniforms[ 'farClip' ].value = camera.far;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass bokeh material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.materialBokeh = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, BokehShader.defines ),\r\n"
    "\t\t\tuniforms: bokehUniforms,\r\n"
    "\t\t\tvertexShader: BokehShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: BokehShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms.  Use this object if you want to update the\r\n"
    "\t\t * `focus`, `aperture` or `maxblur` values at runtime.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * pass.uniforms.focus.value = focus;\r\n"
    "\t\t * pass.uniforms.aperture.value = aperture;\r\n"
    "\t\t * pass.uniforms.maxblur.value = maxblur;\r\n"
    "\t\t * ```\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = bokehUniforms;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.materialBokeh );\r\n"
    "\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the Bokeh pass.\r\n"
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
    "\t\t// Render depth into texture\r\n"
    "\r\n"
    "\t\tthis.scene.overrideMaterial = this._materialDepth;\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tconst oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( 0xffffff );\r\n"
    "\t\trenderer.setClearAlpha( 1.0 );\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetDepth );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\r\n"
    "\t\t// Render bokeh composite\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tColor' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'nearClip' ].value = this.camera.near;\r\n"
    "\t\tthis.uniforms[ 'farClip' ].value = this.camera.far;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.scene.overrideMaterial = null;\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor );\r\n"
    "\t\trenderer.setClearAlpha( oldClearAlpha );\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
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
    "\t\tthis.materialBokeh.uniforms[ 'aspect' ].value = width / height;\r\n"
    "\r\n"
    "\t\tthis._renderTargetDepth.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis._renderTargetDepth.dispose();\r\n"
    "\r\n"
    "\t\tthis._materialDepth.dispose();\r\n"
    "\t\tthis.materialBokeh.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr std::string_view classText{classSource};
constexpr auto renderSource = classText.substr(2933, 1158);
constexpr auto setSizeSource = classText.substr(4241, 156);
constexpr auto disposeSource = classText.substr(4550, 155);

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, std::string_view source) {
    auto function = JSValue::function(callback, {}, name, arity);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeBokehPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "BokehPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, BokehShader::nativeBokehShader().get("BokehShader"), nativeUniformsUtils(),
         nativeWebGLRenderTargetConstructor(), nativeMeshDepthMaterialConstructor(), nativeShaderMaterialConstructor(),
         nativeFullScreenQuadConstructor(), nativeColorConstructor()}, "BokehPass", 3);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    own(module, "BokehPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeBokehPassBinding(const std::string& name) {
    return nativeBokehPassModule().get(name);
}

JSValue nativeBokehPassConstructor() {
    return nativeBokehPassBinding("BokehPass");
}
