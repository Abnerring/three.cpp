// Pinned examples/jsm/postprocessing/DotScreenPass.js SHA-256: 03d5fb2115ed1715ac9831c0f8b8f69f795f0c0e982b68e0794ce3a69cff8fcc
#include "postprocessing/DotScreenPass.h"

#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/DotScreenShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];
    const auto clone = uniformsUtils.get("clone");
    pass.set("uniforms", clone.call(uniformsUtils, {shader.get("uniforms")}));

    const auto center = arg(args, 0);
    const auto angle = arg(args, 1);
    const auto scale = arg(args, 2);
    if (!center.isUndefined()) {
        const auto value = pass.get("uniforms").get("center").get("value");
        value.get("copy").call(value, {center});
    }
    if (!angle.isUndefined()) pass.get("uniforms").get("angle").set("value", angle);
    if (!scale.isUndefined()) pass.get("uniforms").get("scale").set("value", scale);

    auto parameters = JSValue::object();
    own(parameters, "name", shader.get("name"));
    own(parameters, "uniforms", pass.get("uniforms"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    pass.set("material", captures[3].construct({parameters}));

    pass.set("_fsQuad", captures[4].construct({pass.get("material")}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    pass.get("uniforms").get("tDiffuse").set("value", readBuffer.get("texture"));
    const auto size = pass.get("uniforms").get("tSize").get("value");
    const auto set = size.get("set");
    set.call(size, {readBuffer.get("width"), readBuffer.get("height")});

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
    "class DotScreenPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new dot screen pass.\r\n"
    "\t *\r\n"
    "\t * @param {Vector2} center - The center point.\r\n"
    "\t * @param {number} angle - The rotation of the effect in radians.\r\n"
    "\t * @param {number} scale - The scale of the effect. A higher value means smaller dots.\r\n"
    "\t */\r\n"
    "\tconstructor( center, angle, scale ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms. Use this object if you want to update the\r\n"
    "\t\t * `center`, `angle` or `scale` values at runtime.\r\n"
    "\t\t * ```js\r\n"
    "\t\t * pass.uniforms.center.value.copy( center );\r\n"
    "\t\t * pass.uniforms.angle.value = 0;\r\n"
    "\t\t * pass.uniforms.scale.value = 0.5;\r\n"
    "\t\t * ```\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( DotScreenShader.uniforms );\r\n"
    "\r\n"
    "\t\tif ( center !== undefined ) this.uniforms[ 'center' ].value.copy( center );\r\n"
    "\t\tif ( angle !== undefined ) this.uniforms[ 'angle' ].value = angle;\r\n"
    "\t\tif ( scale !== undefined ) this.uniforms[ 'scale' ].value = scale;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tname: DotScreenShader.name,\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: DotScreenShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: DotScreenShader.fragmentShader\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the dot screen pass.\r\n"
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
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'tSize' ].value.set( readBuffer.width, readBuffer.height );\r\n"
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
    "render( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'tSize' ].value.set( readBuffer.width, readBuffer.height );\r\n"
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

JSValue nativeDotScreenPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "DotScreenPass");

    const auto base = nativePassConstructor();
    const auto shader = DotScreenShader::nativeDotScreenShader().get("DotScreenShader");
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        construct, {home, shader, nativeUniformsUtils(), nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()},
        "DotScreenPass", 3);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    module.set("DotScreenPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeDotScreenPassBinding(const std::string& name) {
    return nativeDotScreenPassModule().get(name);
}

JSValue nativeDotScreenPassConstructor() {
    return nativeDotScreenPassBinding("DotScreenPass");
}
