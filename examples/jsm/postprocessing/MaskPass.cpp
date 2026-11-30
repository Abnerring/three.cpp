// Pinned examples/jsm/postprocessing/MaskPass.js SHA-256: 69320db4496d38bf39678641faed2380c3b7a5385f890e7ebf7f5931d7c962bb
#include "postprocessing/MaskPass.h"

#include "postprocessing/Pass.h"

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t i) {
    return i < args.size() ? args[i] : JSValue{};
}

JSValue constructMaskPass(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    pass.set("scene", arg(args, 0));
    pass.set("camera", arg(args, 1));
    pass.set("clear", true);
    pass.set("needsSwap", false);
    pass.set("inverse", false);
    return pass;
}

JSValue constructClearMaskPass(const JSValue& newTarget, const Args&, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    pass.set("needsSwap", false);
    return pass;
}

JSValue renderMask(const JSValue& pass, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto context = renderer.get("getContext").call(renderer);
    const auto state = renderer.get("state");

    const auto buffer = [&](const char* name) { return state.get("buffers").get(name); };
    const auto set = [&](const char* name, const char* method, const JSValue& value) {
        const auto target = buffer(name);
        target.get(method).call(target, {value});
    };
    const auto stencilOp = [&](const char* name) {
        const auto target = buffer("stencil");
        target.get("setOp").call(target, {context.get(name), context.get(name), context.get(name)});
    };
    const auto stencilFunc = [&](const char* name, const JSValue& reference) {
        const auto target = buffer("stencil");
        target.get("setFunc").call(target, {context.get(name), reference, 0xffffffffu});
    };

    set("color", "setMask", false);
    set("depth", "setMask", false);
    set("color", "setLocked", true);
    set("depth", "setLocked", true);

    const bool inverse = pass.get("inverse").toBoolean();
    const int writeValue = inverse ? 0 : 1;
    const int clearValue = inverse ? 1 : 0;
    set("stencil", "setTest", true);
    stencilOp("REPLACE");
    stencilFunc("ALWAYS", writeValue);
    set("stencil", "setClear", clearValue);
    set("stencil", "setLocked", true);

    for (const auto index : {2u, 1u}) {
        renderer.get("setRenderTarget").call(renderer, {arg(args, index)});
        if (pass.get("clear").toBoolean()) renderer.get("clear").call(renderer);
        renderer.get("render").call(renderer, {pass.get("scene"), pass.get("camera")});
    }

    set("color", "setLocked", false);
    set("depth", "setLocked", false);
    set("color", "setMask", true);
    set("depth", "setMask", true);
    set("stencil", "setLocked", false);
    stencilFunc("EQUAL", 1);
    stencilOp("KEEP");
    set("stencil", "setLocked", true);
    return {};
}

JSValue renderClearMask(const JSValue&, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto stencil = [&] { return renderer.get("state").get("buffers").get("stencil"); };
    const auto unlock = stencil();
    unlock.get("setLocked").call(unlock, {false});
    const auto disable = stencil();
    disable.get("setTest").call(disable, {false});
    return {};
}

JSValue makePass(const JSValue& parent, const char* name, unsigned constructorLength,
                 JSValue::NativeFunction initialize, const char* classSource,
                 unsigned renderLength, JSValue::NativeFunction render, const char* renderSource) {
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(initialize, {home}, name, constructorLength);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));

    auto method = JSValue::function(render, {}, "render", renderLength);
    method.setFunctionSourceText(renderSource);
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    descriptor.enumerable = false;
    prototype.defineProperty("render", descriptor);
    return constructor;
}

constexpr auto maskPassSource =
"class MaskPass extends Pass {\r\n"
"\r\n"
"\t/**\r\n"
"\t * Constructs a new mask pass.\r\n"
"\t *\r\n"
"\t * @param {Scene} scene - The 3D objects in this scene will define the mask.\r\n"
"\t * @param {Camera} camera - The camera.\r\n"
"\t */\r\n"
"\tconstructor( scene, camera ) {\r\n"
"\r\n"
"\t\tsuper();\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * The scene that defines the mask.\r\n"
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
"\t\t/**\r\n"
"\t\t * Whether to inverse the mask or not.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @default false\r\n"
"\t\t */\r\n"
"\t\tthis.inverse = false;\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"\t/**\r\n"
"\t * Performs a mask pass with the configured scene and camera.\r\n"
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
"\t\tconst context = renderer.getContext();\r\n"
"\t\tconst state = renderer.state;\r\n"
"\r\n"
"\t\t// don't update color or depth\r\n"
"\r\n"
"\t\tstate.buffers.color.setMask( false );\r\n"
"\t\tstate.buffers.depth.setMask( false );\r\n"
"\r\n"
"\t\t// lock buffers\r\n"
"\r\n"
"\t\tstate.buffers.color.setLocked( true );\r\n"
"\t\tstate.buffers.depth.setLocked( true );\r\n"
"\r\n"
"\t\t// set up stencil\r\n"
"\r\n"
"\t\tlet writeValue, clearValue;\r\n"
"\r\n"
"\t\tif ( this.inverse ) {\r\n"
"\r\n"
"\t\t\twriteValue = 0;\r\n"
"\t\t\tclearValue = 1;\r\n"
"\r\n"
"\t\t} else {\r\n"
"\r\n"
"\t\t\twriteValue = 1;\r\n"
"\t\t\tclearValue = 0;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tstate.buffers.stencil.setTest( true );\r\n"
"\t\tstate.buffers.stencil.setOp( context.REPLACE, context.REPLACE, context.REPLACE );\r\n"
"\t\tstate.buffers.stencil.setFunc( context.ALWAYS, writeValue, 0xffffffff );\r\n"
"\t\tstate.buffers.stencil.setClear( clearValue );\r\n"
"\t\tstate.buffers.stencil.setLocked( true );\r\n"
"\r\n"
"\t\t// draw into the stencil buffer\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( readBuffer );\r\n"
"\t\tif ( this.clear ) renderer.clear();\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( writeBuffer );\r\n"
"\t\tif ( this.clear ) renderer.clear();\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\t// unlock color and depth buffer and make them writable for subsequent rendering/clearing\r\n"
"\r\n"
"\t\tstate.buffers.color.setLocked( false );\r\n"
"\t\tstate.buffers.depth.setLocked( false );\r\n"
"\r\n"
"\t\tstate.buffers.color.setMask( true );\r\n"
"\t\tstate.buffers.depth.setMask( true );\r\n"
"\r\n"
"\t\t// only render where stencil is set to 1\r\n"
"\r\n"
"\t\tstate.buffers.stencil.setLocked( false );\r\n"
"\t\tstate.buffers.stencil.setFunc( context.EQUAL, 1, 0xffffffff ); // draw if == 1\r\n"
"\t\tstate.buffers.stencil.setOp( context.KEEP, context.KEEP, context.KEEP );\r\n"
"\t\tstate.buffers.stencil.setLocked( true );\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"}";

constexpr auto renderMaskSource =
"render( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
"\r\n"
"\t\tconst context = renderer.getContext();\r\n"
"\t\tconst state = renderer.state;\r\n"
"\r\n"
"\t\t// don't update color or depth\r\n"
"\r\n"
"\t\tstate.buffers.color.setMask( false );\r\n"
"\t\tstate.buffers.depth.setMask( false );\r\n"
"\r\n"
"\t\t// lock buffers\r\n"
"\r\n"
"\t\tstate.buffers.color.setLocked( true );\r\n"
"\t\tstate.buffers.depth.setLocked( true );\r\n"
"\r\n"
"\t\t// set up stencil\r\n"
"\r\n"
"\t\tlet writeValue, clearValue;\r\n"
"\r\n"
"\t\tif ( this.inverse ) {\r\n"
"\r\n"
"\t\t\twriteValue = 0;\r\n"
"\t\t\tclearValue = 1;\r\n"
"\r\n"
"\t\t} else {\r\n"
"\r\n"
"\t\t\twriteValue = 1;\r\n"
"\t\t\tclearValue = 0;\r\n"
"\r\n"
"\t\t}\r\n"
"\r\n"
"\t\tstate.buffers.stencil.setTest( true );\r\n"
"\t\tstate.buffers.stencil.setOp( context.REPLACE, context.REPLACE, context.REPLACE );\r\n"
"\t\tstate.buffers.stencil.setFunc( context.ALWAYS, writeValue, 0xffffffff );\r\n"
"\t\tstate.buffers.stencil.setClear( clearValue );\r\n"
"\t\tstate.buffers.stencil.setLocked( true );\r\n"
"\r\n"
"\t\t// draw into the stencil buffer\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( readBuffer );\r\n"
"\t\tif ( this.clear ) renderer.clear();\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\trenderer.setRenderTarget( writeBuffer );\r\n"
"\t\tif ( this.clear ) renderer.clear();\r\n"
"\t\trenderer.render( this.scene, this.camera );\r\n"
"\r\n"
"\t\t// unlock color and depth buffer and make them writable for subsequent rendering/clearing\r\n"
"\r\n"
"\t\tstate.buffers.color.setLocked( false );\r\n"
"\t\tstate.buffers.depth.setLocked( false );\r\n"
"\r\n"
"\t\tstate.buffers.color.setMask( true );\r\n"
"\t\tstate.buffers.depth.setMask( true );\r\n"
"\r\n"
"\t\t// only render where stencil is set to 1\r\n"
"\r\n"
"\t\tstate.buffers.stencil.setLocked( false );\r\n"
"\t\tstate.buffers.stencil.setFunc( context.EQUAL, 1, 0xffffffff ); // draw if == 1\r\n"
"\t\tstate.buffers.stencil.setOp( context.KEEP, context.KEEP, context.KEEP );\r\n"
"\t\tstate.buffers.stencil.setLocked( true );\r\n"
"\r\n"
"\t}";

constexpr auto clearMaskPassSource =
"class ClearMaskPass extends Pass {\r\n"
"\r\n"
"\t/**\r\n"
"\t * Constructs a new clear mask pass.\r\n"
"\t */\r\n"
"\tconstructor() {\r\n"
"\r\n"
"\t\tsuper();\r\n"
"\r\n"
"\t\t/**\r\n"
"\t\t * Overwritten to disable the swap.\r\n"
"\t\t *\r\n"
"\t\t * @type {boolean}\r\n"
"\t\t * @default false\r\n"
"\t\t */\r\n"
"\t\tthis.needsSwap = false;\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"\t/**\r\n"
"\t * Performs the clear of the currently defined mask.\r\n"
"\t *\r\n"
"\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
"\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
"\t * destination for the pass.\r\n"
"\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
"\t * previous pass from this buffer.\r\n"
"\t * @param {number} deltaTime - The delta time in seconds.\r\n"
"\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
"\t */\r\n"
"\trender( renderer /*, writeBuffer, readBuffer, deltaTime, maskActive */ ) {\r\n"
"\r\n"
"\t\trenderer.state.buffers.stencil.setLocked( false );\r\n"
"\t\trenderer.state.buffers.stencil.setTest( false );\r\n"
"\r\n"
"\t}\r\n"
"\r\n"
"}";

constexpr auto renderClearMaskSource =
"render( renderer /*, writeBuffer, readBuffer, deltaTime, maskActive */ ) {\r\n"
"\r\n"
"\t\trenderer.state.buffers.stencil.setLocked( false );\r\n"
"\t\trenderer.state.buffers.stencil.setTest( false );\r\n"
"\r\n"
"\t}";
} // namespace

JSValue nativeMaskPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "MaskPass");

    const auto parent = nativePassConstructor();
    auto module = JSValue::object();
    module.set("ClearMaskPass", makePass(parent, "ClearMaskPass", 0, constructClearMaskPass,
                                       clearMaskPassSource, 1, renderClearMask, renderClearMaskSource));
    module.set("MaskPass", makePass(parent, "MaskPass", 2, constructMaskPass,
                                  maskPassSource, 3, renderMask, renderMaskSource));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeMaskPassBinding(const std::string& name) {
    return nativeMaskPassModule().get(name);
}

JSValue nativeMaskPassConstructor() {
    return nativeMaskPassBinding("MaskPass");
}

JSValue nativeClearMaskPassConstructor() {
    return nativeMaskPassBinding("ClearMaskPass");
}
