// Pinned examples/jsm/postprocessing/GlitchPass.js SHA-256: 35a05d79cf84537eb4c68cbbadf575a8195650579384c8b65aeed9349898c25f
#include "postprocessing/GlitchPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "math/MathUtils.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/DigitalGlitch.h"
#include "textures/DataTexture.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];
    auto dtSize = arg(args, 0);
    if (dtSize.isUndefined()) dtSize = 64;

    pass.set("uniforms", uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")}));
    const auto options = JSValue::object();
    own(options, "uniforms", pass.get("uniforms"));
    own(options, "vertexShader", shader.get("vertexShader"));
    own(options, "fragmentShader", shader.get("fragmentShader"));
    pass.set("material", captures[3].construct({options}));
    pass.set("goWild", false);

    pass.set("_heightMap", pass.get("_generateHeightmap").call(pass, {dtSize}));
    pass.get("uniforms").get("tDisp").set("value", pass.get("_heightMap"));
    pass.set("_fsQuad", captures[4].construct({pass.get("material")}));
    pass.set("_curF", 0);
    pass.set("_randX", 0);
    pass.get("_generateTrigger").call(pass);
    return pass;
}

JSValue randomValue() {
    const auto math = nativeGlobalBinding("Math");
    return math.get("random").call(math);
}

JSValue randFloat(const JSValue& mathUtils, double low, double high) {
    return mathUtils.get("randFloat").call(mathUtils, {low, high});
}

JSValue randomAngle(const JSValue& mathUtils) {
    const auto rand = mathUtils.get("randFloat");
    const auto low = -nativeGlobalBinding("Math").get("PI").toNumber();
    const auto high = nativeGlobalBinding("Math").get("PI");
    return rand.call(mathUtils, {low, high});
}

bool equalToBoolean(const JSValue& value, bool expected) {
    if (value.isNull() || value.isUndefined()) return false;
    const auto primitive = value.toPrimitive();
    const auto type = primitive.type();
    return (type == JSValue::Type::Boolean || type == JSValue::Type::Number ||
            type == JSValue::Type::String) && primitive.toNumber() == (expected ? 1.0 : 0.0);
}

double frameRemainder(const JSValue& pass) {
    const auto frame = pass.get("_curF");
    const auto period = pass.get("_randX");
    return GeometryRuntime::binary("%", frame, period).toNumber();
}

JSValue render(const JSValue& self, const Args& args, const Args& captures) {
    auto pass = self;
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    const auto& mathUtils = captures[0];
    auto uniform = [&](const char* name) { return pass.get("uniforms").get(name); };

    uniform("tDiffuse").set("value", readBuffer.get("texture"));
    uniform("seed").set("value", randomValue());
    uniform("byp").set("value", 0);

    if (frameRemainder(pass) == 0 || equalToBoolean(pass.get("goWild"), true)) {
        uniform("amount").set("value", randomValue().toNumber() / 30);
        uniform("angle").set("value", randomAngle(mathUtils));
        uniform("seed_x").set("value", randFloat(mathUtils, -1, 1));
        uniform("seed_y").set("value", randFloat(mathUtils, -1, 1));
        uniform("distortion_x").set("value", randFloat(mathUtils, 0, 1));
        uniform("distortion_y").set("value", randFloat(mathUtils, 0, 1));
        pass.set("_curF", 0);
        pass.get("_generateTrigger").call(pass);
    } else {
        const auto remainder = frameRemainder(pass);
        if (remainder < pass.get("_randX").toNumber() / 5) {
            uniform("amount").set("value", randomValue().toNumber() / 90);
            uniform("angle").set("value", randomAngle(mathUtils));
            uniform("distortion_x").set("value", randFloat(mathUtils, 0, 1));
            uniform("distortion_y").set("value", randFloat(mathUtils, 0, 1));
            uniform("seed_x").set("value", randFloat(mathUtils, -0.3, 0.3));
            uniform("seed_y").set("value", randFloat(mathUtils, -0.3, 0.3));
        } else if (equalToBoolean(pass.get("goWild"), false)) {
            uniform("byp").set("value", 1);
        }
    }

    pass.set("_curF", pass.get("_curF").toNumber() + 1);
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
    for (const auto* name : {"material", "_heightMap", "_fsQuad"}) {
        const auto object = pass.get(name);
        object.get("dispose").call(object);
    }
    return {};
}

JSValue generateTrigger(const JSValue& self, const Args&, const Args& captures) {
    auto pass = self;
    const auto& mathUtils = captures[0];
    pass.set("_randX", mathUtils.get("randInt").call(mathUtils, {120, 240}));
    return {};
}

JSValue generateHeightmap(const JSValue&, const Args& args, const Args& captures) {
    const auto dtSize = arg(args, 0);
    const auto& mathUtils = captures[0];
    const auto& textureConstructor = captures[1];
    const auto arrayConstructor = nativeGlobalBinding("Float32Array");
    auto data = arrayConstructor.construct({GeometryRuntime::binary("*", dtSize, dtSize)});
    const auto length = GeometryRuntime::binary("*", dtSize, dtSize).toNumber();
    for (double i = 0; i < length; ++i) {
        data.set(JSValue(i), randFloat(mathUtils, 0, 1));
    }
    auto texture = textureConstructor.construct({data, dtSize, dtSize, RedFormat, FloatType});
    texture.set("needsUpdate", true);
    return texture;
}

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, const char* source, const Args& captures = {}) {
    auto function = JSValue::function(callback, captures, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

constexpr auto classSource =
    "class GlitchPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new glitch pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} [dt_size=64] - The size of the displacement texture\r\n"
    "\t * for digital glitch squares.\r\n"
    "\t */\r\n"
    "\tconstructor( dt_size = 64 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( DigitalGlitch.uniforms );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: DigitalGlitch.vertexShader,\r\n"
    "\t\t\tfragmentShader: DigitalGlitch.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Whether to noticeably increase the effect intensity or not.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.goWild = false;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._heightMap = this._generateHeightmap( dt_size );\r\n"
    "\t\tthis.uniforms[ 'tDisp' ].value = this._heightMap;\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t\tthis._curF = 0;\r\n"
    "\t\tthis._randX = 0;\r\n"
    "\r\n"
    "\t\tthis._generateTrigger();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the glitch pass.\r\n"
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
    "\t\tthis.uniforms[ 'seed' ].value = Math.random(); // default seeding\r\n"
    "\t\tthis.uniforms[ 'byp' ].value = 0;\r\n"
    "\r\n"
    "\t\tif ( this._curF % this._randX == 0 || this.goWild == true ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'amount' ].value = Math.random() / 30;\r\n"
    "\t\t\tthis.uniforms[ 'angle' ].value = MathUtils.randFloat( - Math.PI, Math.PI );\r\n"
    "\t\t\tthis.uniforms[ 'seed_x' ].value = MathUtils.randFloat( - 1, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_y' ].value = MathUtils.randFloat( - 1, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_x' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_y' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis._curF = 0;\r\n"
    "\t\t\tthis._generateTrigger();\r\n"
    "\r\n"
    "\t\t} else if ( this._curF % this._randX < this._randX / 5 ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'amount' ].value = Math.random() / 90;\r\n"
    "\t\t\tthis.uniforms[ 'angle' ].value = MathUtils.randFloat( - Math.PI, Math.PI );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_x' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_y' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_x' ].value = MathUtils.randFloat( - 0.3, 0.3 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_y' ].value = MathUtils.randFloat( - 0.3, 0.3 );\r\n"
    "\r\n"
    "\t\t} else if ( this.goWild == false ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'byp' ].value = 1;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._curF ++;\r\n"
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
    "\t\tthis._heightMap.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_generateTrigger() {\r\n"
    "\r\n"
    "\t\tthis._randX = MathUtils.randInt( 120, 240 );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_generateHeightmap( dt_size ) {\r\n"
    "\r\n"
    "\t\tconst data_arr = new Float32Array( dt_size * dt_size );\r\n"
    "\t\tconst length = dt_size * dt_size;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst val = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tdata_arr[ i ] = val;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst texture = new DataTexture( data_arr, dt_size, dt_size, RedFormat, FloatType );\r\n"
    "\t\ttexture.needsUpdate = true;\r\n"
    "\t\treturn texture;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'seed' ].value = Math.random(); // default seeding\r\n"
    "\t\tthis.uniforms[ 'byp' ].value = 0;\r\n"
    "\r\n"
    "\t\tif ( this._curF % this._randX == 0 || this.goWild == true ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'amount' ].value = Math.random() / 30;\r\n"
    "\t\t\tthis.uniforms[ 'angle' ].value = MathUtils.randFloat( - Math.PI, Math.PI );\r\n"
    "\t\t\tthis.uniforms[ 'seed_x' ].value = MathUtils.randFloat( - 1, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_y' ].value = MathUtils.randFloat( - 1, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_x' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_y' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis._curF = 0;\r\n"
    "\t\t\tthis._generateTrigger();\r\n"
    "\r\n"
    "\t\t} else if ( this._curF % this._randX < this._randX / 5 ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'amount' ].value = Math.random() / 90;\r\n"
    "\t\t\tthis.uniforms[ 'angle' ].value = MathUtils.randFloat( - Math.PI, Math.PI );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_x' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'distortion_y' ].value = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_x' ].value = MathUtils.randFloat( - 0.3, 0.3 );\r\n"
    "\t\t\tthis.uniforms[ 'seed_y' ].value = MathUtils.randFloat( - 0.3, 0.3 );\r\n"
    "\r\n"
    "\t\t} else if ( this.goWild == false ) {\r\n"
    "\r\n"
    "\t\t\tthis.uniforms[ 'byp' ].value = 1;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._curF ++;\r\n"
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
    "\t\tthis._heightMap.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

constexpr auto generateTriggerSource =
    "_generateTrigger() {\r\n"
    "\r\n"
    "\t\tthis._randX = MathUtils.randInt( 120, 240 );\r\n"
    "\r\n"
    "\t}";

constexpr auto generateHeightmapSource =
    "_generateHeightmap( dt_size ) {\r\n"
    "\r\n"
    "\t\tconst data_arr = new Float32Array( dt_size * dt_size );\r\n"
    "\t\tconst length = dt_size * dt_size;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst val = MathUtils.randFloat( 0, 1 );\r\n"
    "\t\t\tdata_arr[ i ] = val;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst texture = new DataTexture( data_arr, dt_size, dt_size, RedFormat, FloatType );\r\n"
    "\t\ttexture.needsUpdate = true;\r\n"
    "\t\treturn texture;\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeGlitchPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "GlitchPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        construct, {home, DigitalGlitch::nativeDigitalGlitch().get("DigitalGlitch"), nativeUniformsUtils(),
                    nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()},
        "GlitchPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    const auto mathUtils = nativeMathUtilsBinding("MathUtils");
    method(prototype, "render", 3, render, renderSource, {mathUtils});
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "_generateTrigger", 0, generateTrigger, generateTriggerSource, {mathUtils});
    method(prototype, "_generateHeightmap", 1, generateHeightmap, generateHeightmapSource,
           {mathUtils, nativeDataTextureConstructor()});

    auto module = JSValue::object();
    module.set("GlitchPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeGlitchPassBinding(const std::string& name) {
    return nativeGlitchPassModule().get(name);
}

JSValue nativeGlitchPassConstructor() {
    return nativeGlitchPassBinding("GlitchPass");
}
