// Pinned examples/jsm/postprocessing/TAARenderPass.js SHA-256: 3e1b392653f2ca220851a91dad43ac7cd2c0c3bf36e3cc8591651d291acccd65
#include "postprocessing/TAARenderPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "postprocessing/SSAARenderPass.h"
#include "renderers/WebGLRenderTarget.h"

#include <array>
#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::own;

constexpr std::array<std::array<int, 2>, 32> jitterOffsets{{
    {-4, -7}, {-7, -5}, {-3, -5}, {-5, -4},
    {-1, -4}, {-2, -2}, {-6, -1}, {-4, 0},
    {-7, 1}, {-1, 2}, {-6, 3}, {-3, 3},
    {-7, 6}, {-3, 6}, {-5, 7}, {-1, 7},
    {5, -7}, {1, -6}, {6, -5}, {4, -4},
    {2, -3}, {7, -2}, {1, -1}, {4, -1},
    {2, 1}, {6, 2}, {0, 4}, {4, 4},
    {2, 5}, {7, 5}, {5, 6}, {3, 7},
}};

JSValue makeJitterOffsets() {
    auto offsets = JSValue::array();
    for (std::size_t index = 0; index < jitterOffsets.size(); ++index) {
        auto entry = JSValue::array();
        entry.set(JSValue(0), jitterOffsets[index][0]);
        entry.set(JSValue(1), jitterOffsets[index][1]);
        offsets.set(JSValue(index), entry);
    }
    return offsets;
}

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

JSValue base(const JSValue& home) {
    return home.getInternalSlot("constructor").getPrototype();
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    auto pass = base(captures[0]).construct({arg(args, 0), arg(args, 1), arg(args, 2), arg(args, 3)}, newTarget);
    pass.set("sampleLevel", 0);
    pass.set("accumulate", false);
    pass.set("accumulateIndex", -1);
    pass.set("_sampleRenderTarget", nullptr);
    pass.set("_holdRenderTarget", nullptr);
    return pass;
}

void initRenderTarget(const JSValue& targetConstructor, JSValue pass, const JSValue& readBuffer,
                      const char* property, const char* name, bool depthBuffer) {
    const auto width = readBuffer.get("width");
    const auto height = readBuffer.get("height");
    auto options = JSValue::object();
    own(options, "type", HalfFloatType);
    if (!depthBuffer) own(options, "depthBuffer", false);
    pass.set(property, targetConstructor.construct({width, height, options}));
    pass.get(property).get("texture").set("name", name);
}

void setCopyUniform(const JSValue& pass, const char* name, const JSValue& value) {
    pass.get("_copyUniforms").get(name).set("value", value);
}

JSValue render(const JSValue& self, const Args& args, const Args& captures) {
    auto pass = self;
    auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);
    const auto deltaTime = arg(args, 3);
    const auto home = captures[0];

    if (pass.get("accumulate").strictEquals(false)) {
        home.getPrototype().get("render", pass).call(pass, {renderer, writeBuffer, readBuffer, deltaTime});
        pass.set("accumulateIndex", -1);
        return {};
    }

    if (pass.get("_sampleRenderTarget").isNull()) {
        initRenderTarget(captures[1], pass, readBuffer, "_sampleRenderTarget", "TAARenderPass.sample", true);
    }
    if (pass.get("_holdRenderTarget").isNull()) {
        initRenderTarget(captures[1], pass, readBuffer, "_holdRenderTarget", "TAARenderPass.hold", false);
    }
    if (pass.get("accumulateIndex").strictEquals(-1)) {
        home.getPrototype().get("render", pass).call(pass,
            {renderer, pass.get("_holdRenderTarget"), readBuffer, deltaTime});
        pass.set("accumulateIndex", 0);
    }

    const auto autoClear = renderer.get("autoClear");
    renderer.set("autoClear", false);
    call(renderer, "getClearColor", {pass.get("_oldClearColor")});
    const auto oldClearAlpha = call(renderer, "getClearAlpha");

    const auto sampleCount = captures[2].get("length");
    const auto sampleWeight = 1.0 / sampleCount.toNumber();
    if (JSOperators::greaterEqual(pass.get("accumulateIndex"), 0) &&
        JSOperators::less(pass.get("accumulateIndex"), sampleCount)) {
        setCopyUniform(pass, "opacity", sampleWeight);
        setCopyUniform(pass, "tDiffuse", writeBuffer.get("texture"));

        const auto math = nativeGlobalBinding("Math");
        const auto numSamplesPerFrame = call(math, "pow", {2, pass.get("sampleLevel")});
        for (double i = 0; JSOperators::less(i, numSamplesPerFrame); ++i) {
            const auto jitterOffset = captures[2].get(pass.get("accumulateIndex"));
            const auto camera = pass.get("camera");
            if (camera.get("setViewOffset").toBoolean()) {
                const auto cameraForCall = pass.get("camera");
                const auto setViewOffset = cameraForCall.get("setViewOffset");
                const auto fullWidth = readBuffer.get("width");
                const auto fullHeight = readBuffer.get("height");
                const auto x = jitterOffset.get(JSValue(0)).toNumber() * 0.0625;
                const auto y = jitterOffset.get(JSValue(1)).toNumber() * 0.0625;
                setViewOffset.call(cameraForCall,
                    {fullWidth, fullHeight, x, y, readBuffer.get("width"), readBuffer.get("height")});
            }

            call(renderer, "setRenderTarget", {writeBuffer});
            call(renderer, "setClearColor", {pass.get("clearColor"), pass.get("clearAlpha")});
            call(renderer, "clear");
            call(renderer, "render", {pass.get("scene"), pass.get("camera")});
            call(renderer, "setRenderTarget", {pass.get("_sampleRenderTarget")});
            if (pass.get("accumulateIndex").strictEquals(0)) {
                call(renderer, "setClearColor", {0, 0.0});
                call(renderer, "clear");
            }

            call(pass.get("_fsQuad"), "render", {renderer});
            pass.set("accumulateIndex", pass.get("accumulateIndex").toNumber() + 1.0);
            if (JSOperators::greaterEqual(pass.get("accumulateIndex"), sampleCount)) break;
        }
        if (pass.get("camera").get("clearViewOffset").toBoolean()) call(pass.get("camera"), "clearViewOffset");
    }

    call(renderer, "setClearColor", {pass.get("clearColor"), pass.get("clearAlpha")});
    const auto accumulationWeight = pass.get("accumulateIndex").toNumber() * sampleWeight;
    if (accumulationWeight > 0) {
        setCopyUniform(pass, "opacity", 1.0);
        setCopyUniform(pass, "tDiffuse", pass.get("_sampleRenderTarget").get("texture"));
        call(renderer, "setRenderTarget", {writeBuffer});
        call(renderer, "clear");
        call(pass.get("_fsQuad"), "render", {renderer});
    }

    if (accumulationWeight < 1.0) {
        setCopyUniform(pass, "opacity", 1.0 - accumulationWeight);
        setCopyUniform(pass, "tDiffuse", pass.get("_holdRenderTarget").get("texture"));
        call(renderer, "setRenderTarget", {writeBuffer});
        call(pass.get("_fsQuad"), "render", {renderer});
    }

    renderer.set("autoClear", autoClear);
    call(renderer, "setClearColor", {pass.get("_oldClearColor"), oldClearAlpha});
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args& captures) {
    captures[0].getPrototype().get("dispose", pass).call(pass);
    if (pass.get("_holdRenderTarget").toBoolean()) call(pass.get("_holdRenderTarget"), "dispose");
    return {};
}

constexpr char classSource[] =
    "class TAARenderPass extends SSAARenderPass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new TAA render pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to render.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {?(number|Color|string)} [clearColor=0x000000] - The clear color of the render pass.\r\n"
    "\t * @param {?number} [clearAlpha=0] - The clear alpha of the render pass.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\tsuper( scene, camera, clearColor, clearAlpha );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten and set to 0 by default.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.sampleLevel = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Whether to accumulate frames or not. This enables\r\n"
    "\t\t * the TAA.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.accumulate = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The accumulation index.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default -1\r\n"
    "\t\t */\r\n"
    "\t\tthis.accumulateIndex = - 1;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._sampleRenderTarget = null;\r\n"
    "\t\tthis._holdRenderTarget = null;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the TAA render pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer, deltaTime/*, maskActive*/ ) {\r\n"
    "\r\n"
    "\t\tif ( this.accumulate === false ) {\r\n"
    "\r\n"
    "\t\t\tsuper.render( renderer, writeBuffer, readBuffer, deltaTime );\r\n"
    "\r\n"
    "\t\t\tthis.accumulateIndex = - 1;\r\n"
    "\t\t\treturn;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst jitterOffsets = _JitterVectors[ 5 ];\r\n"
    "\r\n"
    "\t\tif ( this._sampleRenderTarget === null ) {\r\n"
    "\r\n"
    "\t\t\tthis._sampleRenderTarget = new WebGLRenderTarget( readBuffer.width, readBuffer.height, { type: HalfFloatType } );\r\n"
    "\t\t\tthis._sampleRenderTarget.texture.name = 'TAARenderPass.sample';\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this._holdRenderTarget === null ) {\r\n"
    "\r\n"
    "\t\t\tthis._holdRenderTarget = new WebGLRenderTarget( readBuffer.width, readBuffer.height, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\t\tthis._holdRenderTarget.texture.name = 'TAARenderPass.hold';\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this.accumulateIndex === - 1 ) {\r\n"
    "\r\n"
    "\t\t\tsuper.render( renderer, this._holdRenderTarget, readBuffer, deltaTime );\r\n"
    "\r\n"
    "\t\t\tthis.accumulateIndex = 0;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst autoClear = renderer.autoClear;\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\tconst oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\r\n"
    "\t\tconst sampleWeight = 1.0 / ( jitterOffsets.length );\r\n"
    "\r\n"
    "\t\tif ( this.accumulateIndex >= 0 && this.accumulateIndex < jitterOffsets.length ) {\r\n"
    "\r\n"
    "\t\t\tthis._copyUniforms[ 'opacity' ].value = sampleWeight;\r\n"
    "\t\t\tthis._copyUniforms[ 'tDiffuse' ].value = writeBuffer.texture;\r\n"
    "\r\n"
    "\t\t\t// render the scene multiple times, each slightly jitter offset from the last and accumulate the results.\r\n"
    "\t\t\tconst numSamplesPerFrame = Math.pow( 2, this.sampleLevel );\r\n"
    "\t\t\tfor ( let i = 0; i < numSamplesPerFrame; i ++ ) {\r\n"
    "\r\n"
    "\t\t\t\tconst j = this.accumulateIndex;\r\n"
    "\t\t\t\tconst jitterOffset = jitterOffsets[ j ];\r\n"
    "\r\n"
    "\t\t\t\tif ( this.camera.setViewOffset ) {\r\n"
    "\r\n"
    "\t\t\t\t\tthis.camera.setViewOffset( readBuffer.width, readBuffer.height,\r\n"
    "\t\t\t\t\t\tjitterOffset[ 0 ] * 0.0625, jitterOffset[ 1 ] * 0.0625, // 0.0625 = 1 / 16\r\n"
    "\t\t\t\t\t\treadBuffer.width, readBuffer.height );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\t\trenderer.setClearColor( this.clearColor, this.clearAlpha );\r\n"
    "\t\t\t\trenderer.clear();\r\n"
    "\t\t\t\trenderer.render( this.scene, this.camera );\r\n"
    "\r\n"
    "\t\t\t\trenderer.setRenderTarget( this._sampleRenderTarget );\r\n"
    "\t\t\t\tif ( this.accumulateIndex === 0 ) {\r\n"
    "\r\n"
    "\t\t\t\t\trenderer.setClearColor( 0x000000, 0.0 );\r\n"
    "\t\t\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t\tthis.accumulateIndex ++;\r\n"
    "\r\n"
    "\t\t\t\tif ( this.accumulateIndex >= jitterOffsets.length ) break;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tif ( this.camera.clearViewOffset ) this.camera.clearViewOffset();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.setClearColor( this.clearColor, this.clearAlpha );\r\n"
    "\t\tconst accumulationWeight = this.accumulateIndex * sampleWeight;\r\n"
    "\r\n"
    "\t\tif ( accumulationWeight > 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._copyUniforms[ 'opacity' ].value = 1.0;\r\n"
    "\t\t\tthis._copyUniforms[ 'tDiffuse' ].value = this._sampleRenderTarget.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( accumulationWeight < 1.0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._copyUniforms[ 'opacity' ].value = 1.0 - accumulationWeight;\r\n"
    "\t\t\tthis._copyUniforms[ 'tDiffuse' ].value = this._holdRenderTarget.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( writeBuffer );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\trenderer.autoClear = autoClear;\r\n"
    "\t\trenderer.setClearColor( this._oldClearColor, oldClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tsuper.dispose();\r\n"
    "\r\n"
    "\t\tif ( this._holdRenderTarget ) this._holdRenderTarget.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr std::string_view classText{classSource};
constexpr auto renderSource = classText.substr(1499, 3343);
constexpr auto disposeSource = classText.substr(4995, 108);

void method(JSValue prototype, const char* name, unsigned arity, JSValue::NativeFunction callback,
            const Args& captures, std::string_view source) {
    auto function = JSValue::function(callback, captures, name, arity);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeTAARenderPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "TAARenderPass");

    const auto parent = nativeSSAARenderPassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {home}, "TAARenderPass", 4);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    method(prototype, "render", 4, render,
           {prototype, nativeWebGLRenderTargetConstructor(), makeJitterOffsets()}, renderSource);
    method(prototype, "dispose", 0, dispose, {prototype}, disposeSource);

    auto module = JSValue::object();
    own(module, "TAARenderPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeTAARenderPassBinding(const std::string& name) {
    return nativeTAARenderPassModule().get(name);
}

JSValue nativeTAARenderPassConstructor() {
    return nativeTAARenderPassBinding("TAARenderPass");
}
