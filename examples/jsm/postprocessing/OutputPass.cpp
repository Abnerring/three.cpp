// Pinned examples/jsm/postprocessing/OutputPass.js SHA-256: 400eeb5dbc0afb2bcc5b91fcd1c6a5460006d50009c6a04b079101c1b9f48be2
#include "postprocessing/OutputPass.h"

#include "constants.h"
#include "materials/RawShaderMaterial.h"
#include "math/ColorManagement.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/OutputShader.h"

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

void own(JSValue& object, const char* name, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(name, descriptor);
}

JSValue construct(const JSValue& newTarget, const Args&, const Args& captures) {
    const auto parent = captures[0].getInternalSlot("constructor").getPrototype();
    auto self = parent.construct({}, newTarget);
    self.set("isOutputPass", true);

    const auto& uniformsUtils = captures[1];
    const auto& shader = captures[2];
    const auto clone = uniformsUtils.get("clone");
    self.set("uniforms", clone.call(uniformsUtils, {shader.get("uniforms")}));

    auto parameters = JSValue::object();
    own(parameters, "name", shader.get("name"));
    own(parameters, "uniforms", self.get("uniforms"));
    own(parameters, "vertexShader", shader.get("vertexShader"));
    own(parameters, "fragmentShader", shader.get("fragmentShader"));
    self.set("material", captures[3].construct({parameters}));

    self.set("_fsQuad", captures[4].construct({self.get("material")}));
    self.set("_outputColorSpace", nullptr);
    self.set("_toneMapping", nullptr);
    return self;
}

constexpr std::pair<int, const char*> toneMappingDefines[] = {
    {LinearToneMapping, "LINEAR_TONE_MAPPING"},
    {ReinhardToneMapping, "REINHARD_TONE_MAPPING"},
    {CineonToneMapping, "CINEON_TONE_MAPPING"},
    {ACESFilmicToneMapping, "ACES_FILMIC_TONE_MAPPING"},
    {AgXToneMapping, "AGX_TONE_MAPPING"},
    {NeutralToneMapping, "NEUTRAL_TONE_MAPPING"},
    {CustomToneMapping, "CUSTOM_TONE_MAPPING"},
};

JSValue render(const JSValue& receiver, const Args& args, const Args& captures) {
    auto self = receiver;
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);

    self.get("uniforms").get("tDiffuse").set("value", readBuffer.get("texture"));
    self.get("uniforms").get("toneMappingExposure").set("value", renderer.get("toneMappingExposure"));

    if (!self.get("_outputColorSpace").strictEquals(renderer.get("outputColorSpace")) ||
        !self.get("_toneMapping").strictEquals(renderer.get("toneMapping"))) {
        self.set("_outputColorSpace", renderer.get("outputColorSpace"));
        self.set("_toneMapping", renderer.get("toneMapping"));

        self.get("material").set("defines", JSValue::object());

        const auto& colorManagement = captures[0];
        const auto getTransfer = colorManagement.get("getTransfer");
        if (getTransfer.call(colorManagement, {self.get("_outputColorSpace")}).strictEquals(SRGBTransfer))
            self.get("material").get("defines").set("SRGB_TRANSFER", "");

        for (const auto& [mode, define] : toneMappingDefines) {
            if (self.get("_toneMapping").strictEquals(mode)) {
                self.get("material").get("defines").set(define, "");
                break;
            }
        }

        self.get("material").set("needsUpdate", true);
    }

    if (self.get("renderToScreen").strictEquals(true)) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {writeBuffer});
        if (self.get("clear").toBoolean()) {
            const auto clear = renderer.get("clear");
            clear.call(renderer, {renderer.get("autoClearColor"), renderer.get("autoClearDepth"),
                                  renderer.get("autoClearStencil")});
        }
    }

    const auto quad = self.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    const auto material = self.get("material");
    material.get("dispose").call(material);
    const auto quad = self.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

constexpr char classSource[] =
    "class OutputPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new output pass.\r\n"
    "\t */\r\n"
    "\tconstructor() {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This flag indicates that this is an output pass.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @readonly\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.isOutputPass = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass uniforms.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.uniforms = UniformsUtils.clone( OutputShader.uniforms );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pass material.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {RawShaderMaterial}\r\n"
    "\t\t */\r\n"
    "\t\tthis.material = new RawShaderMaterial( {\r\n"
    "\t\t\tname: OutputShader.name,\r\n"
    "\t\t\tuniforms: this.uniforms,\r\n"
    "\t\t\tvertexShader: OutputShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: OutputShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this.material );\r\n"
    "\r\n"
    "\t\tthis._outputColorSpace = null;\r\n"
    "\t\tthis._toneMapping = null;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the output pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'toneMappingExposure' ].value = renderer.toneMappingExposure;\r\n"
    "\r\n"
    "\t\t// rebuild defines if required\r\n"
    "\r\n"
    "\t\tif ( this._outputColorSpace !== renderer.outputColorSpace || this._toneMapping !== renderer.toneMapping ) {\r\n"
    "\r\n"
    "\t\t\tthis._outputColorSpace = renderer.outputColorSpace;\r\n"
    "\t\t\tthis._toneMapping = renderer.toneMapping;\r\n"
    "\r\n"
    "\t\t\tthis.material.defines = {};\r\n"
    "\r\n"
    "\t\t\tif ( ColorManagement.getTransfer( this._outputColorSpace ) === SRGBTransfer ) this.material.defines.SRGB_TRANSFER = '';\r\n"
    "\r\n"
    "\t\t\tif ( this._toneMapping === LinearToneMapping ) this.material.defines.LINEAR_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === ReinhardToneMapping ) this.material.defines.REINHARD_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === CineonToneMapping ) this.material.defines.CINEON_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === ACESFilmicToneMapping ) this.material.defines.ACES_FILMIC_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === AgXToneMapping ) this.material.defines.AGX_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === NeutralToneMapping ) this.material.defines.NEUTRAL_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === CustomToneMapping ) this.material.defines.CUSTOM_TONE_MAPPING = '';\r\n"
    "\r\n"
    "\t\t\tthis.material.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen === true ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tif ( this.clear ) renderer.clear( renderer.autoClearColor, renderer.autoClearDepth, renderer.autoClearStencil );\r\n"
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
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char renderSource[] =
    "render( renderer, writeBuffer, readBuffer/*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\tthis.uniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\tthis.uniforms[ 'toneMappingExposure' ].value = renderer.toneMappingExposure;\r\n"
    "\r\n"
    "\t\t// rebuild defines if required\r\n"
    "\r\n"
    "\t\tif ( this._outputColorSpace !== renderer.outputColorSpace || this._toneMapping !== renderer.toneMapping ) {\r\n"
    "\r\n"
    "\t\t\tthis._outputColorSpace = renderer.outputColorSpace;\r\n"
    "\t\t\tthis._toneMapping = renderer.toneMapping;\r\n"
    "\r\n"
    "\t\t\tthis.material.defines = {};\r\n"
    "\r\n"
    "\t\t\tif ( ColorManagement.getTransfer( this._outputColorSpace ) === SRGBTransfer ) this.material.defines.SRGB_TRANSFER = '';\r\n"
    "\r\n"
    "\t\t\tif ( this._toneMapping === LinearToneMapping ) this.material.defines.LINEAR_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === ReinhardToneMapping ) this.material.defines.REINHARD_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === CineonToneMapping ) this.material.defines.CINEON_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === ACESFilmicToneMapping ) this.material.defines.ACES_FILMIC_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === AgXToneMapping ) this.material.defines.AGX_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === NeutralToneMapping ) this.material.defines.NEUTRAL_TONE_MAPPING = '';\r\n"
    "\t\t\telse if ( this._toneMapping === CustomToneMapping ) this.material.defines.CUSTOM_TONE_MAPPING = '';\r\n"
    "\r\n"
    "\t\t\tthis.material.needsUpdate = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen === true ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tif ( this.clear ) renderer.clear( renderer.autoClearColor, renderer.autoClearDepth, renderer.autoClearStencil );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr char disposeSource[] =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.material.dispose();\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

void method(JSValue& prototype, const char* name, JSValue::NativeFunction body,
            std::uint32_t arity, const char* source, const Args& captures = {}) {
    auto function = JSValue::function(body, captures, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeOutputPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "OutputPass");

    const auto parent = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeUniformsUtils(), OutputShader::nativeOutputShader().get("OutputShader"),
         nativeRawShaderMaterialConstructor(), nativeFullScreenQuadConstructor()}, "OutputPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    method(prototype, "render", render, 3, renderSource, {nativeColorManagement()});
    method(prototype, "dispose", dispose, 0, disposeSource);

    auto module = JSValue::object();
    own(module, "OutputPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeOutputPassBinding(const std::string& name) {
    return nativeOutputPassModule().get(name);
}

JSValue nativeOutputPassConstructor() {
    return nativeOutputPassBinding("OutputPass");
}
