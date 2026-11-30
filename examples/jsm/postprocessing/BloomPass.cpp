// Pinned examples/jsm/postprocessing/BloomPass.js SHA-256: 240b3883842fd678620f276b2de6e30264c5946a9d521192d71ac5aa9f5d6d88
#include "postprocessing/BloomPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "math/Vector2.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/ConvolutionShader.h"

#include <algorithm>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

constexpr auto vertexShader =
    "\n"
    "\n"
    "\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\tvoid main() {\n"
    "\n"
    "\t\t\tvUv = uv;\n"
    "\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\n"
    "\t\t}";

constexpr auto fragmentShader =
    "\n"
    "\n"
    "\t\tuniform float strength;\n"
    "\n"
    "\t\tuniform sampler2D tDiffuse;\n"
    "\n"
    "\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\tvoid main() {\n"
    "\n"
    "\t\t\tvec4 texel = texture2D( tDiffuse, vUv );\n"
    "\t\t\tgl_FragColor = strength * texel;\n"
    "\n"
    "\t\t}";

JSValue combineShader() {
    auto shader = JSValue::object();
    auto uniforms = JSValue::object();
    auto diffuse = JSValue::object();
    auto strength = JSValue::object();
    own(diffuse, "value", nullptr);
    own(strength, "value", 1);
    own(uniforms, "tDiffuse", diffuse);
    own(uniforms, "strength", strength);
    own(shader, "name", "CombineShader");
    own(shader, "uniforms", uniforms);
    own(shader, "vertexShader", vertexShader);
    own(shader, "fragmentShader", fragmentShader);
    return shader;
}

JSValue gauss(double x, const JSValue& sigma) {
    const auto math = nativeGlobalBinding("Math");
    const auto exp = math.get("exp");
    const auto denominator = binary("*", binary("*", 2.0, sigma), sigma);
    return exp.call(math, {binary("/", -(x * x), denominator)});
}

JSValue buildKernel(const JSValue& sigma) {
    const auto math = nativeGlobalBinding("Math");
    const auto ceil = math.get("ceil");
    const auto radius = ceil.call(math, {binary("*", sigma, 3.0)});
    constexpr double maxKernelSize = 25;
    const auto kernelSize = std::min(binary("+", binary("*", 2.0, radius), 1).toNumber(), maxKernelSize);
    const auto halfWidth = (kernelSize - 1) * 0.5;

    auto values = nativeGlobalBinding("Array").construct({kernelSize});
    JSValue sum = 0;
    for (int i = 0; i < kernelSize; ++i) {
        values.set(JSValue(i), gauss(i - halfWidth, sigma));
        sum = binary("+", sum, values.get(JSValue(i)));
    }
    for (int i = 0; i < kernelSize; ++i) {
        const JSValue index(i);
        values.set(index, binary("/", values.get(index), sum));
    }
    return values;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    auto strength = arg(args, 0);
    auto kernelSize = arg(args, 1);
    auto sigma = arg(args, 2);
    if (strength.isUndefined()) strength = 1;
    if (kernelSize.isUndefined()) kernelSize = 25;
    if (sigma.isUndefined()) sigma = 4;

    const auto home = captures[0].getInternalSlot("constructor");
    auto pass = home.getPrototype().construct({}, newTarget);
    const auto& combine = captures[1];
    const auto& convolution = captures[2];
    const auto& uniformsUtils = captures[3];
    const auto& shaderMaterial = captures[4];
    const auto& renderTarget = captures[5];

    pass.set("combineUniforms", uniformsUtils.get("clone").call(uniformsUtils, {combine.get("uniforms")}));
    pass.get("combineUniforms").get("strength").set("value", strength);

    auto combineParameters = JSValue::object();
    own(combineParameters, "name", combine.get("name"));
    own(combineParameters, "uniforms", pass.get("combineUniforms"));
    own(combineParameters, "vertexShader", combine.get("vertexShader"));
    own(combineParameters, "fragmentShader", combine.get("fragmentShader"));
    own(combineParameters, "blending", AdditiveBlending);
    own(combineParameters, "transparent", true);
    pass.set("materialCombine", shaderMaterial.construct({combineParameters}));

    pass.set("convolutionUniforms", uniformsUtils.get("clone").call(uniformsUtils, {convolution.get("uniforms")}));
    pass.get("convolutionUniforms").get("uImageIncrement").set("value", home.get("blurX"));
    pass.get("convolutionUniforms").get("cKernel").set("value", buildKernel(sigma));

    auto convolutionParameters = JSValue::object();
    own(convolutionParameters, "name", convolution.get("name"));
    own(convolutionParameters, "uniforms", pass.get("convolutionUniforms"));
    own(convolutionParameters, "vertexShader", convolution.get("vertexShader"));
    own(convolutionParameters, "fragmentShader", convolution.get("fragmentShader"));
    auto defines = JSValue::object();
    own(defines, "KERNEL_SIZE_FLOAT", kernelSize.get("toFixed").call(kernelSize, {1}));
    own(defines, "KERNEL_SIZE_INT", kernelSize.get("toFixed").call(kernelSize, {0}));
    own(convolutionParameters, "defines", defines);
    pass.set("materialConvolution", shaderMaterial.construct({convolutionParameters}));
    pass.set("needsSwap", false);

    auto optionsX = JSValue::object();
    own(optionsX, "type", HalfFloatType);
    own(optionsX, "depthBuffer", false);
    pass.set("_renderTargetX", renderTarget.construct({1, 1, optionsX}));
    pass.get("_renderTargetX").get("texture").set("name", "BloomPass.x");

    auto optionsY = JSValue::object();
    own(optionsY, "type", HalfFloatType);
    own(optionsY, "depthBuffer", false);
    pass.set("_renderTargetY", renderTarget.construct({1, 1, optionsY}));
    pass.get("_renderTargetY").get("texture").set("name", "BloomPass.y");

    pass.set("_fsQuad", captures[6].construct({nullptr}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args& captures) {
    const auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);
    const auto maskActive = arg(args, 4);
    const auto home = captures[0].getInternalSlot("constructor");
    const auto stencilTest = [&](bool enabled) {
        const auto stencil = renderer.get("state").get("buffers").get("stencil");
        stencil.get("setTest").call(stencil, {enabled});
    };
    const auto drawQuad = [&] {
        const auto quad = pass.get("_fsQuad");
        quad.get("render").call(quad, {renderer});
    };
    if (maskActive.toBoolean()) stencilTest(false);

    pass.get("_fsQuad").set("material", pass.get("materialConvolution"));
    pass.get("convolutionUniforms").get("tDiffuse").set("value", readBuffer.get("texture"));
    pass.get("convolutionUniforms").get("uImageIncrement").set("value", home.get("blurX"));
    renderer.get("setRenderTarget").call(renderer, {pass.get("_renderTargetX")});
    renderer.get("clear").call(renderer);
    drawQuad();

    pass.get("convolutionUniforms").get("tDiffuse").set("value", pass.get("_renderTargetX").get("texture"));
    pass.get("convolutionUniforms").get("uImageIncrement").set("value", home.get("blurY"));
    renderer.get("setRenderTarget").call(renderer, {pass.get("_renderTargetY")});
    renderer.get("clear").call(renderer);
    drawQuad();

    pass.get("_fsQuad").set("material", pass.get("materialCombine"));
    pass.get("combineUniforms").get("tDiffuse").set("value", pass.get("_renderTargetY").get("texture"));
    if (maskActive.toBoolean()) stencilTest(true);
    renderer.get("setRenderTarget").call(renderer, {readBuffer});
    if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    drawQuad();
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const Args size{arg(args, 0), arg(args, 1)};
    for (const auto* key : {"_renderTargetX", "_renderTargetY"}) {
        const auto target = pass.get(key);
        target.get("setSize").call(target, size);
    }
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* key : {"_renderTargetX", "_renderTargetY", "materialCombine", "materialConvolution", "_fsQuad"}) {
        const auto resource = pass.get(key);
        resource.get("dispose").call(resource);
    }
    return {};
}

constexpr auto classSource =
    "class BloomPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new Bloom pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} [strength=1] - The Bloom strength.\r\n"
    "\t * @param {number} [kernelSize=25] - The kernel size.\r\n"
    "\t * @param {number} [sigma=4] - The sigma.\r\n"
    "\t */\r\n"
    "\tconstructor( strength = 1, kernelSize = 25, sigma = 4 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t// combine material\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The combine pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.combineUniforms = UniformsUtils.clone( CombineShader.uniforms );\r\n"
    "\t\tthis.combineUniforms[ 'strength' ].value = strength;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The combine pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.materialCombine = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tname: CombineShader.name,\r\n"
    "\t\t\tuniforms: this.combineUniforms,\r\n"
    "\t\t\tvertexShader: CombineShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CombineShader.fragmentShader,\r\n"
    "\t\t\tblending: AdditiveBlending,\r\n"
    "\t\t\ttransparent: true\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// convolution material\r\n"
    "\r\n"
    "\t\tconst convolutionShader = ConvolutionShader;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The convolution pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.convolutionUniforms = UniformsUtils.clone( convolutionShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis.convolutionUniforms[ 'uImageIncrement' ].value = BloomPass.blurX;\r\n"
    "\t\tthis.convolutionUniforms[ 'cKernel' ].value = buildKernel( sigma );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The convolution pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.materialConvolution = new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tname: convolutionShader.name,\r\n"
    "\t\t\tuniforms: this.convolutionUniforms,\r\n"
    "\t\t\tvertexShader: convolutionShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: convolutionShader.fragmentShader,\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'KERNEL_SIZE_FLOAT': kernelSize.toFixed( 1 ),\r\n"
    "\t\t\t\t'KERNEL_SIZE_INT': kernelSize.toFixed( 0 )\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t} );\r\n"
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
    "\t\tthis._renderTargetX = new WebGLRenderTarget( 1, 1, { type: HalfFloatType, depthBuffer: false } ); // will be resized later\r\n"
    "\t\tthis._renderTargetX.texture.name = 'BloomPass.x';\r\n"
    "\t\tthis._renderTargetY = new WebGLRenderTarget( 1, 1, { type: HalfFloatType, depthBuffer: false } ); // will be resized later\r\n"
    "\t\tthis._renderTargetY.texture.name = 'BloomPass.y';\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the Bloom pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer, deltaTime, maskActive ) {\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t// Render quad with blurred scene into texture (convolution pass 1)\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.materialConvolution;\r\n"
    "\r\n"
    "\t\tthis.convolutionUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.convolutionUniforms[ 'uImageIncrement' ].value = BloomPass.blurX;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetX );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\r\n"
    "\t\t// Render quad with blurred scene into texture (convolution pass 2)\r\n"
    "\r\n"
    "\t\tthis.convolutionUniforms[ 'tDiffuse' ].value = this._renderTargetX.texture;\r\n"
    "\t\tthis.convolutionUniforms[ 'uImageIncrement' ].value = BloomPass.blurY;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetY );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// Render original scene with superimposed blur to texture\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.materialCombine;\r\n"
    "\r\n"
    "\t\tthis.combineUniforms[ 'tDiffuse' ].value = this._renderTargetY.texture;\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( readBuffer );\r\n"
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
    "\t\tthis._renderTargetX.setSize( width, height );\r\n"
    "\t\tthis._renderTargetY.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis._renderTargetX.dispose();\r\n"
    "\t\tthis._renderTargetY.dispose();\r\n"
    "\r\n"
    "\t\tthis.materialCombine.dispose();\r\n"
    "\t\tthis.materialConvolution.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer, deltaTime, maskActive ) {\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t// Render quad with blurred scene into texture (convolution pass 1)\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.materialConvolution;\r\n"
    "\r\n"
    "\t\tthis.convolutionUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.convolutionUniforms[ 'uImageIncrement' ].value = BloomPass.blurX;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetX );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\r\n"
    "\t\t// Render quad with blurred scene into texture (convolution pass 2)\r\n"
    "\r\n"
    "\t\tthis.convolutionUniforms[ 'tDiffuse' ].value = this._renderTargetX.texture;\r\n"
    "\t\tthis.convolutionUniforms[ 'uImageIncrement' ].value = BloomPass.blurY;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._renderTargetY );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// Render original scene with superimposed blur to texture\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.materialCombine;\r\n"
    "\r\n"
    "\t\tthis.combineUniforms[ 'tDiffuse' ].value = this._renderTargetY.texture;\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( readBuffer );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis._renderTargetX.setSize( width, height );\r\n"
    "\t\tthis._renderTargetY.setSize( width, height );\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis._renderTargetX.dispose();\r\n"
    "\t\tthis._renderTargetY.dispose();\r\n"
    "\r\n"
    "\t\tthis.materialCombine.dispose();\r\n"
    "\t\tthis.materialConvolution.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

void method(JSValue prototype, const char* name, unsigned arity, JSValue::NativeFunction body,
            const char* source, const Args& captures = {}) {
    auto function = JSValue::function(body, captures, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeBloomPassConstructor() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isConstructible()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "BloomPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, combineShader(), ConvolutionShader::nativeConvolutionShader().get("ConvolutionShader"),
         nativeUniformsUtils(), nativeShaderMaterialConstructor(), nativeWebGLRenderTargetConstructor(),
         nativeFullScreenQuadConstructor()}, "BloomPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 5, render, renderSource, {home});
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    const auto vector2 = nativeVector2Constructor();
    constructor.set("blurX", vector2.construct({0.001953125, 0.0}));
    constructor.set("blurY", vector2.construct({0.0, 0.001953125}));
    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}
