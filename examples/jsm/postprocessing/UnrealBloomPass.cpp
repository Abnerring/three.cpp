// Pinned examples/jsm/postprocessing/UnrealBloomPass.js SHA-256: 8d969b2a679c3a07e797191813855d3423ed317f573d3a1bcc3d833dc7a5faee
#include "postprocessing/UnrealBloomPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"
#include "shaders/LuminosityHighPassShader.h"

#include <initializer_list>
#include <utility>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

constexpr auto blurVertexShader =
    "\n"
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvUv = uv;\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\n"
    "\t\t\t\t}";

constexpr auto blurFragmentShader =
    "\n"
    "\n"
    "\t\t\t\t#include <common>\n"
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tuniform sampler2D colorTexture;\n"
    "\t\t\t\tuniform vec2 invSize;\n"
    "\t\t\t\tuniform vec2 direction;\n"
    "\t\t\t\tuniform float centerWeight;\n"
    "\t\t\t\tuniform float gaussianOffsets[KERNEL_PAIRS];\n"
    "\t\t\t\tuniform float gaussianWeights[KERNEL_PAIRS];\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvec3 diffuseSum = texture2D( colorTexture, vUv ).rgb * centerWeight;\n"
    "\n"
    "\t\t\t\t\tfor ( int i = 0; i < KERNEL_PAIRS; i ++ ) {\n"
    "\n"
    "\t\t\t\t\t\tvec2 uvOffset = direction * invSize * gaussianOffsets[ i ];\n"
    "\t\t\t\t\t\tvec3 sample1 = texture2D( colorTexture, vUv + uvOffset ).rgb;\n"
    "\t\t\t\t\t\tvec3 sample2 = texture2D( colorTexture, vUv - uvOffset ).rgb;\n"
    "\t\t\t\t\t\tdiffuseSum += ( sample1 + sample2 ) * gaussianWeights[ i ];\n"
    "\n"
    "\t\t\t\t\t}\n"
    "\n"
    "\t\t\t\t\tgl_FragColor = vec4( diffuseSum, 1.0 );\n"
    "\n"
    "\t\t\t\t}";

constexpr auto compositeVertexShader =
    "\n"
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvUv = uv;\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\n"
    "\t\t\t\t}";

constexpr auto compositeFragmentShader =
    "\n"
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tuniform sampler2D blurTexture1;\n"
    "\t\t\t\tuniform sampler2D blurTexture2;\n"
    "\t\t\t\tuniform sampler2D blurTexture3;\n"
    "\t\t\t\tuniform sampler2D blurTexture4;\n"
    "\t\t\t\tuniform sampler2D blurTexture5;\n"
    "\t\t\t\tuniform float bloomStrength;\n"
    "\t\t\t\tuniform float bloomRadius;\n"
    "\t\t\t\tuniform float bloomFactors[NUM_MIPS];\n"
    "\t\t\t\tuniform vec3 bloomTintColors[NUM_MIPS];\n"
    "\n"
    "\t\t\t\tfloat lerpBloomFactor( const in float factor ) {\n"
    "\n"
    "\t\t\t\t\tfloat mirrorFactor = 1.2 - factor;\n"
    "\t\t\t\t\treturn mix( factor, mirrorFactor, bloomRadius );\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\t// 3.0 for backwards compatibility with previous alpha-based intensity\n"
    "\t\t\t\t\tvec3 bloom = 3.0 * bloomStrength * (\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 0 ] ) * bloomTintColors[ 0 ] * texture2D( blurTexture1, vUv ).rgb +\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 1 ] ) * bloomTintColors[ 1 ] * texture2D( blurTexture2, vUv ).rgb +\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 2 ] ) * bloomTintColors[ 2 ] * texture2D( blurTexture3, vUv ).rgb +\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 3 ] ) * bloomTintColors[ 3 ] * texture2D( blurTexture4, vUv ).rgb +\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 4 ] ) * bloomTintColors[ 4 ] * texture2D( blurTexture5, vUv ).rgb\n"
    "\t\t\t\t\t);\n"
    "\n"
    "\t\t\t\t\tfloat bloomAlpha = max( bloom.r, max( bloom.g, bloom.b ) );\n"
    "\t\t\t\t\tgl_FragColor = vec4( bloom, bloomAlpha );\n"
    "\n"
    "\t\t\t\t}";


JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) own(result, name, value);
    return result;
}

JSValue uniforms(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) own(result, name, fields({{"value", value}}));
    return result;
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (std::size_t i = 0; i < values.size(); ++i) own(result, JSValue(i), values[i]);
    return result;
}

JSValue halfSize(const JSValue& size) {
    const auto math = nativeGlobalBinding("Math");
    const auto round = math.get("round");
    return round.call(math, {binary("/", size, 2)});
}

JSValue inverseSize(const JSValue& x, const JSValue& y) {
    return nativeVector2Constructor().construct({binary("/", 1, x), binary("/", 1, y)});
}

void setUniform(const JSValue& values, const JSValue& name, const JSValue& value) {
    values.get(name).set("value", value);
}

JSValue makeTarget(const JSValue& width, const JSValue& height, const std::string& name) {
    const auto target = nativeWebGLRenderTargetConstructor().construct(
        {width, height, fields({{"type", HalfFloatType}, {"depthBuffer", false}})});
    target.get("texture").set("name", name);
    target.get("texture").set("generateMipmaps", false);
    return target;
}

JSValue getSeparableBlurMaterial(const JSValue&, const Args& args, const Args&) {
    const auto kernelRadius = arg(args, 0);
    const auto sigma = binary("/", kernelRadius, 3).toNumber();
    auto coefficients = JSValue::array();

    for (double i = 0; binary("<", i, kernelRadius).toBoolean(); ++i) {
        const auto math = nativeGlobalBinding("Math");
        const auto exponent = -0.5 * i * i / (sigma * sigma);
        call(coefficients, "push", {0.39894 * call(math, "exp", {exponent}).toNumber() / sigma});
    }

    // Combine each pair of adjacent taps into one linearly filtered sample.
    auto offsets = JSValue::array();
    auto weights = JSValue::array();
    for (double i = 1; binary("<", i, kernelRadius).toBoolean(); i += 2) {
        const auto wa = coefficients.get(JSValue(i)).toNumber();
        const auto wb = binary("<", i + 1, kernelRadius).toBoolean()
            ? coefficients.get(JSValue(i + 1)).toNumber() : 0.0;
        const auto w = wa + wb;
        call(offsets, "push", {(i * wa + (i + 1) * wb) / w});
        call(weights, "push", {w});
    }

    const auto vector2 = nativeVector2Constructor();
    return nativeShaderMaterialConstructor().construct({fields({
        {"defines", fields({{"KERNEL_PAIRS", offsets.get("length")}})},
        {"uniforms", uniforms({
            {"colorTexture", nullptr},
            {"invSize", vector2.construct({0.5, 0.5})},
            {"direction", vector2.construct({0.5, 0.5})},
            {"centerWeight", coefficients.get(JSValue(0))},
            {"gaussianOffsets", offsets},
            {"gaussianWeights", weights}
        })},
        {"vertexShader", blurVertexShader}, {"fragmentShader", blurFragmentShader}
    })});
}

JSValue getCompositeMaterial(const JSValue&, const Args& args, const Args&) {
    return nativeShaderMaterialConstructor().construct({fields({
        {"defines", fields({{"NUM_MIPS", arg(args, 0)}})},
        {"uniforms", uniforms({
            {"blurTexture1", nullptr}, {"blurTexture2", nullptr}, {"blurTexture3", nullptr},
            {"blurTexture4", nullptr}, {"blurTexture5", nullptr},
            {"bloomStrength", 1.0}, {"bloomFactors", nullptr},
            {"bloomTintColors", nullptr}, {"bloomRadius", 0.0}
        })},
        {"vertexShader", compositeVertexShader}, {"fragmentShader", compositeFragmentShader}
    })});
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto home = captures[0].getInternalSlot("constructor");
    auto self = home.getPrototype().construct({}, newTarget);
    const auto resolution = arg(args, 0);
    auto strength = arg(args, 1);
    if (strength.isUndefined()) strength = 1;
    const auto radius = arg(args, 2);
    const auto threshold = arg(args, 3);

    self.set("strength", strength);
    self.set("radius", radius);
    self.set("threshold", threshold);
    const auto vector2 = nativeVector2Constructor();
    if (resolution.isUndefined()) {
        self.set("resolution", vector2.construct({256, 256}));
    } else {
        const auto x = resolution.get("x");
        const auto y = resolution.get("y");
        self.set("resolution", vector2.construct({x, y}));
    }
    const auto color = nativeColorConstructor();
    self.set("clearColor", color.construct({0, 0, 0}));
    self.set("needsSwap", false);

    self.set("renderTargetsHorizontal", JSValue::array());
    self.set("renderTargetsVertical", JSValue::array());
    self.set("nMips", 5);
    auto x = halfSize(self.get("resolution").get("x"));
    auto y = halfSize(self.get("resolution").get("y"));
    self.set("renderTargetBright", makeTarget(x, y, "UnrealBloomPass.bright"));

    for (int i = 0; binary("<", i, self.get("nMips")).toBoolean(); ++i) {
        const auto horizontal = makeTarget(x, y, "UnrealBloomPass.h" + std::to_string(i));
        call(self.get("renderTargetsHorizontal"), "push", {horizontal});
        const auto vertical = makeTarget(x, y, "UnrealBloomPass.v" + std::to_string(i));
        call(self.get("renderTargetsVertical"), "push", {vertical});
        x = halfSize(x);
        y = halfSize(y);
    }

    const auto& highPass = captures[1];
    const auto& copy = captures[2];
    const auto uniformsUtils = nativeUniformsUtils();
    const auto shaderMaterial = nativeShaderMaterialConstructor();
    self.set("highPassUniforms", call(uniformsUtils, "clone", {highPass.get("uniforms")}));
    setUniform(self.get("highPassUniforms"), "luminosityThreshold", threshold);
    setUniform(self.get("highPassUniforms"), "smoothWidth", 0.01);
    self.set("materialHighPassFilter", shaderMaterial.construct({fields({
        {"uniforms", self.get("highPassUniforms")},
        {"vertexShader", highPass.get("vertexShader")},
        {"fragmentShader", highPass.get("fragmentShader")}
    })}));

    self.set("separableBlurMaterials", JSValue::array());
    const auto kernelRadii = array({6, 10, 14, 18, 22});
    x = halfSize(self.get("resolution").get("x"));
    y = halfSize(self.get("resolution").get("y"));
    for (int i = 0; binary("<", i, self.get("nMips")).toBoolean(); ++i) {
        const auto materials = self.get("separableBlurMaterials");
        const auto index = JSValue(i);
        const auto material = call(self, "_getSeparableBlurMaterial", {kernelRadii.get(index)});
        call(materials, "push", {material});
        setUniform(self.get("separableBlurMaterials").get(index).get("uniforms"), "invSize", inverseSize(x, y));
        x = halfSize(x);
        y = halfSize(y);
    }

    self.set("compositeMaterial", call(self, "_getCompositeMaterial", {self.get("nMips")}));
    for (int i = 0; i < 5; ++i) {
        setUniform(self.get("compositeMaterial").get("uniforms"), "blurTexture" + std::to_string(i + 1),
            self.get("renderTargetsVertical").get(JSValue(i)).get("texture"));
    }
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomStrength", strength);
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomRadius", 0.1);
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomFactors", array({1.0, 0.8, 0.6, 0.4, 0.2}));
    const auto vector3 = nativeVector3Constructor();
    auto colors = JSValue::array();
    for (int i = 0; i < 5; ++i) own(colors, JSValue(i), vector3.construct({1, 1, 1}));
    self.set("bloomTintColors", colors);
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomTintColors", self.get("bloomTintColors"));

    self.set("copyUniforms", call(uniformsUtils, "clone", {copy.get("uniforms")}));
    self.set("blendMaterial", shaderMaterial.construct({fields({
        {"uniforms", self.get("copyUniforms")},
        {"vertexShader", copy.get("vertexShader")}, {"fragmentShader", copy.get("fragmentShader")},
        {"premultipliedAlpha", true}, {"blending", AdditiveBlending},
        {"depthTest", false}, {"depthWrite", false}, {"transparent", true}
    })}));
    self.set("_oldClearColor", color.construct({}));
    self.set("_oldClearAlpha", 1);
    self.set("_basic", nativeMeshBasicMaterialConstructor().construct({}));
    self.set("_fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    return self;
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    const auto disposeArray = [&](const char* name) {
        for (int i = 0; binary("<", i, self.get(name).get("length")).toBoolean(); ++i) {
            call(self.get(name).get(JSValue(i)), "dispose");
        }
    };
    disposeArray("renderTargetsHorizontal");
    disposeArray("renderTargetsVertical");
    call(self.get("renderTargetBright"), "dispose");
    disposeArray("separableBlurMaterials");
    call(self.get("compositeMaterial"), "dispose");
    call(self.get("blendMaterial"), "dispose");
    call(self.get("_basic"), "dispose");
    call(self.get("_fsQuad"), "dispose");
    return {};
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    auto x = halfSize(arg(args, 0));
    auto y = halfSize(arg(args, 1));
    call(self.get("renderTargetBright"), "setSize", {x, y});
    for (int i = 0; binary("<", i, self.get("nMips")).toBoolean(); ++i) {
        const auto index = JSValue(i);
        call(self.get("renderTargetsHorizontal").get(index), "setSize", {x, y});
        call(self.get("renderTargetsVertical").get(index), "setSize", {x, y});
        setUniform(self.get("separableBlurMaterials").get(index).get("uniforms"), "invSize", inverseSize(x, y));
        x = halfSize(x);
        y = halfSize(y);
    }
    return {};
}

JSValue render(const JSValue& receiver, const Args& args, const Args& captures) {
    auto self = receiver;
    auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);
    const auto maskActive = arg(args, 4);
    const auto home = captures[0].getInternalSlot("constructor");

    const auto setStencilTest = [&](bool enabled) {
        call(renderer.get("state").get("buffers").get("stencil"), "setTest", {enabled});
    };
    const auto draw = [&](const JSValue& target, bool clear) {
        call(renderer, "setRenderTarget", {target});
        if (clear) call(renderer, "clear");
        call(self.get("_fsQuad"), "render", {renderer});
    };

    call(renderer, "getClearColor", {self.get("_oldClearColor")});
    self.set("_oldClearAlpha", call(renderer, "getClearAlpha"));
    const auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);
    call(renderer, "setClearColor", {self.get("clearColor"), 0});
    if (maskActive.toBoolean()) setStencilTest(false);

    if (self.get("renderToScreen").toBoolean()) {
        self.get("_fsQuad").set("material", self.get("_basic"));
        self.get("_basic").set("map", readBuffer.get("texture"));
        draw(nullptr, true);
    }

    setUniform(self.get("highPassUniforms"), "tDiffuse", readBuffer.get("texture"));
    setUniform(self.get("highPassUniforms"), "luminosityThreshold", self.get("threshold"));
    self.get("_fsQuad").set("material", self.get("materialHighPassFilter"));
    draw(self.get("renderTargetBright"), true);

    auto input = self.get("renderTargetBright");
    for (int i = 0; binary("<", i, self.get("nMips")).toBoolean(); ++i) {
        const auto index = JSValue(i);
        const auto getUniforms = [&] { return self.get("separableBlurMaterials").get(index).get("uniforms"); };
        self.get("_fsQuad").set("material", self.get("separableBlurMaterials").get(index));
        setUniform(getUniforms(), "colorTexture", input.get("texture"));
        setUniform(getUniforms(), "direction", home.get("BlurDirectionX"));
        draw(self.get("renderTargetsHorizontal").get(index), true);

        setUniform(getUniforms(), "colorTexture", self.get("renderTargetsHorizontal").get(index).get("texture"));
        setUniform(getUniforms(), "direction", home.get("BlurDirectionY"));
        draw(self.get("renderTargetsVertical").get(index), true);
        input = self.get("renderTargetsVertical").get(index);
    }

    self.get("_fsQuad").set("material", self.get("compositeMaterial"));
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomStrength", self.get("strength"));
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomRadius", self.get("radius"));
    setUniform(self.get("compositeMaterial").get("uniforms"), "bloomTintColors", self.get("bloomTintColors"));
    draw(self.get("renderTargetsHorizontal").get(JSValue(0)), true);

    self.get("_fsQuad").set("material", self.get("blendMaterial"));
    setUniform(self.get("copyUniforms"), "tDiffuse", self.get("renderTargetsHorizontal").get(JSValue(0)).get("texture"));
    if (maskActive.toBoolean()) setStencilTest(true);
    draw(self.get("renderToScreen").toBoolean() ? JSValue(nullptr) : readBuffer, false);

    call(renderer, "setClearColor", {self.get("_oldClearColor"), self.get("_oldClearAlpha")});
    renderer.set("autoClear", oldAutoClear);
    return {};
}

constexpr auto classSource =
    "class UnrealBloomPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new Unreal Bloom pass.\r\n"
    "\t *\r\n"
    "\t * @param {Vector2} [resolution] - The effect's resolution.\r\n"
    "\t * @param {number} [strength=1] - The Bloom strength.\r\n"
    "\t * @param {number} radius - The Bloom radius.\r\n"
    "\t * @param {number} threshold - The luminance threshold limits which bright areas contribute to the Bloom effect.\r\n"
    "\t */\r\n"
    "\tconstructor( resolution, strength = 1, radius, threshold ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The Bloom strength.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.strength = strength;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The Bloom radius. Must be in the range `[0,1]`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t */\r\n"
    "\t\tthis.radius = radius;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The luminance threshold limits which bright areas contribute to the Bloom effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t */\r\n"
    "\t\tthis.threshold = threshold;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The effect's resolution.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector2}\r\n"
    "\t\t * @default (256,256)\r\n"
    "\t\t */\r\n"
    "\t\tthis.resolution = ( resolution !== undefined ) ? new Vector2( resolution.x, resolution.y ) : new Vector2( 256, 256 );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The effect's clear color\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Color}\r\n"
    "\t\t * @default (0,0,0)\r\n"
    "\t\t */\r\n"
    "\t\tthis.clearColor = new Color( 0, 0, 0 );\r\n"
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
    "\t\t// render targets\r\n"
    "\t\tthis.renderTargetsHorizontal = [];\r\n"
    "\t\tthis.renderTargetsVertical = [];\r\n"
    "\t\tthis.nMips = 5;\r\n"
    "\t\tlet resx = Math.round( this.resolution.x / 2 );\r\n"
    "\t\tlet resy = Math.round( this.resolution.y / 2 );\r\n"
    "\r\n"
    "\t\tthis.renderTargetBright = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetBright.texture.name = 'UnrealBloomPass.bright';\r\n"
    "\t\tthis.renderTargetBright.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst renderTargetHorizontal = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\r\n"
    "\t\t\trenderTargetHorizontal.texture.name = 'UnrealBloomPass.h' + i;\r\n"
    "\t\t\trenderTargetHorizontal.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsHorizontal.push( renderTargetHorizontal );\r\n"
    "\r\n"
    "\t\t\tconst renderTargetVertical = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\r\n"
    "\t\t\trenderTargetVertical.texture.name = 'UnrealBloomPass.v' + i;\r\n"
    "\t\t\trenderTargetVertical.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsVertical.push( renderTargetVertical );\r\n"
    "\r\n"
    "\t\t\tresx = Math.round( resx / 2 );\r\n"
    "\r\n"
    "\t\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// luminosity high pass material\r\n"
    "\r\n"
    "\t\tconst highPassShader = LuminosityHighPassShader;\r\n"
    "\t\tthis.highPassUniforms = UniformsUtils.clone( highPassShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis.highPassUniforms[ 'luminosityThreshold' ].value = threshold;\r\n"
    "\t\tthis.highPassUniforms[ 'smoothWidth' ].value = 0.01;\r\n"
    "\r\n"
    "\t\tthis.materialHighPassFilter = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: this.highPassUniforms,\r\n"
    "\t\t\tvertexShader: highPassShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: highPassShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// gaussian blur materials\r\n"
    "\r\n"
    "\t\tthis.separableBlurMaterials = [];\r\n"
    "\t\t// These sizes have been changed to account for the altered coefficients-calculation to avoid blockiness,\r\n"
    "\t\t// while retaining the same blur-strength. For details see https://github.com/mrdoob/three.js/pull/31528\r\n"
    "\t\tconst kernelSizeArray = [ 6, 10, 14, 18, 22 ];\r\n"
    "\t\tresx = Math.round( this.resolution.x / 2 );\r\n"
    "\t\tresy = Math.round( this.resolution.y / 2 );\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials.push( this._getSeparableBlurMaterial( kernelSizeArray[ i ] ) );\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'invSize' ].value = new Vector2( 1 / resx, 1 / resy );\r\n"
    "\r\n"
    "\t\t\tresx = Math.round( resx / 2 );\r\n"
    "\r\n"
    "\t\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// composite material\r\n"
    "\r\n"
    "\t\tthis.compositeMaterial = this._getCompositeMaterial( this.nMips );\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'blurTexture1' ].value = this.renderTargetsVertical[ 0 ].texture;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'blurTexture2' ].value = this.renderTargetsVertical[ 1 ].texture;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'blurTexture3' ].value = this.renderTargetsVertical[ 2 ].texture;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'blurTexture4' ].value = this.renderTargetsVertical[ 3 ].texture;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'blurTexture5' ].value = this.renderTargetsVertical[ 4 ].texture;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomStrength' ].value = strength;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomRadius' ].value = 0.1;\r\n"
    "\r\n"
    "\t\tconst bloomFactors = [ 1.0, 0.8, 0.6, 0.4, 0.2 ];\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomFactors' ].value = bloomFactors;\r\n"
    "\t\tthis.bloomTintColors = [ new Vector3( 1, 1, 1 ), new Vector3( 1, 1, 1 ), new Vector3( 1, 1, 1 ), new Vector3( 1, 1, 1 ), new Vector3( 1, 1, 1 ) ];\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomTintColors' ].value = this.bloomTintColors;\r\n"
    "\r\n"
    "\t\t// blend material\r\n"
    "\r\n"
    "\t\tthis.copyUniforms = UniformsUtils.clone( CopyShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis.blendMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: this.copyUniforms,\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\tpremultipliedAlpha: true,\r\n"
    "\t\t\tblending: AdditiveBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\ttransparent: true\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\t\tthis._oldClearAlpha = 1;\r\n"
    "\r\n"
    "\t\tthis._basic = new MeshBasicMaterial();\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.renderTargetsHorizontal.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsHorizontal[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.renderTargetsVertical.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsVertical[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.renderTargetBright.dispose();\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.separableBlurMaterials.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.compositeMaterial.dispose();\r\n"
    "\t\tthis.blendMaterial.dispose();\r\n"
    "\t\tthis._basic.dispose();\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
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
    "\t\tlet resx = Math.round( width / 2 );\r\n"
    "\t\tlet resy = Math.round( height / 2 );\r\n"
    "\r\n"
    "\t\tthis.renderTargetBright.setSize( resx, resy );\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsHorizontal[ i ].setSize( resx, resy );\r\n"
    "\t\t\tthis.renderTargetsVertical[ i ].setSize( resx, resy );\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'invSize' ].value = new Vector2( 1 / resx, 1 / resy );\r\n"
    "\r\n"
    "\t\t\tresx = Math.round( resx / 2 );\r\n"
    "\t\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\t}\r\n"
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
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tthis._oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this.clearColor, 0 );\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t// Render input to screen\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this._basic;\r\n"
    "\t\t\tthis._basic.map = readBuffer.texture;\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// 1. Extract Bright Areas\r\n"
    "\r\n"
    "\t\tthis.highPassUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.highPassUniforms[ 'luminosityThreshold' ].value = this.threshold;\r\n"
    "\t\tthis._fsQuad.material = this.materialHighPassFilter;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTargetBright );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// 2. Blur All the mips progressively\r\n"
    "\r\n"
    "\t\tlet inputRenderTarget = this.renderTargetBright;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterials[ i ];\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'colorTexture' ].value = inputRenderTarget.texture;\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'direction' ].value = UnrealBloomPass.BlurDirectionX;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetsHorizontal[ i ] );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'colorTexture' ].value = this.renderTargetsHorizontal[ i ].texture;\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'direction' ].value = UnrealBloomPass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetsVertical[ i ] );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tinputRenderTarget = this.renderTargetsVertical[ i ];\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Composite All the mips\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.compositeMaterial;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomStrength' ].value = this.strength;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomRadius' ].value = this.radius;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomTintColors' ].value = this.bloomTintColors;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTargetsHorizontal[ 0 ] );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// Blend it additively over the input texture\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.blendMaterial;\r\n"
    "\t\tthis.copyUniforms[ 'tDiffuse' ].value = this.renderTargetsHorizontal[ 0 ].texture;\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( readBuffer );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Restore renderer settings\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, this._oldClearAlpha );\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_getSeparableBlurMaterial( kernelRadius ) {\r\n"
    "\r\n"
    "\t\tconst coefficients = [];\r\n"
    "\t\tconst sigma = kernelRadius / 3;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < kernelRadius; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tcoefficients.push( 0.39894 * Math.exp( - 0.5 * i * i / ( sigma * sigma ) ) / sigma );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// merge adjacent taps into single bilinear fetches (linear sampling)\r\n"
    "\r\n"
    "\t\tconst offsets = [];\r\n"
    "\t\tconst weights = [];\r\n"
    "\r\n"
    "\t\tfor ( let i = 1; i < kernelRadius; i += 2 ) {\r\n"
    "\r\n"
    "\t\t\tconst wa = coefficients[ i ];\r\n"
    "\t\t\tconst wb = ( i + 1 < kernelRadius ) ? coefficients[ i + 1 ] : 0;\r\n"
    "\t\t\tconst w = wa + wb;\r\n"
    "\r\n"
    "\t\t\toffsets.push( ( i * wa + ( i + 1 ) * wb ) / w );\r\n"
    "\t\t\tweights.push( w );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'KERNEL_PAIRS': offsets.length\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'colorTexture': { value: null },\r\n"
    "\t\t\t\t'invSize': { value: new Vector2( 0.5, 0.5 ) }, // inverse texture size\r\n"
    "\t\t\t\t'direction': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'centerWeight': { value: coefficients[ 0 ] },\r\n"
    "\t\t\t\t'gaussianOffsets': { value: offsets },\r\n"
    "\t\t\t\t'gaussianWeights': { value: weights }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\t#include <common>\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D colorTexture;\r\n"
    "\t\t\t\tuniform vec2 invSize;\r\n"
    "\t\t\t\tuniform vec2 direction;\r\n"
    "\t\t\t\tuniform float centerWeight;\r\n"
    "\t\t\t\tuniform float gaussianOffsets[KERNEL_PAIRS];\r\n"
    "\t\t\t\tuniform float gaussianWeights[KERNEL_PAIRS];\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvec3 diffuseSum = texture2D( colorTexture, vUv ).rgb * centerWeight;\r\n"
    "\r\n"
    "\t\t\t\t\tfor ( int i = 0; i < KERNEL_PAIRS; i ++ ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tvec2 uvOffset = direction * invSize * gaussianOffsets[ i ];\r\n"
    "\t\t\t\t\t\tvec3 sample1 = texture2D( colorTexture, vUv + uvOffset ).rgb;\r\n"
    "\t\t\t\t\t\tvec3 sample2 = texture2D( colorTexture, vUv - uvOffset ).rgb;\r\n"
    "\t\t\t\t\t\tdiffuseSum += ( sample1 + sample2 ) * gaussianWeights[ i ];\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tgl_FragColor = vec4( diffuseSum, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getCompositeMaterial( nMips ) {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'NUM_MIPS': nMips\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'blurTexture1': { value: null },\r\n"
    "\t\t\t\t'blurTexture2': { value: null },\r\n"
    "\t\t\t\t'blurTexture3': { value: null },\r\n"
    "\t\t\t\t'blurTexture4': { value: null },\r\n"
    "\t\t\t\t'blurTexture5': { value: null },\r\n"
    "\t\t\t\t'bloomStrength': { value: 1.0 },\r\n"
    "\t\t\t\t'bloomFactors': { value: null },\r\n"
    "\t\t\t\t'bloomTintColors': { value: null },\r\n"
    "\t\t\t\t'bloomRadius': { value: 0.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D blurTexture1;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture2;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture3;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture4;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture5;\r\n"
    "\t\t\t\tuniform float bloomStrength;\r\n"
    "\t\t\t\tuniform float bloomRadius;\r\n"
    "\t\t\t\tuniform float bloomFactors[NUM_MIPS];\r\n"
    "\t\t\t\tuniform vec3 bloomTintColors[NUM_MIPS];\r\n"
    "\r\n"
    "\t\t\t\tfloat lerpBloomFactor( const in float factor ) {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat mirrorFactor = 1.2 - factor;\r\n"
    "\t\t\t\t\treturn mix( factor, mirrorFactor, bloomRadius );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\t// 3.0 for backwards compatibility with previous alpha-based intensity\r\n"
    "\t\t\t\t\tvec3 bloom = 3.0 * bloomStrength * (\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 0 ] ) * bloomTintColors[ 0 ] * texture2D( blurTexture1, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 1 ] ) * bloomTintColors[ 1 ] * texture2D( blurTexture2, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 2 ] ) * bloomTintColors[ 2 ] * texture2D( blurTexture3, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 3 ] ) * bloomTintColors[ 3 ] * texture2D( blurTexture4, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 4 ] ) * bloomTintColors[ 4 ] * texture2D( blurTexture5, vUv ).rgb\r\n"
    "\t\t\t\t\t);\r\n"
    "\r\n"
    "\t\t\t\t\tfloat bloomAlpha = max( bloom.r, max( bloom.g, bloom.b ) );\r\n"
    "\t\t\t\t\tgl_FragColor = vec4( bloom, bloomAlpha );\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.renderTargetsHorizontal.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsHorizontal[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.renderTargetsVertical.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsVertical[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.renderTargetBright.dispose();\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.separableBlurMaterials.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].dispose();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.compositeMaterial.dispose();\r\n"
    "\t\tthis.blendMaterial.dispose();\r\n"
    "\t\tthis._basic.dispose();\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tlet resx = Math.round( width / 2 );\r\n"
    "\t\tlet resy = Math.round( height / 2 );\r\n"
    "\r\n"
    "\t\tthis.renderTargetBright.setSize( resx, resy );\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis.renderTargetsHorizontal[ i ].setSize( resx, resy );\r\n"
    "\t\t\tthis.renderTargetsVertical[ i ].setSize( resx, resy );\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'invSize' ].value = new Vector2( 1 / resx, 1 / resy );\r\n"
    "\r\n"
    "\t\t\tresx = Math.round( resx / 2 );\r\n"
    "\t\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer, deltaTime, maskActive ) {\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tthis._oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this.clearColor, 0 );\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t// Render input to screen\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this._basic;\r\n"
    "\t\t\tthis._basic.map = readBuffer.texture;\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// 1. Extract Bright Areas\r\n"
    "\r\n"
    "\t\tthis.highPassUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.highPassUniforms[ 'luminosityThreshold' ].value = this.threshold;\r\n"
    "\t\tthis._fsQuad.material = this.materialHighPassFilter;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTargetBright );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// 2. Blur All the mips progressively\r\n"
    "\r\n"
    "\t\tlet inputRenderTarget = this.renderTargetBright;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.nMips; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterials[ i ];\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'colorTexture' ].value = inputRenderTarget.texture;\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'direction' ].value = UnrealBloomPass.BlurDirectionX;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetsHorizontal[ i ] );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'colorTexture' ].value = this.renderTargetsHorizontal[ i ].texture;\r\n"
    "\t\t\tthis.separableBlurMaterials[ i ].uniforms[ 'direction' ].value = UnrealBloomPass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetsVertical[ i ] );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tinputRenderTarget = this.renderTargetsVertical[ i ];\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Composite All the mips\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.compositeMaterial;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomStrength' ].value = this.strength;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomRadius' ].value = this.radius;\r\n"
    "\t\tthis.compositeMaterial.uniforms[ 'bloomTintColors' ].value = this.bloomTintColors;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderTargetsHorizontal[ 0 ] );\r\n"
    "\t\trenderer.clear();\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// Blend it additively over the input texture\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = this.blendMaterial;\r\n"
    "\t\tthis.copyUniforms[ 'tDiffuse' ].value = this.renderTargetsHorizontal[ 0 ].texture;\r\n"
    "\r\n"
    "\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( readBuffer );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Restore renderer settings\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, this._oldClearAlpha );\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}";

constexpr auto blurSource =
    "_getSeparableBlurMaterial( kernelRadius ) {\r\n"
    "\r\n"
    "\t\tconst coefficients = [];\r\n"
    "\t\tconst sigma = kernelRadius / 3;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < kernelRadius; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tcoefficients.push( 0.39894 * Math.exp( - 0.5 * i * i / ( sigma * sigma ) ) / sigma );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// merge adjacent taps into single bilinear fetches (linear sampling)\r\n"
    "\r\n"
    "\t\tconst offsets = [];\r\n"
    "\t\tconst weights = [];\r\n"
    "\r\n"
    "\t\tfor ( let i = 1; i < kernelRadius; i += 2 ) {\r\n"
    "\r\n"
    "\t\t\tconst wa = coefficients[ i ];\r\n"
    "\t\t\tconst wb = ( i + 1 < kernelRadius ) ? coefficients[ i + 1 ] : 0;\r\n"
    "\t\t\tconst w = wa + wb;\r\n"
    "\r\n"
    "\t\t\toffsets.push( ( i * wa + ( i + 1 ) * wb ) / w );\r\n"
    "\t\t\tweights.push( w );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'KERNEL_PAIRS': offsets.length\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'colorTexture': { value: null },\r\n"
    "\t\t\t\t'invSize': { value: new Vector2( 0.5, 0.5 ) }, // inverse texture size\r\n"
    "\t\t\t\t'direction': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'centerWeight': { value: coefficients[ 0 ] },\r\n"
    "\t\t\t\t'gaussianOffsets': { value: offsets },\r\n"
    "\t\t\t\t'gaussianWeights': { value: weights }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\t#include <common>\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D colorTexture;\r\n"
    "\t\t\t\tuniform vec2 invSize;\r\n"
    "\t\t\t\tuniform vec2 direction;\r\n"
    "\t\t\t\tuniform float centerWeight;\r\n"
    "\t\t\t\tuniform float gaussianOffsets[KERNEL_PAIRS];\r\n"
    "\t\t\t\tuniform float gaussianWeights[KERNEL_PAIRS];\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvec3 diffuseSum = texture2D( colorTexture, vUv ).rgb * centerWeight;\r\n"
    "\r\n"
    "\t\t\t\t\tfor ( int i = 0; i < KERNEL_PAIRS; i ++ ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tvec2 uvOffset = direction * invSize * gaussianOffsets[ i ];\r\n"
    "\t\t\t\t\t\tvec3 sample1 = texture2D( colorTexture, vUv + uvOffset ).rgb;\r\n"
    "\t\t\t\t\t\tvec3 sample2 = texture2D( colorTexture, vUv - uvOffset ).rgb;\r\n"
    "\t\t\t\t\t\tdiffuseSum += ( sample1 + sample2 ) * gaussianWeights[ i ];\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tgl_FragColor = vec4( diffuseSum, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";

constexpr auto compositeSource =
    "_getCompositeMaterial( nMips ) {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'NUM_MIPS': nMips\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'blurTexture1': { value: null },\r\n"
    "\t\t\t\t'blurTexture2': { value: null },\r\n"
    "\t\t\t\t'blurTexture3': { value: null },\r\n"
    "\t\t\t\t'blurTexture4': { value: null },\r\n"
    "\t\t\t\t'blurTexture5': { value: null },\r\n"
    "\t\t\t\t'bloomStrength': { value: 1.0 },\r\n"
    "\t\t\t\t'bloomFactors': { value: null },\r\n"
    "\t\t\t\t'bloomTintColors': { value: null },\r\n"
    "\t\t\t\t'bloomRadius': { value: 0.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D blurTexture1;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture2;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture3;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture4;\r\n"
    "\t\t\t\tuniform sampler2D blurTexture5;\r\n"
    "\t\t\t\tuniform float bloomStrength;\r\n"
    "\t\t\t\tuniform float bloomRadius;\r\n"
    "\t\t\t\tuniform float bloomFactors[NUM_MIPS];\r\n"
    "\t\t\t\tuniform vec3 bloomTintColors[NUM_MIPS];\r\n"
    "\r\n"
    "\t\t\t\tfloat lerpBloomFactor( const in float factor ) {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat mirrorFactor = 1.2 - factor;\r\n"
    "\t\t\t\t\treturn mix( factor, mirrorFactor, bloomRadius );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\t// 3.0 for backwards compatibility with previous alpha-based intensity\r\n"
    "\t\t\t\t\tvec3 bloom = 3.0 * bloomStrength * (\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 0 ] ) * bloomTintColors[ 0 ] * texture2D( blurTexture1, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 1 ] ) * bloomTintColors[ 1 ] * texture2D( blurTexture2, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 2 ] ) * bloomTintColors[ 2 ] * texture2D( blurTexture3, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 3 ] ) * bloomTintColors[ 3 ] * texture2D( blurTexture4, vUv ).rgb +\r\n"
    "\t\t\t\t\t\tlerpBloomFactor( bloomFactors[ 4 ] ) * bloomTintColors[ 4 ] * texture2D( blurTexture5, vUv ).rgb\r\n"
    "\t\t\t\t\t);\r\n"
    "\r\n"
    "\t\t\t\t\tfloat bloomAlpha = max( bloom.r, max( bloom.g, bloom.b ) );\r\n"
    "\t\t\t\t\tgl_FragColor = vec4( bloom, bloomAlpha );\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";


void method(const JSValue& prototype, const char* name, unsigned arity, JSValue::NativeFunction body,
            const char* source, const Args& captures = {}) {
    auto function = JSValue::function(body, captures, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    auto target = prototype;
    target.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeUnrealBloomPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "UnrealBloomPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {
        home, LuminosityHighPassShader::nativeLuminosityHighPassShader().get("LuminosityHighPassShader"),
        CopyShader::nativeCopyShader().get("CopyShader")
    }, "UnrealBloomPass", 1);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "render", 5, render, renderSource, {home});
    method(prototype, "_getSeparableBlurMaterial", 1, getSeparableBlurMaterial, blurSource);
    method(prototype, "_getCompositeMaterial", 1, getCompositeMaterial, compositeSource);
    const auto vector2 = nativeVector2Constructor();
    constructor.set("BlurDirectionX", vector2.construct({1.0, 0.0}));
    constructor.set("BlurDirectionY", vector2.construct({0.0, 1.0}));

    auto module = JSValue::object();
    module.set("UnrealBloomPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeUnrealBloomPassBinding(const std::string& name) {
    return nativeUnrealBloomPassModule().get(name);
}

JSValue nativeUnrealBloomPassConstructor() {
    return nativeUnrealBloomPassBinding("UnrealBloomPass");
}
