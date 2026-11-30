// Pinned examples/jsm/postprocessing/SSAARenderPass.js SHA-256: 4db1b3c036b641a8a3298c41f918e7a73d7dd2c38761534a00d469e8b338babd
#include "postprocessing/SSAARenderPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"

#include <array>
#include <initializer_list>
#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

JSValue jitterVectors() {
    const std::initializer_list<std::initializer_list<std::array<int, 2>>> levels{
        {{0, 0}},
        {{4, 4}, {-4, -4}},
        {{-2, -6}, {6, -2}, {-6, 2}, {2, 6}},
        {{1, -3}, {-1, 3}, {5, 1}, {-3, -5}, {-5, 5}, {-7, -1}, {3, 7}, {7, -7}},
        {{1, 1}, {-1, -3}, {-3, 2}, {4, -1}, {-5, -2}, {2, 5}, {5, 3}, {3, -5},
         {-2, 6}, {0, -7}, {-4, -6}, {-6, 4}, {-8, 0}, {7, -4}, {6, 7}, {-7, -8}},
        {{-4, -7}, {-7, -5}, {-3, -5}, {-5, -4}, {-1, -4}, {-2, -2}, {-6, -1}, {-4, 0},
         {-7, 1}, {-1, 2}, {-6, 3}, {-3, 3}, {-7, 6}, {-3, 6}, {-5, 7}, {-1, 7},
         {5, -7}, {1, -6}, {6, -5}, {4, -4}, {2, -3}, {7, -2}, {1, -1}, {4, -1},
         {2, 1}, {6, 2}, {0, 4}, {4, 4}, {2, 5}, {7, 5}, {5, 6}, {3, 7}},
    };
    auto result = JSValue::array();
    std::size_t level = 0;
    for (const auto& offsets : levels) {
        auto pattern = JSValue::array();
        std::size_t sample = 0;
        for (const auto& offset : offsets) {
            auto pair = JSValue::array();
            own(pair, JSValue(0), offset[0]);
            own(pair, JSValue(1), offset[1]);
            own(pattern, JSValue(sample++), pair);
        }
        own(result, JSValue(level++), pattern);
    }
    return result;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto clearColor = arg(args, 2);
    const auto clearAlpha = arg(args, 3);
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    pass.set("scene", arg(args, 0));
    pass.set("camera", arg(args, 1));
    pass.set("sampleLevel", 4);
    pass.set("unbiased", true);
    pass.set("stencilBuffer", false);
    pass.set("clearColor", clearColor.isUndefined() ? JSValue(0) : clearColor);
    pass.set("clearAlpha", clearAlpha.isUndefined() ? JSValue(0) : clearAlpha);

    pass.set("_sampleRenderTarget", nullptr);
    pass.set("_oldClearColor", captures[1].construct());
    const auto& copyShader = captures[2];
    const auto& uniformsUtils = captures[3];
    pass.set("_copyUniforms", uniformsUtils.get("clone").call(uniformsUtils, {copyShader.get("uniforms")}));
    const auto materialOptions = JSValue::object();
    own(materialOptions, "uniforms", pass.get("_copyUniforms"));
    own(materialOptions, "vertexShader", copyShader.get("vertexShader"));
    own(materialOptions, "fragmentShader", copyShader.get("fragmentShader"));
    own(materialOptions, "transparent", true);
    own(materialOptions, "depthTest", false);
    own(materialOptions, "depthWrite", false);
    own(materialOptions, "premultipliedAlpha", true);
    own(materialOptions, "blending", AdditiveBlending);
    pass.set("_copyMaterial", captures[4].construct({materialOptions}));
    pass.set("_fsQuad", captures[5].construct({pass.get("_copyMaterial")}));
    return pass;
}

JSValue render(const JSValue& self, const Args& args, const Args& captures) {
    auto pass = self;
    auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    if (!pass.get("_sampleRenderTarget").toBoolean()) {
        const auto width = readBuffer.get("width");
        const auto height = readBuffer.get("height");
        const auto options = JSValue::object();
        own(options, "type", HalfFloatType);
        own(options, "stencilBuffer", pass.get("stencilBuffer"));
        pass.set("_sampleRenderTarget", captures[0].construct({width, height, options}));
        pass.get("_sampleRenderTarget").get("texture").set("name", "SSAARenderPass.sample");
    }

    const auto math = nativeGlobalBinding("Math");
    const auto max = math.get("max");
    const auto min = math.get("min");
    const auto level = max.call(math, {0, min.call(math, {pass.get("sampleLevel"), 5})});
    const auto jitterOffsets = captures[1].get(level);
    const auto autoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);
    renderer.get("getClearColor").call(renderer, {pass.get("_oldClearColor")});
    const auto oldClearAlpha = renderer.get("getClearAlpha").call(renderer);
    const auto baseSampleWeight = 1.0 / jitterOffsets.get("length").toNumber();
    constexpr double roundingRange = 1.0 / 32;
    pass.get("_copyUniforms").get("tDiffuse").set("value", pass.get("_sampleRenderTarget").get("texture"));

    const auto viewOffset = JSValue::object();
    own(viewOffset, "fullWidth", readBuffer.get("width"));
    own(viewOffset, "fullHeight", readBuffer.get("height"));
    own(viewOffset, "offsetX", 0);
    own(viewOffset, "offsetY", 0);
    own(viewOffset, "width", readBuffer.get("width"));
    own(viewOffset, "height", readBuffer.get("height"));
    const auto object = nativeGlobalBinding("Object");
    const auto assign = object.get("assign");
    const auto originalViewOffset = assign.call(object, {JSValue::object(), pass.get("camera").get("view")});
    if (originalViewOffset.get("enabled").toBoolean()) {
        object.get("assign").call(object, {viewOffset, originalViewOffset});
    }

    for (std::size_t i = 0; static_cast<double>(i) < jitterOffsets.get("length").toNumber(); ++i) {
        const auto jitterOffset = jitterOffsets.get(JSValue(i));
        if (pass.get("camera").get("setViewOffset").toBoolean()) {
            const auto camera = pass.get("camera");
            camera.get("setViewOffset").call(camera, {
                viewOffset.get("fullWidth"), viewOffset.get("fullHeight"),
                binary("+", viewOffset.get("offsetX"), jitterOffset.get(JSValue(0)).toNumber() * 0.0625),
                binary("+", viewOffset.get("offsetY"), jitterOffset.get(JSValue(1)).toNumber() * 0.0625),
                viewOffset.get("width"), viewOffset.get("height")
            });
        }
        auto sampleWeight = baseSampleWeight;
        if (pass.get("unbiased").toBoolean()) {
            const auto centered = -0.5 + (static_cast<double>(i) + 0.5) / jitterOffsets.get("length").toNumber();
            sampleWeight += roundingRange * centered;
        }
        pass.get("_copyUniforms").get("opacity").set("value", sampleWeight);
        renderer.get("setClearColor").call(renderer, {pass.get("clearColor"), pass.get("clearAlpha")});
        renderer.get("setRenderTarget").call(renderer, {pass.get("_sampleRenderTarget")});
        renderer.get("clear").call(renderer);
        renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});
        renderer.get("setRenderTarget").call(renderer, {pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : writeBuffer});
        if (i == 0) {
            renderer.get("setClearColor").call(renderer, {0, 0.0});
            renderer.get("clear").call(renderer);
        }
        const auto quad = pass.get("_fsQuad");
        quad.get("render").call(quad, {renderer});
    }

    if (pass.get("camera").get("setViewOffset").toBoolean() && originalViewOffset.get("enabled").toBoolean()) {
        const auto camera = pass.get("camera");
        camera.get("setViewOffset").call(camera, {
            originalViewOffset.get("fullWidth"), originalViewOffset.get("fullHeight"),
            originalViewOffset.get("offsetX"), originalViewOffset.get("offsetY"),
            originalViewOffset.get("width"), originalViewOffset.get("height")
        });
    } else if (pass.get("camera").get("clearViewOffset").toBoolean()) {
        const auto camera = pass.get("camera");
        camera.get("clearViewOffset").call(camera);
    }
    renderer.set("autoClear", autoClear);
    renderer.get("setClearColor").call(renderer, {pass.get("_oldClearColor"), oldClearAlpha});
    return {};
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    if (pass.get("_sampleRenderTarget").toBoolean()) {
        const auto target = pass.get("_sampleRenderTarget");
        target.get("setSize").call(target, {arg(args, 0), arg(args, 1)});
    }
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    auto pass = self;
    if (pass.get("_sampleRenderTarget").toBoolean()) {
        const auto target = pass.get("_sampleRenderTarget");
        target.get("dispose").call(target);
        pass.set("_sampleRenderTarget", nullptr);
    }
    for (const auto* name : {"_copyMaterial", "_fsQuad"}) {
        const auto resource = pass.get(name);
        resource.get("dispose").call(resource);
    }
    return {};
}

constexpr char classSource[] =
    "class SSAARenderPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new SSAA render pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to render.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {?(number|Color|string)} [clearColor=0x000000] - The clear color of the render pass.\r\n"
    "\t * @param {?number} [clearAlpha=0] - The clear alpha of the render pass.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, clearColor = 0x000000, clearAlpha = 0 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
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
    "\t\t * The sample level. Specified as n, where the number of\r\n"
    "\t\t * samples is 2^n, so sampleLevel = 4, is 2^4 samples, 16.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 4\r\n"
    "\t\t */\r\n"
    "\t\tthis.sampleLevel = 4;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Whether the pass should be unbiased or not. This property has the most\r\n"
    "\t\t * visible effect when rendering to a RGBA8 buffer because it mitigates\r\n"
    "\t\t * rounding errors. By default RGBA16F is used.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.unbiased = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Whether to use a stencil buffer or not. This property can't\r\n"
    "\t\t * be changed after the first render.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.stencilBuffer = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The clear color of the render pass.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {?(number|Color|string)}\r\n"
    "\t\t * @default 0x000000\r\n"
    "\t\t */\r\n"
    "\t\tthis.clearColor = clearColor;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The clear alpha of the render pass.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {?number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.clearAlpha = clearAlpha;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._sampleRenderTarget = null;\r\n"
    "\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\r\n"
    "\t\tthis._copyUniforms = UniformsUtils.clone( CopyShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis._copyMaterial = new ShaderMaterial(\t{\r\n"
    "\t\t\tuniforms: this._copyUniforms,\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\ttransparent: true,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\tpremultipliedAlpha: true,\r\n"
    "\t\t\tblending: AdditiveBlending\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( this._copyMaterial );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tif ( this._sampleRenderTarget ) {\r\n"
    "\r\n"
    "\t\t\tthis._sampleRenderTarget.dispose();\r\n"
    "\t\t\tthis._sampleRenderTarget = null;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._copyMaterial.dispose();\r\n"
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
    "\t\tif ( this._sampleRenderTarget )\tthis._sampleRenderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the SSAA render pass.\r\n"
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
    "\t\tif ( ! this._sampleRenderTarget ) {\r\n"
    "\r\n"
    "\t\t\tthis._sampleRenderTarget = new WebGLRenderTarget( readBuffer.width, readBuffer.height, { type: HalfFloatType, stencilBuffer: this.stencilBuffer } );\r\n"
    "\t\t\tthis._sampleRenderTarget.texture.name = 'SSAARenderPass.sample';\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst jitterOffsets = _JitterVectors[ Math.max( 0, Math.min( this.sampleLevel, 5 ) ) ];\r\n"
    "\r\n"
    "\t\tconst autoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tconst oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\r\n"
    "\t\tconst baseSampleWeight = 1.0 / jitterOffsets.length;\r\n"
    "\t\tconst roundingRange = 1 / 32;\r\n"
    "\t\tthis._copyUniforms[ 'tDiffuse' ].value = this._sampleRenderTarget.texture;\r\n"
    "\r\n"
    "\t\tconst viewOffset = {\r\n"
    "\r\n"
    "\t\t\tfullWidth: readBuffer.width,\r\n"
    "\t\t\tfullHeight: readBuffer.height,\r\n"
    "\t\t\toffsetX: 0,\r\n"
    "\t\t\toffsetY: 0,\r\n"
    "\t\t\twidth: readBuffer.width,\r\n"
    "\t\t\theight: readBuffer.height\r\n"
    "\r\n"
    "\t\t};\r\n"
    "\r\n"
    "\t\tconst originalViewOffset = Object.assign( {}, this.camera.view );\r\n"
    "\r\n"
    "\t\tif ( originalViewOffset.enabled ) Object.assign( viewOffset, originalViewOffset );\r\n"
    "\r\n"
    "\t\t// render the scene multiple times, each slightly jitter offset from the last and accumulate the results.\r\n"
    "\t\tfor ( let i = 0; i < jitterOffsets.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst jitterOffset = jitterOffsets[ i ];\r\n"
    "\r\n"
    "\t\t\tif ( this.camera.setViewOffset ) {\r\n"
    "\r\n"
    "\t\t\t\tthis.camera.setViewOffset(\r\n"
    "\r\n"
    "\t\t\t\t\tviewOffset.fullWidth, viewOffset.fullHeight,\r\n"
    "\r\n"
    "\t\t\t\t\tviewOffset.offsetX + jitterOffset[ 0 ] * 0.0625, viewOffset.offsetY + jitterOffset[ 1 ] * 0.0625, // 0.0625 = 1 / 16\r\n"
    "\r\n"
    "\t\t\t\t\tviewOffset.width, viewOffset.height\r\n"
    "\r\n"
    "\t\t\t\t);\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tlet sampleWeight = baseSampleWeight;\r\n"
    "\r\n"
    "\t\t\tif ( this.unbiased ) {\r\n"
    "\r\n"
    "\t\t\t\t// the theory is that equal weights for each sample lead to an accumulation of rounding errors.\r\n"
    "\t\t\t\t// The following equation varies the sampleWeight per sample so that it is uniformly distributed\r\n"
    "\t\t\t\t// across a range of values whose rounding errors cancel each other out.\r\n"
    "\r\n"
    "\t\t\t\tconst uniformCenteredDistribution = ( - 0.5 + ( i + 0.5 ) / jitterOffsets.length );\r\n"
    "\t\t\t\tsampleWeight += roundingRange * uniformCenteredDistribution;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tthis._copyUniforms[ 'opacity' ].value = sampleWeight;\r\n"
    "\t\t\trenderer.setClearColor( this.clearColor, this.clearAlpha );\r\n"
    "\t\t\trenderer.setRenderTarget( this._sampleRenderTarget );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\trenderer.render( this.scene, this.camera );\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderToScreen ? null : writeBuffer );\r\n"
    "\r\n"
    "\t\t\tif ( i === 0 ) {\r\n"
    "\r\n"
    "\t\t\t\trenderer.setClearColor( 0x000000, 0.0 );\r\n"
    "\t\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this.camera.setViewOffset && originalViewOffset.enabled ) {\r\n"
    "\r\n"
    "\t\t\tthis.camera.setViewOffset(\r\n"
    "\r\n"
    "\t\t\t\toriginalViewOffset.fullWidth, originalViewOffset.fullHeight,\r\n"
    "\r\n"
    "\t\t\t\toriginalViewOffset.offsetX, originalViewOffset.offsetY,\r\n"
    "\r\n"
    "\t\t\t\toriginalViewOffset.width, originalViewOffset.height\r\n"
    "\r\n"
    "\t\t\t);\r\n"
    "\r\n"
    "\t\t} else if ( this.camera.clearViewOffset ) {\r\n"
    "\r\n"
    "\t\t\tthis.camera.clearViewOffset();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.autoClear = autoClear;\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, oldClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr std::string_view classText{classSource};
constexpr auto disposeSource = classText.substr(2313, 206);
constexpr auto setSizeSource = classText.substr(2669, 120);
constexpr auto renderSource = classText.substr(3304, 3165);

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

JSValue nativeSSAARenderPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SSAARenderPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeColorConstructor(), CopyShader::nativeCopyShader().get("CopyShader"),
         nativeUniformsUtils(), nativeShaderMaterialConstructor(), nativeFullScreenQuadConstructor()},
        "SSAARenderPass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "render", 3, render, renderSource, {nativeWebGLRenderTargetConstructor(), jitterVectors()});

    auto module = JSValue::object();
    own(module, "SSAARenderPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeSSAARenderPassBinding(const std::string& name) {
    return nativeSSAARenderPassModule().get(name);
}

JSValue nativeSSAARenderPassConstructor() {
    return nativeSSAARenderPassBinding("SSAARenderPass");
}
