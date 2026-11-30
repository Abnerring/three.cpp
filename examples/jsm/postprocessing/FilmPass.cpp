// Pinned examples/jsm/postprocessing/FilmPass.js SHA-256: fa27ee6cdc1c434e03c52fbfab9c88843a23818224aaa9668e32f41270477b38
#include "postprocessing/FilmPass.h"

#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/FilmShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;
using GeometryRuntime::binary;

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    auto intensity = arg(args, 0);
    auto grayscale = arg(args, 1);
    if (intensity.isUndefined()) intensity = 0.5;
    if (grayscale.isUndefined()) grayscale = false;

    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];
    const auto clone = uniformsUtils.get("clone");
    pass.set("uniforms", clone.call(uniformsUtils, {shader.get("uniforms")}));

    auto parameters = JSValue::object();
    own(parameters, "name", shader.get("name"));
    own(parameters, "uniforms", pass.get("uniforms"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    pass.set("material", captures[3].construct({parameters}));

    pass.get("uniforms").get("intensity").set("value", intensity);
    pass.get("uniforms").get("grayscale").set("value", grayscale);

    pass.set("_fsQuad", captures[4].construct({pass.get("material")}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    pass.get("uniforms").get("tDiffuse").set("value", readBuffer.get("texture"));
    auto time = pass.get("uniforms").get("time");
    const auto previous = time.get("value");
    time.set("value", binary("+", previous, arg(args, 3)));

    if (pass.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {writeBuffer});
        if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    }
    const auto quad = pass.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    const auto material = pass.get("material");
    material.get("dispose").call(material);
    const auto quad = pass.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, const char* source) {
    auto function = JSValue::function(callback, {}, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

constexpr auto classSource =
    "class FilmPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new film pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} [intensity=0.5] - The grain intensity in the range `[0,1]` (0 = no effect, 1 = full effect).\r\n"
    "\t * @param {boolean} [grayscale=false] - Whether to apply a grayscale effect or not.\r\n"
    "\t */\r\n"
    "\tconstructor( intensity = 0.5, grayscale = false ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\tconst shader = FilmShader;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms. Use this object if you want to update the\r\n"
    "\t\t * `intensity` or `grayscale` values at runtime.\r\n"
    "\t\t * ```js\r\n"
    "\t\t * pass.uniforms.intensity.value = 1;\r\n"
    "\t\t * pass.uniforms.grayscale.value = true;\r\n"
    "\t\t * ```\r\n"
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
    "\t\t\tname: shader.name,\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: shader.vertexShader,\r\n"
    "\t\t\tfragmentShader: shader.fragmentShader\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis.uniforms.intensity.value = intensity;\r\n"
    "\t\tthis.uniforms.grayscale.value = grayscale;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the film pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer, deltaTime /*, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'time' ].value += deltaTime;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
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
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer, deltaTime /*, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'time' ].value += deltaTime;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeFilmPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "FilmPass");

    const auto base = nativePassConstructor();
    const auto shader = FilmShader::nativeFilmShader().get("FilmShader");
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        construct, {home, shader, nativeUniformsUtils(), nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()},
        "FilmPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 4, render, renderSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    module.set("FilmPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeFilmPassBinding(const std::string& name) {
    return nativeFilmPassModule().get(name);
}

JSValue nativeFilmPassConstructor() {
    return nativeFilmPassBinding("FilmPass");
}
