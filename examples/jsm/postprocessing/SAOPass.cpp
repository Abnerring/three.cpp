// Pinned examples/jsm/postprocessing/SAOPass.js SHA-256: 26ca7391eac0d34dc4ef8cea10d6f88f83cc8c0dc62f7beaf91d3be08ccc73bc
#include "postprocessing/SAOPass.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshNormalMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "math/Vector2.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"
#include "shaders/DepthLimitedBlurShader.h"
#include "shaders/SAOShader.h"
#include "textures/DepthTexture.h"

#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue uniform(const JSValue& material, const char* name) {
    return material.get("uniforms").get(name);
}

void setUniform(const JSValue& material, const char* name, const JSValue& value) {
    auto entry = uniform(material, name);
    entry.set("value", value);
}

JSValue shaderOptions(const JSValue& shader, bool useDefines = true) {
    auto options = JSValue::object();
    if (useDefines) {
        own(options, "defines", call(nativeGlobalBinding("Object"), "assign", {JSValue::object(), shader.get("defines")}));
    }
    own(options, "vertexShader", shader.get("vertexShader"));
    own(options, "fragmentShader", shader.get("fragmentShader"));
    own(options, "uniforms", call(nativeUniformsUtils(), "clone", {shader.get("uniforms")}));
    return options;
}

void setProjection(const JSValue& material, const JSValue& camera) {
    call(uniform(material, "cameraInverseProjectionMatrix").get("value"), "copy", {
        camera.get("projectionMatrixInverse")
    });
    setUniform(material, "cameraProjectionMatrix", camera.get("projectionMatrix"));
}

JSValue makeBlurMaterial(const JSValue& constructor, const JSValue& shader, const JSValue& camera,
                         const JSValue& texture, const JSValue& depthTexture, const JSValue& resolution) {
    auto material = constructor.construct({shaderOptions(shader)});
    material.get("defines").set("DEPTH_PACKING", 0);
    material.get("defines").set("PERSPECTIVE_CAMERA", camera.get("isPerspectiveCamera").toBoolean() ? 1 : 0);
    setUniform(material, "tDiffuse", texture);
    setUniform(material, "tDepth", depthTexture);
    call(uniform(material, "size").get("value"), "set", {resolution.get("x"), resolution.get("y")});
    material.set("blending", NoBlending);
    return material;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    auto resolution = arg(args, 2);
    const auto vector2 = nativeVector2Constructor();
    if (resolution.isUndefined()) resolution = vector2.construct({256, 256});

    pass.set("scene", arg(args, 0));
    pass.set("camera", arg(args, 1));
    pass.set("clear", true);
    pass.set("needsSwap", false);
    const auto color = nativeColorConstructor();
    pass.set("_originalClearColor", color.construct());
    pass.set("_oldClearColor", color.construct());
    pass.set("_oldClearAlpha", 1);
    auto params = JSValue::object();
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, JSValue>>{
            {"output", 0}, {"saoBias", 0.5}, {"saoIntensity", 0.18}, {"saoScale", 1},
            {"saoKernelRadius", 100}, {"saoMinResolution", 0}, {"saoBlur", true},
            {"saoBlurRadius", 8}, {"saoBlurStdDev", 4}, {"saoBlurDepthCutoff", 0.01}}) {
        own(params, key, value);
    }
    pass.set("params", params);
    pass.set("resolution", vector2.construct({resolution.get("x"), resolution.get("y")}));

    const auto size = pass.get("resolution");
    const auto targetConstructor = nativeWebGLRenderTargetConstructor();
    auto saoOptions = JSValue::object();
    own(saoOptions, "type", HalfFloatType);
    own(saoOptions, "depthBuffer", false);
    pass.set("saoRenderTarget", targetConstructor.construct({size.get("x"), size.get("y"), saoOptions}));
    pass.set("blurIntermediateRenderTarget", call(pass.get("saoRenderTarget"), "clone"));

    auto depthTexture = nativeDepthTextureConstructor().construct();
    depthTexture.set("format", DepthStencilFormat);
    depthTexture.set("type", UnsignedInt248Type);
    auto normalOptions = JSValue::object();
    own(normalOptions, "minFilter", NearestFilter);
    own(normalOptions, "magFilter", NearestFilter);
    own(normalOptions, "type", HalfFloatType);
    own(normalOptions, "depthTexture", depthTexture);
    pass.set("normalRenderTarget", targetConstructor.construct({size.get("x"), size.get("y"), normalOptions}));
    pass.set("normalMaterial", nativeMeshNormalMaterialConstructor().construct());
    pass.get("normalMaterial").set("blending", NoBlending);

    const auto shaderConstructor = nativeShaderMaterialConstructor();
    const auto saoShader = SAOShader::nativeSAOShader().get("SAOShader");
    auto saoMaterial = shaderConstructor.construct({shaderOptions(saoShader)});
    pass.set("saoMaterial", saoMaterial);
    saoMaterial.get("defines").set("PERSPECTIVE_CAMERA", pass.get("camera").get("isPerspectiveCamera").toBoolean() ? 1 : 0);
    setUniform(saoMaterial, "tDepth", depthTexture);
    setUniform(saoMaterial, "tNormal", pass.get("normalRenderTarget").get("texture"));
    call(uniform(saoMaterial, "size").get("value"), "set", {size.get("x"), size.get("y")});
    setProjection(saoMaterial, pass.get("camera"));
    saoMaterial.set("blending", NoBlending);

    const auto blurShader = DepthLimitedBlurShader::nativeDepthLimitedBlurShader().get("DepthLimitedBlurShader");
    pass.set("vBlurMaterial", makeBlurMaterial(shaderConstructor, blurShader, pass.get("camera"),
        pass.get("saoRenderTarget").get("texture"), depthTexture, size));
    pass.set("hBlurMaterial", makeBlurMaterial(shaderConstructor, blurShader, pass.get("camera"),
        pass.get("blurIntermediateRenderTarget").get("texture"), depthTexture, size));

    auto copyOptions = shaderOptions(CopyShader::nativeCopyShader().get("CopyShader"), false);
    own(copyOptions, "blending", NoBlending);
    auto copy = shaderConstructor.construct({copyOptions});
    pass.set("materialCopy", copy);
    copy.set("transparent", true);
    copy.set("depthTest", false);
    copy.set("depthWrite", false);
    copy.set("blending", CustomBlending);
    copy.set("blendSrc", DstColorFactor);
    copy.set("blendDst", ZeroFactor);
    copy.set("blendEquation", AddEquation);
    copy.set("blendSrcAlpha", DstAlphaFactor);
    copy.set("blendDstAlpha", ZeroFactor);
    copy.set("blendEquationAlpha", AddEquation);
    pass.set("fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    return pass;
}

void clearPassTarget(const JSValue& renderer, const JSValue& color, const JSValue& alpha) {
    if (!color.isUndefined() && !color.isNull()) {
        call(renderer, "setClearColor", {color});
        call(renderer, "setClearAlpha", {alpha.toBoolean() ? alpha : JSValue(0)});
        call(renderer, "clear");
    }
}

JSValue renderPass(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    call(renderer, "getClearColor", {pass.get("_originalClearColor")});
    const auto originalClearAlpha = call(renderer, "getClearAlpha");
    const auto originalAutoClear = renderer.get("autoClear");
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    clearPassTarget(renderer, arg(args, 3), arg(args, 4));

    pass.get("fsQuad").set("material", arg(args, 1));
    call(pass.get("fsQuad"), "render", {renderer});

    renderer.set("autoClear", originalAutoClear);
    call(renderer, "setClearColor", {pass.get("_originalClearColor")});
    call(renderer, "setClearAlpha", {originalClearAlpha});
    return {};
}

JSValue renderOverride(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto overrideMaterial = arg(args, 1);
    call(renderer, "getClearColor", {pass.get("_originalClearColor")});
    const auto originalClearAlpha = call(renderer, "getClearAlpha");
    const auto originalAutoClear = renderer.get("autoClear");
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    auto color = overrideMaterial.get("clearColor");
    auto alpha = overrideMaterial.get("clearAlpha");
    if (!color.toBoolean()) color = arg(args, 3);
    if (!alpha.toBoolean()) alpha = arg(args, 4);
    clearPassTarget(renderer, color, alpha);

    pass.get("scene").set("overrideMaterial", overrideMaterial);
    call(renderer, "render", {pass.get("scene"), pass.get("camera")});
    pass.get("scene").set("overrideMaterial", nullptr);

    renderer.set("autoClear", originalAutoClear);
    call(renderer, "setClearColor", {pass.get("_originalClearColor")});
    call(renderer, "setClearAlpha", {originalClearAlpha});
    return {};
}

JSValue render(const JSValue& self, const Args& args, const Args& captures) {
    auto pass = self;
    auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);
    if (pass.get("renderToScreen").toBoolean()) {
        pass.get("materialCopy").set("blending", NoBlending);
        setUniform(pass.get("materialCopy"), "tDiffuse", readBuffer.get("texture"));
        pass.get("materialCopy").set("needsUpdate", true);
        call(pass, "_renderPass", {renderer, pass.get("materialCopy"), nullptr});
    }

    call(renderer, "getClearColor", {pass.get("_oldClearColor")});
    pass.set("_oldClearAlpha", call(renderer, "getClearAlpha"));
    const auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);

    for (const auto& [name, parameter] : std::initializer_list<std::pair<const char*, const char*>>{
            {"bias", "saoBias"}, {"intensity", "saoIntensity"}, {"scale", "saoScale"},
            {"kernelRadius", "saoKernelRadius"}, {"minResolution", "saoMinResolution"}}) {
        setUniform(pass.get("saoMaterial"), name, pass.get("params").get(parameter));
    }
    setUniform(pass.get("saoMaterial"), "cameraNear", pass.get("camera").get("near"));
    setUniform(pass.get("saoMaterial"), "cameraFar", pass.get("camera").get("far"));

    const auto cutoff = pass.get("params").get("saoBlurDepthCutoff");
    const auto far = pass.get("camera").get("far");
    const auto near = pass.get("camera").get("near");
    const auto depthCutoff = binary("*", cutoff, binary("-", far, near));
    setUniform(pass.get("vBlurMaterial"), "depthCutoff", depthCutoff);
    setUniform(pass.get("hBlurMaterial"), "depthCutoff", depthCutoff);
    for (const auto* name : {"vBlurMaterial", "hBlurMaterial"}) {
        setUniform(pass.get(name), "cameraNear", pass.get("camera").get("near"));
        setUniform(pass.get(name), "cameraFar", pass.get("camera").get("far"));
    }

    const auto math = nativeGlobalBinding("Math");
    pass.get("params").set("saoBlurRadius", call(math, "floor", {pass.get("params").get("saoBlurRadius")}));
    if (!pass.get("prevStdDev").strictEquals(pass.get("params").get("saoBlurStdDev")) ||
        !pass.get("prevNumSamples").strictEquals(pass.get("params").get("saoBlurRadius"))) {
        const auto blurUtils = DepthLimitedBlurShader::nativeDepthLimitedBlurShader().get("BlurShaderUtils");
        const auto vector2 = nativeVector2Constructor();
        call(blurUtils, "configure", {pass.get("vBlurMaterial"), pass.get("params").get("saoBlurRadius"),
            pass.get("params").get("saoBlurStdDev"), vector2.construct({0, 1})});
        call(blurUtils, "configure", {pass.get("hBlurMaterial"), pass.get("params").get("saoBlurRadius"),
            pass.get("params").get("saoBlurStdDev"), vector2.construct({1, 0})});
        pass.set("prevStdDev", pass.get("params").get("saoBlurStdDev"));
        pass.set("prevNumSamples", pass.get("params").get("saoBlurRadius"));
    }

    call(pass, "_renderOverride", {renderer, pass.get("normalMaterial"), pass.get("normalRenderTarget"), 0x7777ff, 1.0});
    call(pass, "_renderPass", {renderer, pass.get("saoMaterial"), pass.get("saoRenderTarget"), 0xffffff, 1.0});
    if (pass.get("params").get("saoBlur").toBoolean()) {
        call(pass, "_renderPass", {renderer, pass.get("vBlurMaterial"), pass.get("blurIntermediateRenderTarget"), 0xffffff, 1.0});
        call(pass, "_renderPass", {renderer, pass.get("hBlurMaterial"), pass.get("saoRenderTarget"), 0xffffff, 1.0});
    }

    auto outputMaterial = pass.get("materialCopy");
    const auto constructor = captures[0].getInternalSlot("constructor");
    const auto normalOutput = pass.get("params").get("output");
    const auto normalMode = constructor.get("OUTPUT").get("Normal");
    const auto source = normalOutput.strictEquals(normalMode) ? "normalRenderTarget" : "saoRenderTarget";
    setUniform(pass.get("materialCopy"), "tDiffuse", pass.get(source).get("texture"));
    pass.get("materialCopy").set("needsUpdate", true);
    const auto output = pass.get("params").get("output");
    const auto defaultMode = constructor.get("OUTPUT").get("Default");
    outputMaterial.set("blending", output.strictEquals(defaultMode) ? CustomBlending : NoBlending);

    call(pass, "_renderPass", {renderer, outputMaterial, pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : readBuffer});
    call(renderer, "setClearColor", {pass.get("_oldClearColor"), pass.get("_oldClearAlpha")});
    renderer.set("autoClear", oldAutoClear);
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const Args size{arg(args, 0), arg(args, 1)};
    for (const auto* name : {"saoRenderTarget", "blurIntermediateRenderTarget", "normalRenderTarget"}) {
        call(pass.get(name), "setSize", size);
    }

    call(uniform(pass.get("saoMaterial"), "size").get("value"), "set", size);
    setProjection(pass.get("saoMaterial"), pass.get("camera"));
    pass.get("saoMaterial").set("needsUpdate", true);
    for (const auto* name : {"vBlurMaterial", "hBlurMaterial"}) {
        call(uniform(pass.get(name), "size").get("value"), "set", size);
        pass.get(name).set("needsUpdate", true);
    }
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"saoRenderTarget", "blurIntermediateRenderTarget", "normalRenderTarget",
                            "normalMaterial", "saoMaterial", "vBlurMaterial", "hBlurMaterial", "materialCopy", "fsQuad"}) {
        call(pass.get(name), "dispose");
    }
    return {};
}

constexpr char classSource[] =
    "class SAOPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new SAO pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to compute the AO for.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {Vector2} [resolution] - The effect's resolution.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, resolution = new Vector2( 256, 256 ) ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render the AO for.\r\n"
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
    "\t\t/**\r\n"
    "\t\t * Overwritten to perform a clear operation by default.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.clear = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten to disable the swap.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.needsSwap = false;\r\n"
    "\r\n"
    "\t\tthis._originalClearColor = new Color();\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\t\tthis._oldClearAlpha = 1;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The SAO parameter.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.params = {\r\n"
    "\t\t\toutput: 0,\r\n"
    "\t\t\tsaoBias: 0.5,\r\n"
    "\t\t\tsaoIntensity: 0.18,\r\n"
    "\t\t\tsaoScale: 1,\r\n"
    "\t\t\tsaoKernelRadius: 100,\r\n"
    "\t\t\tsaoMinResolution: 0,\r\n"
    "\t\t\tsaoBlur: true,\r\n"
    "\t\t\tsaoBlurRadius: 8,\r\n"
    "\t\t\tsaoBlurStdDev: 4,\r\n"
    "\t\t\tsaoBlurDepthCutoff: 0.01\r\n"
    "\t\t};\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The effect's resolution.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector2}\r\n"
    "\t\t * @default (256,256)\r\n"
    "\t\t */\r\n"
    "\t\tthis.resolution = new Vector2( resolution.x, resolution.y );\r\n"
    "\r\n"
    "\t\tthis.saoRenderTarget = new WebGLRenderTarget( this.resolution.x, this.resolution.y, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.blurIntermediateRenderTarget = this.saoRenderTarget.clone();\r\n"
    "\r\n"
    "\t\tconst depthTexture = new DepthTexture();\r\n"
    "\t\tdepthTexture.format = DepthStencilFormat;\r\n"
    "\t\tdepthTexture.type = UnsignedInt248Type;\r\n"
    "\r\n"
    "\t\tthis.normalRenderTarget = new WebGLRenderTarget( this.resolution.x, this.resolution.y, {\r\n"
    "\t\t\tminFilter: NearestFilter,\r\n"
    "\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\ttype: HalfFloatType,\r\n"
    "\t\t\tdepthTexture: depthTexture\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis.normalMaterial = new MeshNormalMaterial();\r\n"
    "\t\tthis.normalMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.saoMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, SAOShader.defines ),\r\n"
    "\t\t\tfragmentShader: SAOShader.fragmentShader,\r\n"
    "\t\t\tvertexShader: SAOShader.vertexShader,\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( SAOShader.uniforms )\r\n"
    "\t\t} );\r\n"
    "\t\tthis.saoMaterial.defines[ 'PERSPECTIVE_CAMERA' ] = this.camera.isPerspectiveCamera ? 1 : 0;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'tDepth' ].value = depthTexture;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'tNormal' ].value = this.normalRenderTarget.texture;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'size' ].value.set( this.resolution.x, this.resolution.y );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraInverseProjectionMatrix' ].value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraProjectionMatrix' ].value = this.camera.projectionMatrix;\r\n"
    "\t\tthis.saoMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.vBlurMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( DepthLimitedBlurShader.uniforms ),\r\n"
    "\t\t\tdefines: Object.assign( {}, DepthLimitedBlurShader.defines ),\r\n"
    "\t\t\tvertexShader: DepthLimitedBlurShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: DepthLimitedBlurShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\t\tthis.vBlurMaterial.defines[ 'DEPTH_PACKING' ] = 0;\r\n"
    "\t\tthis.vBlurMaterial.defines[ 'PERSPECTIVE_CAMERA' ] = this.camera.isPerspectiveCamera ? 1 : 0;\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'tDiffuse' ].value = this.saoRenderTarget.texture;\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'tDepth' ].value = depthTexture;\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'size' ].value.set( this.resolution.x, this.resolution.y );\r\n"
    "\t\tthis.vBlurMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.hBlurMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( DepthLimitedBlurShader.uniforms ),\r\n"
    "\t\t\tdefines: Object.assign( {}, DepthLimitedBlurShader.defines ),\r\n"
    "\t\t\tvertexShader: DepthLimitedBlurShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: DepthLimitedBlurShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\t\tthis.hBlurMaterial.defines[ 'DEPTH_PACKING' ] = 0;\r\n"
    "\t\tthis.hBlurMaterial.defines[ 'PERSPECTIVE_CAMERA' ] = this.camera.isPerspectiveCamera ? 1 : 0;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'tDiffuse' ].value = this.blurIntermediateRenderTarget.texture;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'tDepth' ].value = depthTexture;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'size' ].value.set( this.resolution.x, this.resolution.y );\r\n"
    "\t\tthis.hBlurMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.materialCopy = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( CopyShader.uniforms ),\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending\r\n"
    "\t\t} );\r\n"
    "\t\tthis.materialCopy.transparent = true;\r\n"
    "\t\tthis.materialCopy.depthTest = false;\r\n"
    "\t\tthis.materialCopy.depthWrite = false;\r\n"
    "\t\tthis.materialCopy.blending = CustomBlending;\r\n"
    "\t\tthis.materialCopy.blendSrc = DstColorFactor;\r\n"
    "\t\tthis.materialCopy.blendDst = ZeroFactor;\r\n"
    "\t\tthis.materialCopy.blendEquation = AddEquation;\r\n"
    "\t\tthis.materialCopy.blendSrcAlpha = DstAlphaFactor;\r\n"
    "\t\tthis.materialCopy.blendDstAlpha = ZeroFactor;\r\n"
    "\t\tthis.materialCopy.blendEquationAlpha = AddEquation;\r\n"
    "\r\n"
    "\t\tthis.fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the SAO pass.\r\n"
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
    "\t\t// Rendering readBuffer first when rendering to screen\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.blending = NoBlending;\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\t\t\tthis._renderPass( renderer, this.materialCopy, null );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tthis._oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'bias' ].value = this.params.saoBias;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'intensity' ].value = this.params.saoIntensity;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'scale' ].value = this.params.saoScale;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'kernelRadius' ].value = this.params.saoKernelRadius;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'minResolution' ].value = this.params.saoMinResolution;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\t\t// this.saoMaterial.uniforms['randomSeed'].value = Math.random();\r\n"
    "\r\n"
    "\t\tconst depthCutoff = this.params.saoBlurDepthCutoff * ( this.camera.far - this.camera.near );\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'depthCutoff' ].value = depthCutoff;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'depthCutoff' ].value = depthCutoff;\r\n"
    "\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\r\n"
    "\t\tthis.params.saoBlurRadius = Math.floor( this.params.saoBlurRadius );\r\n"
    "\t\tif ( ( this.prevStdDev !== this.params.saoBlurStdDev ) || ( this.prevNumSamples !== this.params.saoBlurRadius ) ) {\r\n"
    "\r\n"
    "\t\t\tBlurShaderUtils.configure( this.vBlurMaterial, this.params.saoBlurRadius, this.params.saoBlurStdDev, new Vector2( 0, 1 ) );\r\n"
    "\t\t\tBlurShaderUtils.configure( this.hBlurMaterial, this.params.saoBlurRadius, this.params.saoBlurStdDev, new Vector2( 1, 0 ) );\r\n"
    "\t\t\tthis.prevStdDev = this.params.saoBlurStdDev;\r\n"
    "\t\t\tthis.prevNumSamples = this.params.saoBlurRadius;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// render normal and depth\r\n"
    "\t\tthis._renderOverride( renderer, this.normalMaterial, this.normalRenderTarget, 0x7777ff, 1.0 );\r\n"
    "\r\n"
    "\t\t// Rendering SAO texture\r\n"
    "\t\tthis._renderPass( renderer, this.saoMaterial, this.saoRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t// Blurring SAO texture\r\n"
    "\t\tif ( this.params.saoBlur ) {\r\n"
    "\r\n"
    "\t\t\tthis._renderPass( renderer, this.vBlurMaterial, this.blurIntermediateRenderTarget, 0xffffff, 1.0 );\r\n"
    "\t\t\tthis._renderPass( renderer, this.hBlurMaterial, this.saoRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst outputMaterial = this.materialCopy;\r\n"
    "\r\n"
    "\t\t// Setting up SAO rendering\r\n"
    "\t\tif ( this.params.output === SAOPass.OUTPUT.Normal ) {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = this.normalRenderTarget.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = this.saoRenderTarget.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Blending depends on output\r\n"
    "\t\tif ( this.params.output === SAOPass.OUTPUT.Default ) {\r\n"
    "\r\n"
    "\t\t\toutputMaterial.blending = CustomBlending;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\toutputMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Rendering SAOPass result on top of previous pass\r\n"
    "\t\tthis._renderPass( renderer, outputMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, this._oldClearAlpha );\r\n"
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
    "\t\tthis.saoRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.blurIntermediateRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.normalRenderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraInverseProjectionMatrix' ].value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraProjectionMatrix' ].value = this.camera.projectionMatrix;\r\n"
    "\t\tthis.saoMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.vBlurMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.hBlurMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis.saoRenderTarget.dispose();\r\n"
    "\t\tthis.blurIntermediateRenderTarget.dispose();\r\n"
    "\t\tthis.normalRenderTarget.dispose();\r\n"
    "\r\n"
    "\t\tthis.normalMaterial.dispose();\r\n"
    "\t\tthis.saoMaterial.dispose();\r\n"
    "\t\tthis.vBlurMaterial.dispose();\r\n"
    "\t\tthis.hBlurMaterial.dispose();\r\n"
    "\t\tthis.materialCopy.dispose();\r\n"
    "\r\n"
    "\t\tthis.fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internal\r\n"
    "\r\n"
    "\t_renderPass( renderer, passMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\t// save original state\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\r\n"
    "\t\t// setup pass state\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.fsQuad.material = passMaterial;\r\n"
    "\t\tthis.fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_renderOverride( renderer, overrideMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tclearColor = overrideMaterial.clearColor || clearColor;\r\n"
    "\t\tclearAlpha = overrideMaterial.clearAlpha || clearAlpha;\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.scene.overrideMaterial = overrideMaterial;\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\t\tthis.scene.overrideMaterial = null;\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char renderSource[] =
    "render( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive*/ ) {\r\n"
    "\r\n"
    "\t\t// Rendering readBuffer first when rendering to screen\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.blending = NoBlending;\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\t\t\tthis._renderPass( renderer, this.materialCopy, null );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tthis._oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'bias' ].value = this.params.saoBias;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'intensity' ].value = this.params.saoIntensity;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'scale' ].value = this.params.saoScale;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'kernelRadius' ].value = this.params.saoKernelRadius;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'minResolution' ].value = this.params.saoMinResolution;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\t\t// this.saoMaterial.uniforms['randomSeed'].value = Math.random();\r\n"
    "\r\n"
    "\t\tconst depthCutoff = this.params.saoBlurDepthCutoff * ( this.camera.far - this.camera.near );\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'depthCutoff' ].value = depthCutoff;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'depthCutoff' ].value = depthCutoff;\r\n"
    "\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\r\n"
    "\t\tthis.params.saoBlurRadius = Math.floor( this.params.saoBlurRadius );\r\n"
    "\t\tif ( ( this.prevStdDev !== this.params.saoBlurStdDev ) || ( this.prevNumSamples !== this.params.saoBlurRadius ) ) {\r\n"
    "\r\n"
    "\t\t\tBlurShaderUtils.configure( this.vBlurMaterial, this.params.saoBlurRadius, this.params.saoBlurStdDev, new Vector2( 0, 1 ) );\r\n"
    "\t\t\tBlurShaderUtils.configure( this.hBlurMaterial, this.params.saoBlurRadius, this.params.saoBlurStdDev, new Vector2( 1, 0 ) );\r\n"
    "\t\t\tthis.prevStdDev = this.params.saoBlurStdDev;\r\n"
    "\t\t\tthis.prevNumSamples = this.params.saoBlurRadius;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// render normal and depth\r\n"
    "\t\tthis._renderOverride( renderer, this.normalMaterial, this.normalRenderTarget, 0x7777ff, 1.0 );\r\n"
    "\r\n"
    "\t\t// Rendering SAO texture\r\n"
    "\t\tthis._renderPass( renderer, this.saoMaterial, this.saoRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t// Blurring SAO texture\r\n"
    "\t\tif ( this.params.saoBlur ) {\r\n"
    "\r\n"
    "\t\t\tthis._renderPass( renderer, this.vBlurMaterial, this.blurIntermediateRenderTarget, 0xffffff, 1.0 );\r\n"
    "\t\t\tthis._renderPass( renderer, this.hBlurMaterial, this.saoRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst outputMaterial = this.materialCopy;\r\n"
    "\r\n"
    "\t\t// Setting up SAO rendering\r\n"
    "\t\tif ( this.params.output === SAOPass.OUTPUT.Normal ) {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = this.normalRenderTarget.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.materialCopy.uniforms[ 'tDiffuse' ].value = this.saoRenderTarget.texture;\r\n"
    "\t\t\tthis.materialCopy.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Blending depends on output\r\n"
    "\t\tif ( this.params.output === SAOPass.OUTPUT.Default ) {\r\n"
    "\r\n"
    "\t\t\toutputMaterial.blending = CustomBlending;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\toutputMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Rendering SAOPass result on top of previous pass\r\n"
    "\t\tthis._renderPass( renderer, outputMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, this._oldClearAlpha );\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}";

constexpr char setSizeSource[] =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.saoRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.blurIntermediateRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.normalRenderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraInverseProjectionMatrix' ].value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\t\tthis.saoMaterial.uniforms[ 'cameraProjectionMatrix' ].value = this.camera.projectionMatrix;\r\n"
    "\t\tthis.saoMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\tthis.vBlurMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.vBlurMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\tthis.hBlurMaterial.uniforms[ 'size' ].value.set( width, height );\r\n"
    "\t\tthis.hBlurMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t}";

constexpr char disposeSource[] =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.saoRenderTarget.dispose();\r\n"
    "\t\tthis.blurIntermediateRenderTarget.dispose();\r\n"
    "\t\tthis.normalRenderTarget.dispose();\r\n"
    "\r\n"
    "\t\tthis.normalMaterial.dispose();\r\n"
    "\t\tthis.saoMaterial.dispose();\r\n"
    "\t\tthis.vBlurMaterial.dispose();\r\n"
    "\t\tthis.hBlurMaterial.dispose();\r\n"
    "\t\tthis.materialCopy.dispose();\r\n"
    "\r\n"
    "\t\tthis.fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

constexpr char renderPassSource[] =
    "_renderPass( renderer, passMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\t// save original state\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\r\n"
    "\t\t// setup pass state\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.fsQuad.material = passMaterial;\r\n"
    "\t\tthis.fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}";

constexpr char renderOverrideSource[] =
    "_renderOverride( renderer, overrideMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tclearColor = overrideMaterial.clearColor || clearColor;\r\n"
    "\t\tclearAlpha = overrideMaterial.clearAlpha || clearAlpha;\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.scene.overrideMaterial = overrideMaterial;\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\t\tthis.scene.overrideMaterial = null;\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}";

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

JSValue nativeSAOPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SAOPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {home}, "SAOPass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource, {home});
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "_renderPass", 5, renderPass, renderPassSource);
    method(prototype, "_renderOverride", 5, renderOverride, renderOverrideSource);

    auto output = JSValue::object();
    own(output, "Default", 0);
    own(output, "SAO", 1);
    own(output, "Normal", 2);
    constructor.set("OUTPUT", output);

    auto module = JSValue::object();
    own(module, "SAOPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeSAOPassBinding(const std::string& name) {
    return nativeSAOPassModule().get(name);
}

JSValue nativeSAOPassConstructor() {
    return nativeSAOPassBinding("SAOPass");
}
