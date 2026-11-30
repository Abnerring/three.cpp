// Pinned examples/jsm/postprocessing/RenderPixelatedPass.js SHA-256: 9e7fb11fa5a274b1c50bb501de8f4a8e657216e723321b7b891d155662e7ab38
#include "postprocessing/RenderPixelatedPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshNormalMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Vector2.h"
#include "math/Vector4.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "textures/DepthTexture.h"

#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

void configureTexture(const JSValue& pass, const char* target) {
    pass.get(target).get("texture").set("minFilter", NearestFilter);
    pass.get(target).get("texture").set("magFilter", NearestFilter);
    pass.get(target).get("texture").set("type", HalfFloatType);
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto parent = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = parent.construct({}, newTarget);
    const auto inputOptions = arg(args, 3);
    const auto options = inputOptions.isUndefined() ? JSValue::object() : inputOptions;

    pass.set("pixelSize", arg(args, 0));
    pass.set("scene", arg(args, 1));
    pass.set("camera", arg(args, 2));
    const auto normalStrength = options.get("normalEdgeStrength");
    pass.set("normalEdgeStrength", normalStrength.toBoolean() ? normalStrength : JSValue(0.3));
    const auto depthStrength = options.get("depthEdgeStrength");
    pass.set("depthEdgeStrength", depthStrength.toBoolean() ? depthStrength : JSValue(0.4));
    pass.set("pixelatedMaterial", pass.get("_createPixelatedMaterial").call(pass));

    pass.set("_resolution", captures[1].construct());
    pass.set("_renderResolution", captures[1].construct());
    pass.set("_normalMaterial", captures[2].construct());
    const auto& renderTarget = captures[3];
    pass.set("_beautyRenderTarget", renderTarget.construct());
    configureTexture(pass, "_beautyRenderTarget");
    pass.get("_beautyRenderTarget").set("depthTexture", captures[4].construct());
    pass.set("_normalRenderTarget", renderTarget.construct());
    configureTexture(pass, "_normalRenderTarget");
    pass.set("_fsQuad", captures[5].construct({pass.get("pixelatedMaterial")}));
    return pass;
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"_beautyRenderTarget", "_normalRenderTarget", "pixelatedMaterial",
                             "_normalMaterial", "_fsQuad"}) {
        const auto resource = pass.get(name);
        resource.get("dispose").call(resource);
    }
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    const auto resolution = pass.get("_resolution");
    resolution.get("set").call(resolution, {width, height});

    const auto renderResolution = pass.get("_renderResolution");
    const auto setRenderResolution = renderResolution.get("set");
    const auto xPixels = JSOperators::int32(GeometryRuntime::binary("/", width, pass.get("pixelSize")));
    const auto yPixels = JSOperators::int32(GeometryRuntime::binary("/", height, pass.get("pixelSize")));
    setRenderResolution.call(renderResolution, {xPixels, yPixels});

    const auto resized = pass.get("_renderResolution");
    const auto x = resized.get("x");
    const auto y = resized.get("y");
    for (const auto* name : {"_beautyRenderTarget", "_normalRenderTarget"}) {
        const auto target = pass.get(name);
        target.get("setSize").call(target, {x, y});
    }
    const auto uniform = pass.get("_fsQuad").get("material").get("uniforms").get("resolution").get("value");
    uniform.get("set").call(uniform, {x, y, 1.0 / x.toNumber(), 1.0 / y.toNumber()});
    return {};
}

JSValue setPixelSize(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    pass.set("pixelSize", arg(args, 0));
    pass.get("setSize").call(pass, {pass.get("_resolution").get("x"), pass.get("_resolution").get("y")});
    return {};
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto uniforms = pass.get("_fsQuad").get("material").get("uniforms");
    uniforms.get("normalEdgeStrength").set("value", pass.get("normalEdgeStrength"));
    uniforms.get("depthEdgeStrength").set("value", pass.get("depthEdgeStrength"));

    renderer.get("setRenderTarget").call(renderer, {pass.get("_beautyRenderTarget")});
    renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});

    const auto previousOverride = pass.get("scene").get("overrideMaterial");
    renderer.get("setRenderTarget").call(renderer, {pass.get("_normalRenderTarget")});
    pass.get("scene").set("overrideMaterial", pass.get("_normalMaterial"));
    renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});
    pass.get("scene").set("overrideMaterial", previousOverride);

    uniforms.get("tDiffuse").set("value", pass.get("_beautyRenderTarget").get("texture"));
    uniforms.get("tDepth").set("value", pass.get("_beautyRenderTarget").get("depthTexture"));
    uniforms.get("tNormal").set("value", pass.get("_normalRenderTarget").get("texture"));

    if (pass.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {arg(args, 1)});
        if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    }
    const auto quad = pass.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    return {};
}

constexpr char vertexShader[] =
    "\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvUv = uv;\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\n"
    "\t\t\t\t}\n"
    "\t\t\t";

constexpr char fragmentShader[] =
    "\n"
    "\t\t\t\tuniform sampler2D tDiffuse;\n"
    "\t\t\t\tuniform sampler2D tDepth;\n"
    "\t\t\t\tuniform sampler2D tNormal;\n"
    "\t\t\t\tuniform vec4 resolution;\n"
    "\t\t\t\tuniform float normalEdgeStrength;\n"
    "\t\t\t\tuniform float depthEdgeStrength;\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\n"
    "\t\t\t\tfloat getDepth(int x, int y) {\n"
    "\n"
    "\t\t\t\t\treturn texture2D( tDepth, vUv + vec2(x, y) * resolution.zw ).r;\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tvec3 getNormal(int x, int y) {\n"
    "\n"
    "\t\t\t\t\treturn texture2D( tNormal, vUv + vec2(x, y) * resolution.zw ).rgb * 2.0 - 1.0;\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tfloat depthEdgeIndicator(float depth, vec3 normal) {\n"
    "\n"
    "\t\t\t\t\tfloat diff = 0.0;\n"
    "\t\t\t\t\tdiff += clamp(getDepth(1, 0) - depth, 0.0, 1.0);\n"
    "\t\t\t\t\tdiff += clamp(getDepth(-1, 0) - depth, 0.0, 1.0);\n"
    "\t\t\t\t\tdiff += clamp(getDepth(0, 1) - depth, 0.0, 1.0);\n"
    "\t\t\t\t\tdiff += clamp(getDepth(0, -1) - depth, 0.0, 1.0);\n"
    "\t\t\t\t\treturn floor(smoothstep(0.01, 0.02, diff) * 2.) / 2.;\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tfloat neighborNormalEdgeIndicator(int x, int y, float depth, vec3 normal) {\n"
    "\n"
    "\t\t\t\t\tfloat depthDiff = getDepth(x, y) - depth;\n"
    "\t\t\t\t\tvec3 neighborNormal = getNormal(x, y);\n"
    "\n"
    "\t\t\t\t\t// Edge pixels should yield to faces who's normals are closer to the bias normal.\n"
    "\t\t\t\t\tvec3 normalEdgeBias = vec3(1., 1., 1.); // This should probably be a parameter.\n"
    "\t\t\t\t\tfloat normalDiff = dot(normal - neighborNormal, normalEdgeBias);\n"
    "\t\t\t\t\tfloat normalIndicator = clamp(smoothstep(-.01, .01, normalDiff), 0.0, 1.0);\n"
    "\n"
    "\t\t\t\t\t// Only the shallower pixel should detect the normal edge.\n"
    "\t\t\t\t\tfloat depthIndicator = clamp(sign(depthDiff * .25 + .0025), 0.0, 1.0);\n"
    "\n"
    "\t\t\t\t\treturn (1.0 - dot(normal, neighborNormal)) * depthIndicator * normalIndicator;\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tfloat normalEdgeIndicator(float depth, vec3 normal) {\n"
    "\n"
    "\t\t\t\t\tfloat indicator = 0.0;\n"
    "\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(0, -1, depth, normal);\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(0, 1, depth, normal);\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(-1, 0, depth, normal);\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(1, 0, depth, normal);\n"
    "\n"
    "\t\t\t\t\treturn step(0.1, indicator);\n"
    "\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tvec4 texel = texture2D( tDiffuse, vUv );\n"
    "\n"
    "\t\t\t\t\tfloat depth = 0.0;\n"
    "\t\t\t\t\tvec3 normal = vec3(0.0);\n"
    "\n"
    "\t\t\t\t\tif (depthEdgeStrength > 0.0 || normalEdgeStrength > 0.0) {\n"
    "\n"
    "\t\t\t\t\t\tdepth = getDepth(0, 0);\n"
    "\t\t\t\t\t\tnormal = getNormal(0, 0);\n"
    "\n"
    "\t\t\t\t\t}\n"
    "\n"
    "\t\t\t\t\tfloat dei = 0.0;\n"
    "\t\t\t\t\tif (depthEdgeStrength > 0.0)\n"
    "\t\t\t\t\t\tdei = depthEdgeIndicator(depth, normal);\n"
    "\n"
    "\t\t\t\t\tfloat nei = 0.0;\n"
    "\t\t\t\t\tif (normalEdgeStrength > 0.0)\n"
    "\t\t\t\t\t\tnei = normalEdgeIndicator(depth, normal);\n"
    "\n"
    "\t\t\t\t\tfloat Strength = dei > 0.0 ? (1.0 - depthEdgeStrength * dei) : (1.0 + normalEdgeStrength * nei);\n"
    "\n"
    "\t\t\t\t\tgl_FragColor = texel * Strength;\n"
    "\n"
    "\t\t\t\t}\n"
    "\t\t\t";

constexpr char classSource[] =
    "class RenderPixelatedPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new render pixelated pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} pixelSize - The effect's pixel size.\r\n"
    "\t * @param {Scene} scene - The scene to render.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {{normalEdgeStrength:number,depthEdgeStrength:number}} options - The pass options.\r\n"
    "\t */\r\n"
    "\tconstructor( pixelSize, scene, camera, options = {} ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The effect's pixel size.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t */\r\n"
    "\t\tthis.pixelSize = pixelSize;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render.\r\n"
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
    "\t\t * The normal edge strength.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0.3\r\n"
    "\t\t */\r\n"
    "\t\tthis.normalEdgeStrength = options.normalEdgeStrength || 0.3;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The normal edge strength.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0.4\r\n"
    "\t\t */\r\n"
    "\t\tthis.depthEdgeStrength = options.depthEdgeStrength || 0.4;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pixelated material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.pixelatedMaterial = this._createPixelatedMaterial();\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._resolution = new Vector2();\r\n"
    "\t\tthis._renderResolution = new Vector2();\r\n"
    "\r\n"
    "\t\tthis._normalMaterial = new MeshNormalMaterial();\r\n"
    "\r\n"
    "\t\tthis._beautyRenderTarget = new WebGLRenderTarget();\r\n"
    "\t\tthis._beautyRenderTarget.texture.minFilter = NearestFilter;\r\n"
    "\t\tthis._beautyRenderTarget.texture.magFilter = NearestFilter;\r\n"
    "\t\tthis._beautyRenderTarget.texture.type = HalfFloatType;\r\n"
    "\t\tthis._beautyRenderTarget.depthTexture = new DepthTexture();\r\n"
    "\r\n"
    "\t\tthis._normalRenderTarget = new WebGLRenderTarget();\r\n"
    "\t\tthis._normalRenderTarget.texture.minFilter = NearestFilter;\r\n"
    "\t\tthis._normalRenderTarget.texture.magFilter = NearestFilter;\r\n"
    "\t\tthis._normalRenderTarget.texture.type = HalfFloatType;\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.pixelatedMaterial );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis._beautyRenderTarget.dispose();\r\n"
    "\t\tthis._normalRenderTarget.dispose();\r\n"
    "\r\n"
    "\t\tthis.pixelatedMaterial.dispose();\r\n"
    "\t\tthis._normalMaterial.dispose();\r\n"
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
    "\t\tthis._resolution.set( width, height );\r\n"
    "\t\tthis._renderResolution.set( ( width / this.pixelSize ) | 0, ( height / this.pixelSize ) | 0 );\r\n"
    "\t\tconst { x, y } = this._renderResolution;\r\n"
    "\t\tthis._beautyRenderTarget.setSize( x, y );\r\n"
    "\t\tthis._normalRenderTarget.setSize( x, y );\r\n"
    "\t\tthis._fsQuad.material.uniforms.resolution.value.set( x, y, 1 / x, 1 / y );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the effect's pixel size.\r\n"
    "\t *\r\n"
    "\t * @param {number} pixelSize - The pixel size to set.\r\n"
    "\t */\r\n"
    "\tsetPixelSize( pixelSize ) {\r\n"
    "\r\n"
    "\t\tthis.pixelSize = pixelSize;\r\n"
    "\t\tthis.setSize( this._resolution.x, this._resolution.y );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the pixelation pass.\r\n"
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
    "\t\tconst uniforms = this._fsQuad.material.uniforms;\r\n"
    "\t\tuniforms.normalEdgeStrength.value = this.normalEdgeStrength;\r\n"
    "\t\tuniforms.depthEdgeStrength.value = this.depthEdgeStrength;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this._beautyRenderTarget );\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\r\n"
    "\t\tconst overrideMaterial_old = this.scene.overrideMaterial;\r\n"
    "\t\trenderer.setRenderTarget( this._normalRenderTarget );\r\n"
    "\t\tthis.scene.overrideMaterial = this._normalMaterial;\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\t\tthis.scene.overrideMaterial = overrideMaterial_old;\r\n"
    "\r\n"
    "\t\tuniforms.tDiffuse.value = this._beautyRenderTarget.texture;\r\n"
    "\t\tuniforms.tDepth.value = this._beautyRenderTarget.depthTexture;\r\n"
    "\t\tuniforms.tNormal.value = this._normalRenderTarget.texture;\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\r\n"
    "\t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_createPixelatedMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\ttDiffuse: { value: null },\r\n"
    "\t\t\t\ttDepth: { value: null },\r\n"
    "\t\t\t\ttNormal: { value: null },\r\n"
    "\t\t\t\tresolution: { value: new Vector4() },\r\n"
    "\t\t\t\tnormalEdgeStrength: { value: 0 },\r\n"
    "\t\t\t\tdepthEdgeStrength: { value: 0 }\r\n"
    "\t\t\t},\r\n"
    "\t\t\tvertexShader: /* glsl */`\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\t\t\t`,\r\n"
    "\t\t\tfragmentShader: /* glsl */`\r\n"
    "\t\t\t\tuniform sampler2D tDiffuse;\r\n"
    "\t\t\t\tuniform sampler2D tDepth;\r\n"
    "\t\t\t\tuniform sampler2D tNormal;\r\n"
    "\t\t\t\tuniform vec4 resolution;\r\n"
    "\t\t\t\tuniform float normalEdgeStrength;\r\n"
    "\t\t\t\tuniform float depthEdgeStrength;\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tfloat getDepth(int x, int y) {\r\n"
    "\r\n"
    "\t\t\t\t\treturn texture2D( tDepth, vUv + vec2(x, y) * resolution.zw ).r;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvec3 getNormal(int x, int y) {\r\n"
    "\r\n"
    "\t\t\t\t\treturn texture2D( tNormal, vUv + vec2(x, y) * resolution.zw ).rgb * 2.0 - 1.0;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tfloat depthEdgeIndicator(float depth, vec3 normal) {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat diff = 0.0;\r\n"
    "\t\t\t\t\tdiff += clamp(getDepth(1, 0) - depth, 0.0, 1.0);\r\n"
    "\t\t\t\t\tdiff += clamp(getDepth(-1, 0) - depth, 0.0, 1.0);\r\n"
    "\t\t\t\t\tdiff += clamp(getDepth(0, 1) - depth, 0.0, 1.0);\r\n"
    "\t\t\t\t\tdiff += clamp(getDepth(0, -1) - depth, 0.0, 1.0);\r\n"
    "\t\t\t\t\treturn floor(smoothstep(0.01, 0.02, diff) * 2.) / 2.;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tfloat neighborNormalEdgeIndicator(int x, int y, float depth, vec3 normal) {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat depthDiff = getDepth(x, y) - depth;\r\n"
    "\t\t\t\t\tvec3 neighborNormal = getNormal(x, y);\r\n"
    "\r\n"
    "\t\t\t\t\t// Edge pixels should yield to faces who's normals are closer to the bias normal.\r\n"
    "\t\t\t\t\tvec3 normalEdgeBias = vec3(1., 1., 1.); // This should probably be a parameter.\r\n"
    "\t\t\t\t\tfloat normalDiff = dot(normal - neighborNormal, normalEdgeBias);\r\n"
    "\t\t\t\t\tfloat normalIndicator = clamp(smoothstep(-.01, .01, normalDiff), 0.0, 1.0);\r\n"
    "\r\n"
    "\t\t\t\t\t// Only the shallower pixel should detect the normal edge.\r\n"
    "\t\t\t\t\tfloat depthIndicator = clamp(sign(depthDiff * .25 + .0025), 0.0, 1.0);\r\n"
    "\r\n"
    "\t\t\t\t\treturn (1.0 - dot(normal, neighborNormal)) * depthIndicator * normalIndicator;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tfloat normalEdgeIndicator(float depth, vec3 normal) {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat indicator = 0.0;\r\n"
    "\r\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(0, -1, depth, normal);\r\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(0, 1, depth, normal);\r\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(-1, 0, depth, normal);\r\n"
    "\t\t\t\t\tindicator += neighborNormalEdgeIndicator(1, 0, depth, normal);\r\n"
    "\r\n"
    "\t\t\t\t\treturn step(0.1, indicator);\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tvec4 texel = texture2D( tDiffuse, vUv );\r\n"
    "\r\n"
    "\t\t\t\t\tfloat depth = 0.0;\r\n"
    "\t\t\t\t\tvec3 normal = vec3(0.0);\r\n"
    "\r\n"
    "\t\t\t\t\tif (depthEdgeStrength > 0.0 || normalEdgeStrength > 0.0) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tdepth = getDepth(0, 0);\r\n"
    "\t\t\t\t\t\tnormal = getNormal(0, 0);\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tfloat dei = 0.0;\r\n"
    "\t\t\t\t\tif (depthEdgeStrength > 0.0)\r\n"
    "\t\t\t\t\t\tdei = depthEdgeIndicator(depth, normal);\r\n"
    "\r\n"
    "\t\t\t\t\tfloat nei = 0.0;\r\n"
    "\t\t\t\t\tif (normalEdgeStrength > 0.0)\r\n"
    "\t\t\t\t\t\tnei = normalEdgeIndicator(depth, normal);\r\n"
    "\r\n"
    "\t\t\t\t\tfloat Strength = dei > 0.0 ? (1.0 - depthEdgeStrength * dei) : (1.0 + normalEdgeStrength * nei);\r\n"
    "\r\n"
    "\t\t\t\t\tgl_FragColor = texel * Strength;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\t\t\t`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr std::string_view classText{classSource};
constexpr auto disposeSource = classText.substr(2083, 200);
constexpr auto setSizeSource = classText.substr(2433, 386);
constexpr auto setPixelSizeSource = classText.substr(2932, 125);
constexpr auto renderSource = classText.substr(3571, 1058);
constexpr auto createPixelatedMaterialSource = classText.substr(4651, 3202);

JSValue createPixelatedMaterial(const JSValue&, const Args&, const Args& captures) {
    const auto uniforms = JSValue::object();
    const auto addUniform = [&](const char* name, const JSValue& value) {
        const auto uniform = JSValue::object();
        own(uniform, "value", value);
        own(uniforms, name, uniform);
    };
    addUniform("tDiffuse", nullptr);
    addUniform("tDepth", nullptr);
    addUniform("tNormal", nullptr);
    addUniform("resolution", captures[1].construct());
    addUniform("normalEdgeStrength", 0);
    addUniform("depthEdgeStrength", 0);

    const auto options = JSValue::object();
    own(options, "uniforms", uniforms);
    own(options, "vertexShader", vertexShader);
    own(options, "fragmentShader", fragmentShader);
    return captures[0].construct({options});
}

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

JSValue nativeRenderPixelatedPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RenderPixelatedPass");

    const auto parent = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeVector2Constructor(), nativeMeshNormalMaterialConstructor(),
         nativeWebGLRenderTargetConstructor(), nativeDepthTextureConstructor(),
         nativeFullScreenQuadConstructor()}, "RenderPixelatedPass", 3);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "setPixelSize", 1, setPixelSize, setPixelSizeSource);
    method(prototype, "render", 2, render, renderSource);
    method(prototype, "_createPixelatedMaterial", 0, createPixelatedMaterial, createPixelatedMaterialSource,
           {nativeShaderMaterialConstructor(), nativeVector4Constructor()});

    auto module = JSValue::object();
    own(module, "RenderPixelatedPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeRenderPixelatedPassBinding(const std::string& name) {
    return nativeRenderPixelatedPassModule().get(name);
}

JSValue nativeRenderPixelatedPassConstructor() {
    return nativeRenderPixelatedPassBinding("RenderPixelatedPass");
}
