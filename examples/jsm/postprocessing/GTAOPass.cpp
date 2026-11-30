// Pinned examples/jsm/postprocessing/GTAOPass.js SHA-256: 19d4a7a4d9d6415c1c348af064d0df8ca939c36d929e7c009ae2c407284ddbb3
#include "postprocessing/GTAOPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshNormalMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "math/SimplexNoise.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"
#include "shaders/GTAOShader.h"
#include "shaders/PoissonDenoiseShader.h"
#include "textures/DataTexture.h"
#include "textures/DepthTexture.h"

#include <initializer_list>
#include <utility>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) own(result, name, value);
    return result;
}

JSValue uniform(const JSValue& material, const char* name) {
    return material.get("uniforms").get(name);
}

void setUniform(const JSValue& material, const char* name, const JSValue& value) {
    uniform(material, name).set("value", value);
}

void copyUniform(const JSValue& material, const char* name, const JSValue& value) {
    call(uniform(material, name).get("value"), "copy", {value});
}

JSValue shaderOptions(const JSValue& shader, bool useDefines) {
    auto options = JSValue::object();
    if (useDefines) {
        own(options, "defines", call(nativeGlobalBinding("Object"), "assign", {JSValue::object(), shader.get("defines")}));
    }
    own(options, "uniforms", call(nativeUniformsUtils(), "clone", {shader.get("uniforms")}));
    own(options, "vertexShader", shader.get("vertexShader"));
    own(options, "fragmentShader", shader.get("fragmentShader"));
    return options;
}

void configureBlend(JSValue options) {
    own(options, "blendSrc", DstColorFactor);
    own(options, "blendDst", ZeroFactor);
    own(options, "blendEquation", AddEquation);
    own(options, "blendSrcAlpha", DstAlphaFactor);
    own(options, "blendDstAlpha", ZeroFactor);
    own(options, "blendEquationAlpha", AddEquation);
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto scene = arg(args, 0);
    const auto camera = arg(args, 1);
    auto width = arg(args, 2);
    auto height = arg(args, 3);
    const auto parameters = arg(args, 4);
    const auto aoParameters = arg(args, 5);
    const auto pdParameters = arg(args, 6);
    if (width.isUndefined()) width = 512;
    if (height.isUndefined()) height = 512;
    pass.set("width", width);
    pass.set("height", height);
    pass.set("clear", true);
    pass.set("camera", camera);
    pass.set("scene", scene);
    pass.set("output", 0);
    pass.set("_renderGBuffer", true);
    pass.set("_visibilityCache", JSValue::array());
    pass.set("blendIntensity", 1);
    pass.set("pdRings", 2);
    pass.set("pdRadiusExponent", 2);
    pass.set("pdSamples", 16);

    const auto gtao = GTAOShader::nativeGTAOShader();
    pass.set("gtaoNoiseTexture", gtao.get("generateMagicSquareNoise").call({}));
    pass.set("pdNoiseTexture", call(pass, "_generateNoise"));
    const auto target = nativeWebGLRenderTargetConstructor().construct({
        width, height, fields({{"type", HalfFloatType}, {"depthBuffer", false}})
    });
    pass.set("gtaoRenderTarget", target);
    pass.set("pdRenderTarget", call(target, "clone"));

    const auto shaderMaterial = nativeShaderMaterialConstructor();
    auto options = shaderOptions(gtao.get("GTAOShader"), true);
    own(options, "blending", NoBlending);
    own(options, "depthTest", false);
    own(options, "depthWrite", false);
    const auto ao = shaderMaterial.construct({options});
    pass.set("gtaoMaterial", ao);
    ao.get("defines").set("PERSPECTIVE_CAMERA", camera.get("isPerspectiveCamera").toBoolean() ? 1 : 0);
    setUniform(ao, "tNoise", pass.get("gtaoNoiseTexture"));
    call(uniform(ao, "resolution").get("value"), "set", {width, height});
    setUniform(ao, "cameraNear", camera.get("near"));
    setUniform(ao, "cameraFar", camera.get("far"));

    auto normal = nativeMeshNormalMaterialConstructor().construct();
    pass.set("normalMaterial", normal);
    normal.set("blending", NoBlending);

    options = shaderOptions(PoissonDenoiseShader::nativePoissonDenoiseShader().get("PoissonDenoiseShader"), true);
    own(options, "depthTest", false);
    own(options, "depthWrite", false);
    const auto denoise = shaderMaterial.construct({options});
    pass.set("pdMaterial", denoise);
    setUniform(denoise, "tDiffuse", target.get("texture"));
    setUniform(denoise, "tNoise", pass.get("pdNoiseTexture"));
    call(uniform(denoise, "resolution").get("value"), "set", {width, height});
    setUniform(denoise, "lumaPhi", 10);
    setUniform(denoise, "depthPhi", 2);
    setUniform(denoise, "normalPhi", 3);
    setUniform(denoise, "radius", 8);

    options = shaderOptions(gtao.get("GTAODepthShader"), true);
    own(options, "blending", NoBlending);
    const auto depth = shaderMaterial.construct({options});
    pass.set("depthRenderMaterial", depth);
    setUniform(depth, "cameraNear", camera.get("near"));
    setUniform(depth, "cameraFar", camera.get("far"));

    options = shaderOptions(CopyShader::nativeCopyShader().get("CopyShader"), false);
    own(options, "transparent", true);
    own(options, "depthTest", false);
    own(options, "depthWrite", false);
    configureBlend(options);
    pass.set("copyMaterial", shaderMaterial.construct({options}));

    options = shaderOptions(gtao.get("GTAOBlendShader"), false);
    own(options, "transparent", true);
    own(options, "depthTest", false);
    own(options, "depthWrite", false);
    own(options, "blending", CustomBlending);
    configureBlend(options);
    pass.set("blendMaterial", shaderMaterial.construct({options}));
    pass.set("_fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    pass.set("_originalClearColor", nativeColorConstructor().construct());

    call(pass, "setGBuffer", {parameters.toBoolean() ? parameters.get("depthTexture") : JSValue{},
                               parameters.toBoolean() ? parameters.get("normalTexture") : JSValue{}});
    if (!aoParameters.isUndefined()) call(pass, "updateGtaoMaterial", {aoParameters});
    if (!pdParameters.isUndefined()) call(pass, "updatePdMaterial", {pdParameters});
    return pass;
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    pass.set("width", width);
    pass.set("height", height);
    call(pass.get("gtaoRenderTarget"), "setSize", {width, height});
    if (const auto normal = pass.get("normalRenderTarget"); normal.toBoolean()) call(normal, "setSize", {width, height});
    call(pass.get("pdRenderTarget"), "setSize", {width, height});
    const auto camera = pass.get("camera");
    const auto ao = pass.get("gtaoMaterial");
    const auto denoise = pass.get("pdMaterial");
    call(uniform(ao, "resolution").get("value"), "set", {width, height});
    copyUniform(ao, "cameraProjectionMatrix", camera.get("projectionMatrix"));
    copyUniform(ao, "cameraProjectionMatrixInverse", camera.get("projectionMatrixInverse"));
    call(uniform(denoise, "resolution").get("value"), "set", {width, height});
    copyUniform(denoise, "cameraProjectionMatrixInverse", camera.get("projectionMatrixInverse"));
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"gtaoNoiseTexture", "pdNoiseTexture"}) call(pass.get(name), "dispose");
    if (const auto normal = pass.get("normalRenderTarget"); normal.toBoolean()) call(normal, "dispose");
    for (const auto* name : {"gtaoRenderTarget", "pdRenderTarget", "normalMaterial", "pdMaterial",
                            "copyMaterial", "depthRenderMaterial", "_fsQuad"}) call(pass.get(name), "dispose");
    return {};
}

JSValue getGtaoMap(const JSValue& pass, const Args&, const Args&) {
    return pass.get("pdRenderTarget").get("texture");
}

JSValue setGBuffer(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    const auto depth = arg(args, 0);
    if (!depth.isUndefined()) {
        pass.set("depthTexture", depth);
        pass.set("normalTexture", arg(args, 1));
        pass.set("_renderGBuffer", false);
    } else {
        auto target = pass.get("normalRenderTarget");
        if (target.isUndefined()) {
            auto texture = nativeDepthTextureConstructor().construct();
            texture.set("format", DepthStencilFormat);
            texture.set("type", UnsignedInt248Type);
            target = nativeWebGLRenderTargetConstructor().construct({
                pass.get("width"), pass.get("height"), fields({
                    {"minFilter", NearestFilter}, {"magFilter", NearestFilter},
                    {"type", HalfFloatType}, {"depthTexture", texture}
                })
            });
            pass.set("normalRenderTarget", target);
        }
        pass.set("depthTexture", target.get("depthTexture"));
        pass.set("normalTexture", target.get("texture"));
        pass.set("_renderGBuffer", true);
    }

    const auto normal = pass.get("normalTexture");
    const auto depthTexture = pass.get("depthTexture");
    for (const auto* name : {"gtaoMaterial", "pdMaterial"}) {
        auto material = pass.get(name);
        material.get("defines").set("NORMAL_VECTOR_TYPE", normal.toBoolean() ? 1 : 0);
        material.set("needsUpdate", true);
        setUniform(material, "tNormal", normal);
        setUniform(material, "tDepth", depthTexture);
    }
    setUniform(pass.get("depthRenderMaterial"), "tDepth", depthTexture);
    return {};
}

JSValue setSceneClipBox(const JSValue& pass, const Args& args, const Args&) {
    const auto box = arg(args, 0);
    auto material = pass.get("gtaoMaterial");
    auto defines = material.get("defines");
    if (box.toBoolean()) {
        material.set("needsUpdate", !defines.get("SCENE_CLIP_BOX").strictEquals(1));
        defines.set("SCENE_CLIP_BOX", 1);
        copyUniform(material, "sceneBoxMin", box.get("min"));
        copyUniform(material, "sceneBoxMax", box.get("max"));
    } else {
        material.set("needsUpdate", defines.get("SCENE_CLIP_BOX").strictEquals(JSValue(0)));
        defines.set("SCENE_CLIP_BOX", 0);
    }
    return {};
}

JSValue updateGtaoMaterial(const JSValue& pass, const Args& args, const Args&) {
    const auto parameters = arg(args, 0);
    auto material = pass.get("gtaoMaterial");
    for (const auto* name : {"radius", "distanceExponent", "thickness", "distanceFallOff", "scale"}) {
        const auto value = parameters.get(name);
        if (!value.isUndefined()) {
            setUniform(material, name, value);
            if (std::string_view(name) == "distanceFallOff") material.set("needsUpdate", true);
        }
    }
    auto defines = material.get("defines");
    const auto samples = parameters.get("samples");
    if (!samples.isUndefined() && !samples.strictEquals(defines.get("SAMPLES"))) {
        defines.set("SAMPLES", samples);
        material.set("needsUpdate", true);
    }
    const auto screenSpace = parameters.get("screenSpaceRadius");
    const JSValue screenSpaceDefine = screenSpace.toBoolean() ? 1 : 0;
    if (!screenSpace.isUndefined() && !screenSpaceDefine.strictEquals(defines.get("SCREEN_SPACE_RADIUS"))) {
        defines.set("SCREEN_SPACE_RADIUS", screenSpaceDefine);
        material.set("needsUpdate", true);
    }
    return {};
}

JSValue updatePdMaterial(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    const auto parameters = arg(args, 0);
    auto material = pass.get("pdMaterial");
    for (const auto* name : {"lumaPhi", "depthPhi", "normalPhi"}) {
        const auto value = parameters.get(name);
        if (!value.isUndefined()) setUniform(material, name, value);
    }
    const auto radius = parameters.get("radius");
    if (!radius.isUndefined() && !radius.strictEquals(pass.get("radius"))) setUniform(material, "radius", radius);
    bool update = false;
    for (const auto& [parameter, member] : {std::pair{"radiusExponent", "pdRadiusExponent"},
                                              std::pair{"rings", "pdRings"}, std::pair{"samples", "pdSamples"}}) {
        const auto value = parameters.get(parameter);
        if (!value.isUndefined() && !value.strictEquals(pass.get(member))) {
            pass.set(member, value);
            update = true;
        }
    }
    if (update) {
        auto defines = material.get("defines");
        defines.set("SAMPLES", pass.get("pdSamples"));
        const auto shader = PoissonDenoiseShader::nativePoissonDenoiseShader();
        defines.set("SAMPLE_VECTORS", shader.get("generatePdSamplePointInitializer").call({}, {
            pass.get("pdSamples"), pass.get("pdRings"), pass.get("pdRadiusExponent")
        }));
        material.set("needsUpdate", true);
    }
    return {};
}

JSValue render(const JSValue& pass, const Args& args, const Args& captures) {
    const auto renderer = arg(args, 0);
    const auto write = arg(args, 1);
    const auto read = arg(args, 2);
    if (pass.get("_renderGBuffer").toBoolean()) {
        call(pass, "_overrideVisibility");
        call(pass, "_renderOverride", {renderer, pass.get("normalMaterial"),
                                        pass.get("normalRenderTarget"), 0x7777ff, 1});
        call(pass, "_restoreVisibility");
    }
    const auto camera = pass.get("camera");
    const auto ao = pass.get("gtaoMaterial");
    const auto denoise = pass.get("pdMaterial");
    setUniform(ao, "cameraNear", camera.get("near"));
    setUniform(ao, "cameraFar", camera.get("far"));
    copyUniform(ao, "cameraProjectionMatrix", camera.get("projectionMatrix"));
    copyUniform(ao, "cameraProjectionMatrixInverse", camera.get("projectionMatrixInverse"));
    copyUniform(ao, "cameraWorldMatrix", camera.get("matrixWorld"));
    call(pass, "_renderPass", {renderer, ao, pass.get("gtaoRenderTarget"), 0xffffff, 1});
    copyUniform(denoise, "cameraProjectionMatrixInverse", camera.get("projectionMatrixInverse"));
    call(pass, "_renderPass", {renderer, denoise, pass.get("pdRenderTarget"), 0xffffff, 1});

    const auto output = pass.get("output");
    const auto types = captures[0].getInternalSlot("constructor").get("OUTPUT");
    const auto destination = [&]() { return pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : write; };
    const auto copy = [&](const JSValue& texture) {
        auto material = pass.get("copyMaterial");
        setUniform(material, "tDiffuse", texture);
        material.set("blending", NoBlending);
        call(pass, "_renderPass", {renderer, material, destination()});
    };
    if (output.strictEquals(types.get("Off"))) {
        return {};
    } else if (output.strictEquals(types.get("Diffuse"))) {
        copy(read.get("texture"));
    } else if (output.strictEquals(types.get("AO"))) {
        copy(pass.get("gtaoRenderTarget").get("texture"));
    } else if (output.strictEquals(types.get("Denoise"))) {
        copy(pass.get("pdRenderTarget").get("texture"));
    } else if (output.strictEquals(types.get("Depth"))) {
        const auto material = pass.get("depthRenderMaterial");
        setUniform(material, "cameraNear", camera.get("near"));
        setUniform(material, "cameraFar", camera.get("far"));
        call(pass, "_renderPass", {renderer, material, destination()});
    } else if (output.strictEquals(types.get("Normal"))) {
        const auto normal = pass.get("normalTexture");
        copy(normal.toBoolean() ? normal : JSValue(nullptr));
    } else if (output.strictEquals(types.get("Default"))) {
        copy(read.get("texture"));
        const auto material = pass.get("blendMaterial");
        setUniform(material, "intensity", pass.get("blendIntensity"));
        setUniform(material, "tDiffuse", pass.get("pdRenderTarget").get("texture"));
        call(pass, "_renderPass", {renderer, material, destination()});
    } else {
        call(nativeGlobalBinding("console"), "warn", {"THREE.GTAOPass: Unknown output type."});
    }
    return {};
}

JSValue renderMaterial(const JSValue& pass, const Args& args, bool overrideScene) {
    auto renderer = arg(args, 0);
    const auto material = arg(args, 1);
    auto clearColor = arg(args, 3);
    auto clearAlpha = arg(args, 4);
    call(renderer, "getClearColor", {pass.get("_originalClearColor")});
    const auto originalAlpha = call(renderer, "getClearAlpha");
    const auto originalAutoClear = renderer.get("autoClear");
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    if (overrideScene) {
        if (const auto color = material.get("clearColor"); color.toBoolean()) clearColor = color;
        if (const auto alpha = material.get("clearAlpha"); alpha.toBoolean()) clearAlpha = alpha;
    }
    if (!clearColor.isUndefined() && !clearColor.isNull()) {
        call(renderer, "setClearColor", {clearColor});
        call(renderer, "setClearAlpha", {clearAlpha.toBoolean() ? clearAlpha : JSValue(0)});
        call(renderer, "clear");
    }
    if (overrideScene) {
        auto scene = pass.get("scene");
        scene.set("overrideMaterial", material);
        call(renderer, "render", {pass.get("scene"), pass.get("camera")});
        pass.get("scene").set("overrideMaterial", nullptr);
    } else {
        pass.get("_fsQuad").set("material", material);
        call(pass.get("_fsQuad"), "render", {renderer});
    }
    renderer.set("autoClear", originalAutoClear);
    call(renderer, "setClearColor", {pass.get("_originalClearColor")});
    call(renderer, "setClearAlpha", {originalAlpha});
    return {};
}

JSValue renderPass(const JSValue& pass, const Args& args, const Args&) {
    return renderMaterial(pass, args, false);
}

JSValue renderOverride(const JSValue& pass, const Args& args, const Args&) {
    return renderMaterial(pass, args, true);
}

JSValue overrideVisibility(const JSValue& pass, const Args&, const Args&) {
    const auto visitor = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto object = arg(args, 0);
        if ((object.get("isPoints").toBoolean() || object.get("isLine").toBoolean() ||
             object.get("isLine2").toBoolean()) && object.get("visible").toBoolean()) {
            object.set("visible", false);
            call(captures[0], "push", {object});
        }
        return {};
    }, {pass.get("_visibilityCache")});
    call(pass.get("scene"), "traverse", {visitor});
    return {};
}

JSValue restoreVisibility(const JSValue& pass, const Args&, const Args&) {
    auto cache = pass.get("_visibilityCache");
    for (std::size_t i = 0; i < cache.get("length").toNumber(); ++i) cache.get(JSValue(i)).set("visible", true);
    cache.set("length", 0);
    return {};
}

JSValue generateNoise(const JSValue&, const Args& args, const Args&) {
    auto size = arg(args, 0);
    if (size.isUndefined()) size = 64;
    const auto math = nativeGlobalBinding("Math");
    const SimplexNoise simplex([&] { return call(math, "random").toNumber(); });
    auto data = nativeGlobalBinding("Uint8Array").construct({binary("*", binary("*", size, size), 4)});
    const double dimension = size.toNumber();
    for (double x = 0; x < dimension; ++x) {
        for (double y = 0; y < dimension; ++y) {
            const double index = (x * dimension + y) * 4;
            const auto sample = [&](double u, double v) { return (simplex.noise(u, v) * 0.5 + 0.5) * 255; };
            data.set(JSValue(index), sample(x, y));
            data.set(JSValue(index + 1), sample(binary("+", x, size).toNumber(), y));
            data.set(JSValue(index + 2), sample(x, binary("+", y, size).toNumber()));
            data.set(JSValue(index + 3), sample(binary("+", x, size).toNumber(), binary("+", y, size).toNumber()));
        }
    }
    auto texture = nativeDataTextureConstructor().construct({data, size, size, RGBAFormat, UnsignedByteType});
    texture.set("wrapS", RepeatWrapping);
    texture.set("wrapT", RepeatWrapping);
    texture.set("needsUpdate", true);
    return texture;
}

constexpr std::string_view classSource =
    "class GTAOPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new GTAO pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to compute the AO for.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {number} [width=512] - The width of the effect.\r\n"
    "\t * @param {number} [height=512] - The height of the effect.\r\n"
    "\t * @param {Object} [parameters] - The pass parameters.\r\n"
    "\t * @param {Object} [aoParameters] - The AO parameters.\r\n"
    "\t * @param {Object} [pdParameters] - The denoise parameters.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, width = 512, height = 512, parameters, aoParameters, pdParameters ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The width of the effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 512\r\n"
    "\t\t */\r\n"
    "\t\tthis.width = width;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The height of the effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 512\r\n"
    "\t\t */\r\n"
    "\t\tthis.height = height;\r\n"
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
    "\t\t * The camera.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Camera}\r\n"
    "\t\t */\r\n"
    "\t\tthis.camera = camera;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render the AO for.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Scene}\r\n"
    "\t\t */\r\n"
    "\t\tthis.scene = scene;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The output configuration.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.output = 0;\r\n"
    "\t\tthis._renderGBuffer = true;\r\n"
    "\t\tthis._visibilityCache = [];\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The AO blend intensity.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.blendIntensity = 1.;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The number of Poisson Denoise rings.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 2\r\n"
    "\t\t */\r\n"
    "\t\tthis.pdRings = 2.;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The Poisson Denoise radius exponent.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 2\r\n"
    "\t\t */\r\n"
    "\t\tthis.pdRadiusExponent = 2.;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The Poisson Denoise sample count.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 16\r\n"
    "\t\t */\r\n"
    "\t\tthis.pdSamples = 16;\r\n"
    "\r\n"
    "\t\tthis.gtaoNoiseTexture = generateMagicSquareNoise();\r\n"
    "\t\tthis.pdNoiseTexture = this._generateNoise();\r\n"
    "\r\n"
    "\t\tthis.gtaoRenderTarget = new WebGLRenderTarget( this.width, this.height, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.pdRenderTarget = this.gtaoRenderTarget.clone();\r\n"
    "\r\n"
    "\t\tthis.gtaoMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, GTAOShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( GTAOShader.uniforms ),\r\n"
    "\t\t\tvertexShader: GTAOShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: GTAOShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t} );\r\n"
    "\t\tthis.gtaoMaterial.defines.PERSPECTIVE_CAMERA = this.camera.isPerspectiveCamera ? 1 : 0;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.tNoise.value = this.gtaoNoiseTexture;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.resolution.value.set( this.width, this.height );\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraNear.value = this.camera.near;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraFar.value = this.camera.far;\r\n"
    "\r\n"
    "\t\tthis.normalMaterial = new MeshNormalMaterial();\r\n"
    "\t\tthis.normalMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.pdMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, PoissonDenoiseShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( PoissonDenoiseShader.uniforms ),\r\n"
    "\t\t\tvertexShader: PoissonDenoiseShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: PoissonDenoiseShader.fragmentShader,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t} );\r\n"
    "\t\tthis.pdMaterial.uniforms.tDiffuse.value = this.gtaoRenderTarget.texture;\r\n"
    "\t\tthis.pdMaterial.uniforms.tNoise.value = this.pdNoiseTexture;\r\n"
    "\t\tthis.pdMaterial.uniforms.resolution.value.set( this.width, this.height );\r\n"
    "\t\tthis.pdMaterial.uniforms.lumaPhi.value = 10;\r\n"
    "\t\tthis.pdMaterial.uniforms.depthPhi.value = 2;\r\n"
    "\t\tthis.pdMaterial.uniforms.normalPhi.value = 3;\r\n"
    "\t\tthis.pdMaterial.uniforms.radius.value = 8;\r\n"
    "\r\n"
    "\t\tthis.depthRenderMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, GTAODepthShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( GTAODepthShader.uniforms ),\r\n"
    "\t\t\tvertexShader: GTAODepthShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: GTAODepthShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending\r\n"
    "\t\t} );\r\n"
    "\t\tthis.depthRenderMaterial.uniforms.cameraNear.value = this.camera.near;\r\n"
    "\t\tthis.depthRenderMaterial.uniforms.cameraFar.value = this.camera.far;\r\n"
    "\r\n"
    "\t\tthis.copyMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( CopyShader.uniforms ),\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\ttransparent: true,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\tblendSrc: DstColorFactor,\r\n"
    "\t\t\tblendDst: ZeroFactor,\r\n"
    "\t\t\tblendEquation: AddEquation,\r\n"
    "\t\t\tblendSrcAlpha: DstAlphaFactor,\r\n"
    "\t\t\tblendDstAlpha: ZeroFactor,\r\n"
    "\t\t\tblendEquationAlpha: AddEquation\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis.blendMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( GTAOBlendShader.uniforms ),\r\n"
    "\t\t\tvertexShader: GTAOBlendShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: GTAOBlendShader.fragmentShader,\r\n"
    "\t\t\ttransparent: true,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\tblending: CustomBlending,\r\n"
    "\t\t\tblendSrc: DstColorFactor,\r\n"
    "\t\t\tblendDst: ZeroFactor,\r\n"
    "\t\t\tblendEquation: AddEquation,\r\n"
    "\t\t\tblendSrcAlpha: DstAlphaFactor,\r\n"
    "\t\t\tblendDstAlpha: ZeroFactor,\r\n"
    "\t\t\tblendEquationAlpha: AddEquation\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t\tthis._originalClearColor = new Color();\r\n"
    "\r\n"
    "\t\tthis.setGBuffer( parameters ? parameters.depthTexture : undefined, parameters ? parameters.normalTexture : undefined );\r\n"
    "\r\n"
    "\t\tif ( aoParameters !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.updateGtaoMaterial( aoParameters );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( pdParameters !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.updatePdMaterial( pdParameters );\r\n"
    "\r\n"
    "\t\t}\r\n"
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
    "\t\tthis.width = width;\r\n"
    "\t\tthis.height = height;\r\n"
    "\r\n"
    "\t\tthis.gtaoRenderTarget.setSize( width, height );\r\n"
    "\t\tif ( this.normalRenderTarget ) this.normalRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.pdRenderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t\tthis.gtaoMaterial.uniforms.resolution.value.set( width, height );\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraProjectionMatrix.value.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraProjectionMatrixInverse.value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\r\n"
    "\t\tthis.pdMaterial.uniforms.resolution.value.set( width, height );\r\n"
    "\t\tthis.pdMaterial.uniforms.cameraProjectionMatrixInverse.value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis.gtaoNoiseTexture.dispose();\r\n"
    "\t\tthis.pdNoiseTexture.dispose();\r\n"
    "\t\tif ( this.normalRenderTarget ) this.normalRenderTarget.dispose();\r\n"
    "\t\tthis.gtaoRenderTarget.dispose();\r\n"
    "\t\tthis.pdRenderTarget.dispose();\r\n"
    "\t\tthis.normalMaterial.dispose();\r\n"
    "\t\tthis.pdMaterial.dispose();\r\n"
    "\t\tthis.copyMaterial.dispose();\r\n"
    "\t\tthis.depthRenderMaterial.dispose();\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * A texture holding the computed AO.\r\n"
    "\t *\r\n"
    "\t * @type {Texture}\r\n"
    "\t * @readonly\r\n"
    "\t */\r\n"
    "\tget gtaoMap() {\r\n"
    "\r\n"
    "\t\treturn this.pdRenderTarget.texture;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Configures the GBuffer of this pass. If no arguments are passed,\r\n"
    "\t * the pass creates an internal render target for holding depth\r\n"
    "\t * and normal data. External depth and normal data must use separate\r\n"
    "\t * textures and remain owned by the caller.\r\n"
    "\t * If no normal texture is supplied, normals are reconstructed from depth\r\n"
    "\t * for AO and denoising, and the normal output displays black.\r\n"
    "\t *\r\n"
    "\t * @param {DepthTexture} [depthTexture] - The depth texture.\r\n"
    "\t * @param {Texture} [normalTexture] - The normal texture.\r\n"
    "\t */\r\n"
    "\tsetGBuffer( depthTexture, normalTexture ) {\r\n"
    "\r\n"
    "\t\tif ( depthTexture !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.depthTexture = depthTexture;\r\n"
    "\t\t\tthis.normalTexture = normalTexture;\r\n"
    "\t\t\tthis._renderGBuffer = false;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tif ( this.normalRenderTarget === undefined ) {\r\n"
    "\r\n"
    "\t\t\t\tconst depthTexture = new DepthTexture();\r\n"
    "\t\t\t\tdepthTexture.format = DepthStencilFormat;\r\n"
    "\t\t\t\tdepthTexture.type = UnsignedInt248Type;\r\n"
    "\t\t\t\tthis.normalRenderTarget = new WebGLRenderTarget( this.width, this.height, {\r\n"
    "\t\t\t\t\tminFilter: NearestFilter,\r\n"
    "\t\t\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\t\t\ttype: HalfFloatType,\r\n"
    "\t\t\t\t\tdepthTexture: depthTexture\r\n"
    "\t\t\t\t} );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tthis.depthTexture = this.normalRenderTarget.depthTexture;\r\n"
    "\t\t\tthis.normalTexture = this.normalRenderTarget.texture;\r\n"
    "\t\t\tthis._renderGBuffer = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst normalVectorType = ( this.normalTexture ) ? 1 : 0;\r\n"
    "\r\n"
    "\t\tthis.gtaoMaterial.defines.NORMAL_VECTOR_TYPE = normalVectorType;\r\n"
    "\t\tthis.gtaoMaterial.needsUpdate = true;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.tNormal.value = this.normalTexture;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.tDepth.value = this.depthTexture;\r\n"
    "\r\n"
    "\t\tthis.pdMaterial.defines.NORMAL_VECTOR_TYPE = normalVectorType;\r\n"
    "\t\tthis.pdMaterial.needsUpdate = true;\r\n"
    "\t\tthis.pdMaterial.uniforms.tNormal.value = this.normalTexture;\r\n"
    "\t\tthis.pdMaterial.uniforms.tDepth.value = this.depthTexture;\r\n"
    "\r\n"
    "\t\tthis.depthRenderMaterial.uniforms.tDepth.value = this.depthTexture;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Configures the clip box of the GTAO shader with the given AABB.\r\n"
    "\t *\r\n"
    "\t * @param {?Box3} box - The AABB enclosing the scene that should receive AO. When passing\r\n"
    "\t * `null`, to clip box is used.\r\n"
    "\t */\r\n"
    "\tsetSceneClipBox( box ) {\r\n"
    "\r\n"
    "\t\tif ( box ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.needsUpdate = this.gtaoMaterial.defines.SCENE_CLIP_BOX !== 1;\r\n"
    "\t\t\tthis.gtaoMaterial.defines.SCENE_CLIP_BOX = 1;\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.sceneBoxMin.value.copy( box.min );\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.sceneBoxMax.value.copy( box.max );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.needsUpdate = this.gtaoMaterial.defines.SCENE_CLIP_BOX === 0;\r\n"
    "\t\t\tthis.gtaoMaterial.defines.SCENE_CLIP_BOX = 0;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Updates the GTAO material from the given parameter object.\r\n"
    "\t *\r\n"
    "\t * @param {Object} parameters - The GTAO material parameters.\r\n"
    "\t */\r\n"
    "\tupdateGtaoMaterial( parameters ) {\r\n"
    "\r\n"
    "\t\tif ( parameters.radius !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.radius.value = parameters.radius;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.distanceExponent !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.distanceExponent.value = parameters.distanceExponent;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.thickness !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.thickness.value = parameters.thickness;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.distanceFallOff !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.distanceFallOff.value = parameters.distanceFallOff;\r\n"
    "\t\t\tthis.gtaoMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.scale !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.uniforms.scale.value = parameters.scale;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.samples !== undefined && parameters.samples !== this.gtaoMaterial.defines.SAMPLES ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.defines.SAMPLES = parameters.samples;\r\n"
    "\t\t\tthis.gtaoMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.screenSpaceRadius !== undefined && ( parameters.screenSpaceRadius ? 1 : 0 ) !== this.gtaoMaterial.defines.SCREEN_SPACE_RADIUS ) {\r\n"
    "\r\n"
    "\t\t\tthis.gtaoMaterial.defines.SCREEN_SPACE_RADIUS = parameters.screenSpaceRadius ? 1 : 0;\r\n"
    "\t\t\tthis.gtaoMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Updates the Denoise material from the given parameter object.\r\n"
    "\t *\r\n"
    "\t * @param {Object} parameters - The denoise parameters.\r\n"
    "\t */\r\n"
    "\tupdatePdMaterial( parameters ) {\r\n"
    "\r\n"
    "\t\tlet updateShader = false;\r\n"
    "\r\n"
    "\t\tif ( parameters.lumaPhi !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdMaterial.uniforms.lumaPhi.value = parameters.lumaPhi;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.depthPhi !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdMaterial.uniforms.depthPhi.value = parameters.depthPhi;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.normalPhi !== undefined ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdMaterial.uniforms.normalPhi.value = parameters.normalPhi;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.radius !== undefined && parameters.radius !== this.radius ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdMaterial.uniforms.radius.value = parameters.radius;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.radiusExponent !== undefined && parameters.radiusExponent !== this.pdRadiusExponent ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdRadiusExponent = parameters.radiusExponent;\r\n"
    "\t\t\tupdateShader = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.rings !== undefined && parameters.rings !== this.pdRings ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdRings = parameters.rings;\r\n"
    "\t\t\tupdateShader = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( parameters.samples !== undefined && parameters.samples !== this.pdSamples ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdSamples = parameters.samples;\r\n"
    "\t\t\tupdateShader = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( updateShader ) {\r\n"
    "\r\n"
    "\t\t\tthis.pdMaterial.defines.SAMPLES = this.pdSamples;\r\n"
    "\t\t\tthis.pdMaterial.defines.SAMPLE_VECTORS = generatePdSamplePointInitializer( this.pdSamples, this.pdRings, this.pdRadiusExponent );\r\n"
    "\t\t\tthis.pdMaterial.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the GTAO pass.\r\n"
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
    "\t\t// render normals and depth (honor only meshes, points and lines do not contribute to AO)\r\n"
    "\r\n"
    "\t\tif ( this._renderGBuffer ) {\r\n"
    "\r\n"
    "\t\t\tthis._overrideVisibility();\r\n"
    "\t\t\tthis._renderOverride( renderer, this.normalMaterial, this.normalRenderTarget, 0x7777ff, 1.0 );\r\n"
    "\t\t\tthis._restoreVisibility();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// render AO\r\n"
    "\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraNear.value = this.camera.near;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraFar.value = this.camera.far;\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraProjectionMatrix.value.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraProjectionMatrixInverse.value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\t\tthis.gtaoMaterial.uniforms.cameraWorldMatrix.value.copy( this.camera.matrixWorld );\r\n"
    "\t\tthis._renderPass( renderer, this.gtaoMaterial, this.gtaoRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t// render poisson denoise\r\n"
    "\r\n"
    "\t\tthis.pdMaterial.uniforms.cameraProjectionMatrixInverse.value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\t\tthis._renderPass( renderer, this.pdMaterial, this.pdRenderTarget, 0xffffff, 1.0 );\r\n"
    "\r\n"
    "\t\t// output result to screen\r\n"
    "\r\n"
    "\t\tswitch ( this.output ) {\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Off:\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Diffuse:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms.tDiffuse.value = readBuffer.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.AO:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms.tDiffuse.value = this.gtaoRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Denoise:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms.tDiffuse.value = this.pdRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Depth:\r\n"
    "\r\n"
    "\t\t\t\tthis.depthRenderMaterial.uniforms.cameraNear.value = this.camera.near;\r\n"
    "\t\t\t\tthis.depthRenderMaterial.uniforms.cameraFar.value = this.camera.far;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.depthRenderMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Normal:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms.tDiffuse.value = this.normalTexture || null;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase GTAOPass.OUTPUT.Default:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms.tDiffuse.value = readBuffer.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tthis.blendMaterial.uniforms.intensity.value = this.blendIntensity;\r\n"
    "\t\t\t\tthis.blendMaterial.uniforms.tDiffuse.value = this.pdRenderTarget.texture;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.blendMaterial, this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tdefault:\r\n"
    "\t\t\t\tconsole.warn( 'THREE.GTAOPass: Unknown output type.' );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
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
    "\t\tthis._fsQuad.material = passMaterial;\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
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
    "\r\n"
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
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_overrideVisibility() {\r\n"
    "\r\n"
    "\t\tconst scene = this.scene;\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tscene.traverse( function ( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( ( object.isPoints || object.isLine || object.isLine2 ) && object.visible ) {\r\n"
    "\r\n"
    "\t\t\t\tobject.visible = false;\r\n"
    "\t\t\t\tcache.push( object );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_restoreVisibility() {\r\n"
    "\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < cache.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tcache[ i ].visible = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tcache.length = 0;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_generateNoise( size = 64 ) {\r\n"
    "\r\n"
    "\t\tconst simplex = new SimplexNoise();\r\n"
    "\r\n"
    "\t\tconst arraySize = size * size * 4;\r\n"
    "\t\tconst data = new Uint8Array( arraySize );\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < size; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tfor ( let j = 0; j < size; j ++ ) {\r\n"
    "\r\n"
    "\t\t\t\tconst x = i;\r\n"
    "\t\t\t\tconst y = j;\r\n"
    "\r\n"
    "\t\t\t\tdata[ ( i * size + j ) * 4 ] = ( simplex.noise( x, y ) * 0.5 + 0.5 ) * 255;\r\n"
    "\t\t\t\tdata[ ( i * size + j ) * 4 + 1 ] = ( simplex.noise( x + size, y ) * 0.5 + 0.5 ) * 255;\r\n"
    "\t\t\t\tdata[ ( i * size + j ) * 4 + 2 ] = ( simplex.noise( x, y + size ) * 0.5 + 0.5 ) * 255;\r\n"
    "\t\t\t\tdata[ ( i * size + j ) * 4 + 3 ] = ( simplex.noise( x + size, y + size ) * 0.5 + 0.5 ) * 255;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst noiseTexture = new DataTexture( data, size, size, RGBAFormat, UnsignedByteType );\r\n"
    "\t\tnoiseTexture.wrapS = RepeatWrapping;\r\n"
    "\t\tnoiseTexture.wrapT = RepeatWrapping;\r\n"
    "\t\tnoiseTexture.needsUpdate = true;\r\n"
    "\r\n"
    "\t\treturn noiseTexture;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";
constexpr auto setSizeSource = classSource.substr(5657, 725);
constexpr auto disposeSource = classSource.substr(6535, 390);
constexpr auto getGtaoMapSource = classSource.substr(7023, 62);
constexpr auto setGBufferSource = classSource.substr(7624, 1403);
constexpr auto setSceneClipBoxSource = classSource.substr(9244, 473);
constexpr auto updateGtaoMaterialSource = classSource.substr(9867, 1255);
constexpr auto updatePdMaterialSource = classSource.substr(11269, 1374);
constexpr auto renderSource = classSource.substr(13151, 3224);
constexpr auto renderPassSource = classSource.substr(16397, 821);
constexpr auto renderOverrideSource = classSource.substr(17223, 931);
constexpr auto overrideVisibilitySource = classSource.substr(18159, 307);
constexpr auto restoreVisibilitySource = classSource.substr(18471, 182);
constexpr auto generateNoiseSource = classSource.substr(18658, 898);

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

JSValue nativeGTAOPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "GTAOPass");
    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {home}, "GTAOPass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(std::string(classSource));
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));

    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);
    auto getter = JSValue::function(getGtaoMap, {}, "get gtaoMap", 0);
    getter.setFunctionSourceText(std::string(getGtaoMapSource));
    JSPropertyDescriptor descriptor;
    descriptor.getter = getter;
    descriptor.configurable = true;
    prototype.defineProperty("gtaoMap", descriptor);
    method(prototype, "setGBuffer", 2, setGBuffer, setGBufferSource);
    method(prototype, "setSceneClipBox", 1, setSceneClipBox, setSceneClipBoxSource);
    method(prototype, "updateGtaoMaterial", 1, updateGtaoMaterial, updateGtaoMaterialSource);
    method(prototype, "updatePdMaterial", 1, updatePdMaterial, updatePdMaterialSource);
    method(prototype, "render", 3, render, renderSource, {home});
    method(prototype, "_renderPass", 5, renderPass, renderPassSource);
    method(prototype, "_renderOverride", 5, renderOverride, renderOverrideSource);
    method(prototype, "_overrideVisibility", 0, overrideVisibility, overrideVisibilitySource);
    method(prototype, "_restoreVisibility", 0, restoreVisibility, restoreVisibilitySource);
    method(prototype, "_generateNoise", 0, generateNoise, generateNoiseSource);
    constructor.set("OUTPUT", fields({{"Off", -1}, {"Default", 0}, {"Diffuse", 1}, {"Depth", 2},
                                      {"Normal", 3}, {"AO", 4}, {"Denoise", 5}}));

    auto module = JSValue::object();
    own(module, "GTAOPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeGTAOPassBinding(const std::string& name) {
    return nativeGTAOPassModule().get(name);
}

JSValue nativeGTAOPassConstructor() {
    return nativeGTAOPassBinding("GTAOPass");
}
