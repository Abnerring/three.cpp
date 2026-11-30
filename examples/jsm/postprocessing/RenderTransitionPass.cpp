// Pinned examples/jsm/postprocessing/RenderTransitionPass.js SHA-256: 6839b0c8c8e108783d080c89c3800842a0f1e710bf946111effcfb62088cde4c
#include "postprocessing/RenderTransitionPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"

#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    pass.set("sceneA", arg(args, 0));
    pass.set("cameraA", arg(args, 1));
    pass.set("sceneB", arg(args, 2));
    pass.set("cameraB", arg(args, 3));
    pass.set("material", pass.get("_createMaterial").call(pass));

    const auto& renderTarget = captures[1];
    pass.set("_renderTargetA", renderTarget.construct());
    pass.get("_renderTargetA").get("texture").set("type", HalfFloatType);
    pass.set("_renderTargetB", renderTarget.construct());
    pass.get("_renderTargetB").get("texture").set("type", HalfFloatType);
    pass.set("_fsQuad", captures[2].construct({pass.get("material")}));
    return pass;
}

JSValue materialUniforms(const JSValue& pass) {
    return pass.get("material").get("uniforms");
}

JSValue setTransition(const JSValue& pass, const Args& args, const Args&) {
    materialUniforms(pass).get("mixRatio").set("value", arg(args, 0));
    return {};
}

JSValue useTexture(const JSValue& pass, const Args& args, const Args&) {
    materialUniforms(pass).get("useTexture").set("value", arg(args, 0).toBoolean() ? 1 : 0);
    return {};
}

JSValue setTexture(const JSValue& pass, const Args& args, const Args&) {
    materialUniforms(pass).get("tMixTexture").set("value", arg(args, 0));
    return {};
}

JSValue setTextureThreshold(const JSValue& pass, const Args& args, const Args&) {
    materialUniforms(pass).get("threshold").set("value", arg(args, 0));
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const Args size{arg(args, 0), arg(args, 1)};
    const auto targetA = pass.get("_renderTargetA");
    targetA.get("setSize").call(targetA, size);
    const auto targetB = pass.get("_renderTargetB");
    targetB.get("setSize").call(targetB, size);
    return {};
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    renderer.get("setRenderTarget").call(renderer, {pass.get("_renderTargetA")});
    renderer.get("render").call(renderer, {pass.get("sceneA"), pass.get("cameraA")});
    renderer.get("setRenderTarget").call(renderer, {pass.get("_renderTargetB")});
    renderer.get("render").call(renderer, {pass.get("sceneB"), pass.get("cameraB")});

    const auto uniforms = pass.get("_fsQuad").get("material").get("uniforms");
    uniforms.get("tDiffuse1").set("value", pass.get("_renderTargetA").get("texture"));
    uniforms.get("tDiffuse2").set("value", pass.get("_renderTargetB").get("texture"));

    if (pass.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
        renderer.get("clear").call(renderer);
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
    const auto targetA = pass.get("_renderTargetA");
    targetA.get("dispose").call(targetA);
    const auto targetB = pass.get("_renderTargetB");
    targetB.get("dispose").call(targetB);
    const auto quad = pass.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

constexpr char vertexShader[] =
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvUv = vec2( uv.x, uv.y );\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\n"
    "\t\t\t\t}\n"
    "\t\t\t";

constexpr char fragmentShader[] =
    "\n"
    "\t\t\t\tuniform float mixRatio;\n"
    "\n"
    "\t\t\t\tuniform sampler2D tDiffuse1;\n"
    "\t\t\t\tuniform sampler2D tDiffuse2;\n"
    "\t\t\t\tuniform sampler2D tMixTexture;\n"
    "\n"
    "\t\t\t\tuniform int useTexture;\n"
    "\t\t\t\tuniform float threshold;\n"
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvec4 texel1 = texture2D( tDiffuse1, vUv );\n"
    "\t\t\t\t\tvec4 texel2 = texture2D( tDiffuse2, vUv );\n"
    "\n"
    "\t\t\t\t\tif (useTexture == 1) {\n"
    "\n"
    "\t\t\t\t\t\tvec4 transitionTexel = texture2D( tMixTexture, vUv );\n"
    "\t\t\t\t\t\tfloat r = mixRatio * ( 1.0 + threshold * 2.0 ) - threshold;\n"
    "\t\t\t\t\t\tfloat mixf = clamp( ( transitionTexel.r - r ) * ( 1.0 / threshold ), 0.0, 1.0 );\n"
    "\n"
    "\t\t\t\t\t\tgl_FragColor = mix( texel1, texel2, mixf );\n"
    "\n"
    "\t\t\t\t\t} else {\n"
    "\n"
    "\t\t\t\t\t\tgl_FragColor = mix( texel2, texel1, mixRatio );\n"
    "\n"
    "\t\t\t\t\t}\n"
    "\n"
    "\t\t\t\t}\n"
    "\t\t\t";

void uniform(JSValue uniforms, const char* name, const JSValue& value) {
    auto entry = JSValue::object();
    own(entry, "value", value);
    own(uniforms, name, entry);
}

JSValue createMaterial(const JSValue&, const Args&, const Args& captures) {
    auto uniforms = JSValue::object();
    uniform(uniforms, "tDiffuse1", nullptr);
    uniform(uniforms, "tDiffuse2", nullptr);
    uniform(uniforms, "mixRatio", 0.0);
    uniform(uniforms, "threshold", 0.1);
    uniform(uniforms, "useTexture", 1);
    uniform(uniforms, "tMixTexture", nullptr);

    auto parameters = JSValue::object();
    own(parameters, "uniforms", uniforms);
    own(parameters, "vertexShader", vertexShader);
    own(parameters, "fragmentShader", fragmentShader);
    return captures[0].construct({parameters});
}

constexpr char classSource[] =
    "class RenderTransitionPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a render transition pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} sceneA - The first scene.\r\n"
    "\t * @param {Camera} cameraA - The camera of the first scene.\r\n"
    "\t * @param {Scene} sceneB - The second scene.\r\n"
    "\t * @param {Camera} cameraB - The camera of the second scene.\r\n"
    "\t */\r\n"
    "\tconstructor( sceneA, cameraA, sceneB, cameraB ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The first scene.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Scene}\r\n"
    "\t\t */\r\n"
    "\t\tthis.sceneA = sceneA;\r\n"
    "\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The camera of the first scene.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Camera}\r\n"
    "\t\t */\r\n"
    "\t\tthis.cameraA = cameraA;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The second scene.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Scene}\r\n"
    "\t\t */\r\n"
    "\t\tthis.sceneB = sceneB;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The camera of the second scene.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Camera}\r\n"
    "\t\t */\r\n"
    "\t\tthis.cameraB = cameraB;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = this._createMaterial();\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._renderTargetA = new WebGLRenderTarget();\r\n"
    "\t\tthis._renderTargetA.texture.type = HalfFloatType;\r\n"
    "\t\tthis._renderTargetB = new WebGLRenderTarget();\r\n"
    "\t\tthis._renderTargetB.texture.type = HalfFloatType;\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the transition factor. Must be in the range `[0,1]`.\r\n"
    "\t * This value determines to what degree both scenes are mixed.\r\n"
    "\t *\r\n"
    "\t * @param {boolean|number} value - The transition factor.\r\n"
    "\t */\r\n"
    "\tsetTransition( value ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.mixRatio.value = value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Toggles the usage of a texture for the effect.\r\n"
    "\t *\r\n"
    "\t * @param {boolean} value - Whether to use a texture for the transition effect or not.\r\n"
    "\t */\r\n"
    "\tuseTexture( value ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.useTexture.value = value ? 1 : 0;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the effect texture.\r\n"
    "\t *\r\n"
    "\t * @param {Texture} value - The effect texture.\r\n"
    "\t */\r\n"
    "\tsetTexture( value ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.tMixTexture.value = value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the texture threshold. This value defines how strong the texture effects\r\n"
    "\t * the transition. Must be in the range `[0,1]` (0 means full effect, 1 means no effect).\r\n"
    "\t *\r\n"
    "\t * @param {boolean|number} value - The threshold value.\r\n"
    "\t */\r\n"
    "\tsetTextureThreshold( value ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.threshold.value = value;\r\n"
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
    "\t\tthis._renderTargetA.setSize( width, height );\r\n"
    "\t\tthis._renderTargetB.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the transition pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer/*, readBuffer , deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetA );\r\n"
    "\t\trenderer.render( this.sceneA, this.cameraA );\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetB );\r\n"
    "\t\trenderer.render( this.sceneB, this.cameraB );\r\n"
    "\r\n"
    "\t\tconst uniforms = this._fsQuad.material.uniforms;\r\n"
    "\t\tuniforms.tDiffuse1.value = this._renderTargetA.texture;\r\n"
    "\t\tuniforms.tDiffuse2.value = this._renderTargetB.texture;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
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
    "\t\tthis._renderTargetA.dispose();\r\n"
    "\t\tthis._renderTargetB.dispose();\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_createMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\ttDiffuse1: {\r\n"
    "\t\t\t\t\tvalue: null\r\n"
    "\t\t\t\t},\r\n"
    "\t\t\t\ttDiffuse2: {\r\n"
    "\t\t\t\t\tvalue: null\r\n"
    "\t\t\t\t},\r\n"
    "\t\t\t\tmixRatio: {\r\n"
    "\t\t\t\t\tvalue: 0.0\r\n"
    "\t\t\t\t},\r\n"
    "\t\t\t\tthreshold: {\r\n"
    "\t\t\t\t\tvalue: 0.1\r\n"
    "\t\t\t\t},\r\n"
    "\t\t\t\tuseTexture: {\r\n"
    "\t\t\t\t\tvalue: 1\r\n"
    "\t\t\t\t},\r\n"
    "\t\t\t\ttMixTexture: {\r\n"
    "\t\t\t\t\tvalue: null\r\n"
    "\t\t\t\t}\r\n"
    "\t\t\t},\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = vec2( uv.x, uv.y );\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\t\t\t`,\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\t\t\t\tuniform float mixRatio;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D tDiffuse1;\r\n"
    "\t\t\t\tuniform sampler2D tDiffuse2;\r\n"
    "\t\t\t\tuniform sampler2D tMixTexture;\r\n"
    "\r\n"
    "\t\t\t\tuniform int useTexture;\r\n"
    "\t\t\t\tuniform float threshold;\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvec4 texel1 = texture2D( tDiffuse1, vUv );\r\n"
    "\t\t\t\t\tvec4 texel2 = texture2D( tDiffuse2, vUv );\r\n"
    "\r\n"
    "\t\t\t\t\tif (useTexture == 1) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tvec4 transitionTexel = texture2D( tMixTexture, vUv );\r\n"
    "\t\t\t\t\t\tfloat r = mixRatio * ( 1.0 + threshold * 2.0 ) - threshold;\r\n"
    "\t\t\t\t\t\tfloat mixf = clamp( ( transitionTexel.r - r ) * ( 1.0 / threshold ), 0.0, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t\t\tgl_FragColor = mix( texel1, texel2, mixf );\r\n"
    "\r\n"
    "\t\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\t\tgl_FragColor = mix( texel2, texel1, mixRatio );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\t\t\t`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr std::string_view classText{classSource};
constexpr auto setTransitionSource = classText.substr(1402, 82);
constexpr auto useTextureSource = classText.substr(1647, 89);
constexpr auto setTextureSource = classText.substr(1838, 82);
constexpr auto setTextureThresholdSource = classText.substr(2175, 89);
constexpr auto setSizeSource = classText.substr(2414, 132);
constexpr auto renderSource = classText.substr(3060, 698);
constexpr auto disposeSource = classText.substr(3911, 144);
constexpr auto _createMaterialSource = classText.substr(4077, 1329);

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, std::string_view source, const Args& captures = {}) {
    auto function = JSValue::function(callback, captures, name, arity);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeRenderTransitionPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RenderTransitionPass");

    const auto parent = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeWebGLRenderTargetConstructor(), nativeFullScreenQuadConstructor()}, "RenderTransitionPass", 4);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    method(prototype, "setTransition", 1, setTransition, setTransitionSource);
    method(prototype, "useTexture", 1, useTexture, useTextureSource);
    method(prototype, "setTexture", 1, setTexture, setTextureSource);
    method(prototype, "setTextureThreshold", 1, setTextureThreshold, setTextureThresholdSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "render", 2, render, renderSource);
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "_createMaterial", 0, createMaterial, _createMaterialSource, {nativeShaderMaterialConstructor()});

    auto module = JSValue::object();
    own(module, "RenderTransitionPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeRenderTransitionPassBinding(const std::string& name) {
    return nativeRenderTransitionPassModule().get(name);
}

JSValue nativeRenderTransitionPassConstructor() {
    return nativeRenderTransitionPassBinding("RenderTransitionPass");
}
