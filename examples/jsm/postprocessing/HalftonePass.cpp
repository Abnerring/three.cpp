// Pinned examples/jsm/postprocessing/HalftonePass.js SHA-256: 52920fb26d25078a5bfcbc9cd9051d7240fe81abdcc23da73fd777d4fd965646
#include "postprocessing/HalftonePass.h"

#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/HalftoneShader.h"

#include <string_view>
#include <unordered_set>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

void applyParameters(const JSValue& pass, const JSValue& params) {
    if (params.isNull() || params.isUndefined()) return;
    const auto object = params.toObject();

    // for-in considers inherited string keys and can encounter deleted keys.
    std::unordered_set<std::string> seen;
    std::vector<std::string> candidates;
    for (auto level = object; !level.isNull(); level = level.getPrototype()) {
        for (const auto& key : level.ownPropertyNames()) {
            if (seen.contains(key)) continue;
            if (level.isProxy()) {
                seen.insert(key);
                candidates.push_back(key);
            } else if (const auto descriptor = level.getOwnPropertyDescriptor(key)) {
                seen.insert(key);
                if (descriptor->enumerable.value_or(false)) candidates.push_back(key);
            }
        }
    }

    for (const auto& key : candidates) {
        bool enumerated = false;
        for (auto level = object; !level.isNull(); level = level.getPrototype()) {
            const auto descriptor = level.getOwnPropertyDescriptor(key);
            if (!descriptor) continue;
            enumerated = !level.isProxy() || descriptor->enumerable.value_or(false);
            break;
        }
        if (!enumerated || !params.get("hasOwnProperty").call(params, {key}).toBoolean()) continue;
        const auto uniforms = pass.get("uniforms");
        if (uniforms.get("hasOwnProperty").call(uniforms, {key}).toBoolean()) {
            auto uniform = pass.get("uniforms").get(key);
            uniform.set("value", params.get(key));
        }
    }
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shader = captures[1];
    const auto& uniformsUtils = captures[2];
    const auto clone = uniformsUtils.get("clone");
    pass.set("uniforms", clone.call(uniformsUtils, {shader.get("uniforms")}));

    auto parameters = JSValue::object();
    own(parameters, "uniforms", pass.get("uniforms"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    pass.set("material", captures[3].construct({parameters}));

    applyParameters(pass, arg(args, 0));
    pass.set("_fsQuad", captures[4].construct({pass.get("material")}));
    return pass;
}

JSValue render(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    pass.get("material").get("uniforms").get("tDiffuse").set("value", readBuffer.get("texture"));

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

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    pass.get("uniforms").get("width").set("value", arg(args, 0));
    pass.get("uniforms").get("height").set("value", arg(args, 1));
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    const auto material = pass.get("material");
    material.get("dispose").call(material);
    const auto quad = pass.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

constexpr char classSource[] =
    "class HalftonePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new halftone pass.\r\n"
    "\t *\r\n"
    "\t * @param {Object} params - The halftone shader parameter.\r\n"
    "\t */\r\n"
    "\tconstructor( params ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t \tthis.uniforms = UniformsUtils.clone( HalftoneShader.uniforms );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {ShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t \tthis.material = new ShaderMaterial( {\r\n"
    "\t \t\tuniforms: this.uniforms,\r\n"
    "\t \t\tfragmentShader: HalftoneShader.fragmentShader,\r\n"
    "\t \t\tvertexShader: HalftoneShader.vertexShader\r\n"
    "\t \t} );\r\n"
    "\r\n"
    "\r\n"
    "\t\tfor ( const key in params ) {\r\n"
    "\r\n"
    "\t\t\tif ( params.hasOwnProperty( key ) && this.uniforms.hasOwnProperty( key ) ) {\r\n"
    "\r\n"
    "\t\t\t\tthis.uniforms[ key ].value = params[ key ];\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the halftone pass.\r\n"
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
    " \t\tthis.material.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\r\n"
    " \t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    " \t\t\trenderer.setRenderTarget( null );\r\n"
    " \t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    " \t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    " \t\t\tif ( this.clear ) renderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    " \t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the size of the pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} width - The width to set.\r\n"
    "\t * @param {number} height - The height to set.\r\n"
    "\t */\r\n"
    " \tsetSize( width, height ) {\r\n"
    "\r\n"
    " \t\tthis.uniforms.width.value = width;\r\n"
    " \t\tthis.uniforms.height.value = height;\r\n"
    "\r\n"
    " \t}\r\n"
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

constexpr std::string_view classText{classSource};
constexpr auto renderSource = classText.substr(1361, 411);
constexpr auto setSizeSource = classText.substr(1923, 115);
constexpr auto disposeSource = classText.substr(2191, 76);

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, std::string_view source) {
    auto function = JSValue::function(callback, {}, name, arity);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeHalftonePassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "HalftonePass");

    const auto parent = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, HalftoneShader::nativeHalftoneShader().get("HalftoneShader"), nativeUniformsUtils(),
         nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()}, "HalftonePass", 1);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    method(prototype, "render", 3, render, renderSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "dispose", 0, dispose, disposeSource);

    auto module = JSValue::object();
    own(module, "HalftonePass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeHalftonePassBinding(const std::string& name) {
    return nativeHalftonePassModule().get(name);
}

JSValue nativeHalftonePassConstructor() {
    return nativeHalftonePassBinding("HalftonePass");
}
