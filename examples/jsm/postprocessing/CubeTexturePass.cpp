// Pinned examples/jsm/postprocessing/CubeTexturePass.js SHA-256: dc9a1c29017c0676329065bc7a98e202e4bf0249deea50049e890f2742b500f4
#include "postprocessing/CubeTexturePass.h"

#include "cameras/PerspectiveCamera.h"
#include "constants.h"
#include "geometries/BoxGeometry.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "objects/Mesh.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/ShaderLib.h"
#include "renderers/shaders/UniformsUtils.h"
#include "scenes/Scene.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

JSValue environmentMap(const JSValue& material, const Args&, const Args&) {
    return material.get("uniforms").get("tCube").get("value");
}
constexpr auto environmentMapSource =
    "function () {\r\n"
    "\r\n"
    "\t\t\t\treturn this.uniforms.tCube.value;\r\n"
    "\r\n"
    "\t\t\t}";

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto opacity = arg(args, 2);
    pass.set("camera", arg(args, 0));
    pass.set("tCube", arg(args, 1));
    pass.set("opacity", opacity.isUndefined() ? JSValue(1) : opacity);
    pass.set("needsSwap", false);

    const auto shader = captures[1].get("cube");
    const auto geometry = captures[2].construct({10, 10, 10});
    const auto& uniformsUtils = captures[3];
    const auto options = JSValue::object();
    own(options, "uniforms", uniformsUtils.get("clone").call(uniformsUtils, {shader.get("uniforms")}));
    own(options, "vertexShader", shader.get("vertexShader"));
    own(options, "fragmentShader", shader.get("fragmentShader"));
    own(options, "depthTest", false);
    own(options, "depthWrite", false);
    own(options, "side", BackSide);
    const auto material = captures[4].construct({options});
    pass.set("_cubeMesh", captures[5].construct({geometry, material}));

    const auto object = nativeGlobalBinding("Object");
    const auto defineProperty = object.get("defineProperty");
    const auto cubeMaterial = pass.get("_cubeMesh").get("material");
    const auto descriptor = JSValue::object();
    auto getter = JSValue::constructor(environmentMap, {}, "get", 0, JSValue::ConstructorKind::Callable);
    getter.setFunctionSourceText(environmentMapSource);
    own(descriptor, "get", getter);
    defineProperty.call(object, {cubeMaterial, "envMap", descriptor});

    pass.set("_cubeScene", captures[6].construct());
    pass.set("_cubeCamera", captures[7].construct());
    const auto scene = pass.get("_cubeScene");
    scene.get("add").call(scene, {pass.get("_cubeMesh")});
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);

    const auto oldAutoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);

    const auto projection = pass.get("_cubeCamera").get("projectionMatrix");
    projection.get("copy").call(projection, {pass.get("camera").get("projectionMatrix")});
    const auto quaternion = pass.get("_cubeCamera").get("quaternion");
    quaternion.get("setFromRotationMatrix").call(quaternion, {pass.get("camera").get("matrixWorld")});

    auto material = [&] { return pass.get("_cubeMesh").get("material"); };
    material().get("uniforms").get("tCube").set("value", pass.get("tCube"));
    auto tFlip = material().get("uniforms").get("tFlip");
    const bool flip = pass.get("tCube").get("isCubeTexture").toBoolean() &&
        pass.get("tCube").get("isRenderTargetTexture").strictEquals(false);
    tFlip.set("value", flip ? -1 : 1);
    material().get("uniforms").get("opacity").set("value", pass.get("opacity"));
    material().set("transparent", pass.get("opacity").toNumber() < 1.0);

    const auto setRenderTarget = renderer.get("setRenderTarget");
    setRenderTarget.call(renderer, {pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : readBuffer});
    if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
    const auto draw = renderer.get("render");
    const auto scene = pass.get("_cubeScene");
    draw.call(renderer, {scene, pass.get("_cubeCamera")});
    renderer.set("autoClear", oldAutoClear);
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    const auto geometry = pass.get("_cubeMesh").get("geometry");
    geometry.get("dispose").call(geometry);
    const auto material = pass.get("_cubeMesh").get("material");
    material.get("dispose").call(material);
    return {};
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
    "class CubeTexturePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new cube texture pass.\r\n"
    "\t *\r\n"
    "\t * @param {PerspectiveCamera} camera - The camera.\r\n"
    "\t * @param {CubeTexture} tCube - The cube texture to render.\r\n"
    "\t * @param {number} [opacity=1] - The opacity.\r\n"
    "\t */\r\n"
    "\tconstructor( camera, tCube, opacity = 1 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The camera.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {PerspectiveCamera}\r\n"
    "\t\t */\r\n"
    "\t\tthis.camera = camera;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The cube texture to render.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {CubeTexture}\r\n"
    "\t\t */\r\n"
    "\t\tthis.tCube = tCube;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The opacity.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.opacity = opacity;\r\n"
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
    "\t\tconst cubeShader = ShaderLib[ 'cube' ];\r\n"
    "\r\n"
    "\t\tthis._cubeMesh = new Mesh(\r\n"
    "\t\t\tnew BoxGeometry( 10, 10, 10 ),\r\n"
    "\t\t\tnew ShaderMaterial( {\r\n"
    "\t\t\t\tuniforms: UniformsUtils.clone( cubeShader.uniforms ),\r\n"
    "\t\t\t\tvertexShader: cubeShader.vertexShader,\r\n"
    "\t\t\t\tfragmentShader: cubeShader.fragmentShader,\r\n"
    "\t\t\t\tdepthTest: false,\r\n"
    "\t\t\t\tdepthWrite: false,\r\n"
    "\t\t\t\tside: BackSide\r\n"
    "\t\t\t} )\r\n"
    "\t\t);\r\n"
    "\r\n"
    "\t\tObject.defineProperty( this._cubeMesh.material, 'envMap', {\r\n"
    "\r\n"
    "\t\t\tget: function () {\r\n"
    "\r\n"
    "\t\t\t\treturn this.uniforms.tCube.value;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._cubeScene = new Scene();\r\n"
    "\t\tthis._cubeCamera = new PerspectiveCamera();\r\n"
    "\t\tthis._cubeScene.add( this._cubeMesh );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the cube texture pass.\r\n"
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
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tthis._cubeCamera.projectionMatrix.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis._cubeCamera.quaternion.setFromRotationMatrix( this.camera.matrixWorld );\r\n"
    "\r\n"
    "\t\tthis._cubeMesh.material.uniforms.tCube.value = this.tCube;\r\n"
    "\t\tthis._cubeMesh.material.uniforms.tFlip.value = ( this.tCube.isCubeTexture && this.tCube.isRenderTargetTexture === false ) ? - 1 : 1;\r\n"
    "\t\tthis._cubeMesh.material.uniforms.opacity.value = this.opacity;\r\n"
    "\t\tthis._cubeMesh.material.transparent = ( this.opacity < 1.0 );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\trenderer.render( this._cubeScene, this._cubeCamera );\r\n"
    "\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis._cubeMesh.geometry.dispose();\r\n"
    "\t\tthis._cubeMesh.material.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive*/ ) {\r\n"
    "\r\n"
    "\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tthis._cubeCamera.projectionMatrix.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis._cubeCamera.quaternion.setFromRotationMatrix( this.camera.matrixWorld );\r\n"
    "\r\n"
    "\t\tthis._cubeMesh.material.uniforms.tCube.value = this.tCube;\r\n"
    "\t\tthis._cubeMesh.material.uniforms.tFlip.value = ( this.tCube.isCubeTexture && this.tCube.isRenderTargetTexture === false ) ? - 1 : 1;\r\n"
    "\t\tthis._cubeMesh.material.uniforms.opacity.value = this.opacity;\r\n"
    "\t\tthis._cubeMesh.material.transparent = ( this.opacity < 1.0 );\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( this.renderToScreen ? null : readBuffer );\r\n"
    "\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\trenderer.render( this._cubeScene, this._cubeCamera );\r\n"
    "\r\n"
    "\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis._cubeMesh.geometry.dispose();\r\n"
    "\t\tthis._cubeMesh.material.dispose();\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeCubeTexturePassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "CubeTexturePass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        construct, {home, nativeShaderLib(), nativeBoxGeometryConstructor(), nativeUniformsUtils(),
                    nativeShaderMaterialConstructor(), nativeMeshConstructor(), nativeSceneConstructor(),
                    nativePerspectiveCameraConstructor()},
        "CubeTexturePass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    module.set("CubeTexturePass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeCubeTexturePassBinding(const std::string& name) {
    return nativeCubeTexturePassModule().get(name);
}

JSValue nativeCubeTexturePassConstructor() {
    return nativeCubeTexturePassBinding("CubeTexturePass");
}
