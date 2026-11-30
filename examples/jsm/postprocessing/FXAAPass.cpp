// Pinned examples/jsm/postprocessing/FXAAPass.js SHA-256: e86957617e9dd1a259a1dd67327ae31a666db26a3a415aecfd835ba0415afedf
#include "postprocessing/FXAAPass.h"

#include "geometries/GeometryRuntime.h"
#include "postprocessing/ShaderPass.h"
#include "shaders/FXAAShader.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;

JSValue construct(const JSValue& newTarget, const Args&, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    return base.construct({captures[1]}, newTarget);
}

JSValue setSize(const JSValue& pass, const Args& args, const Args&) {
    const auto resolution = pass.get("material").get("uniforms").get("resolution").get("value");
    const auto set = resolution.get("set");
    set.call(resolution, {binary("/", 1, arg(args, 0)), binary("/", 1, arg(args, 1))});
    return {};
}

void method(JSValue prototype, const char* name, unsigned arity,
            JSValue::NativeFunction callback, const char* source) {
    auto function = JSValue::function(callback, {}, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

constexpr auto classSource =
    "class FXAAPass extends ShaderPass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new FXAA pass.\r\n"
    "\t */\r\n"
    "\tconstructor() {\r\n"
    "\r\n"
    "\t\tsuper( FXAAShader );\r\n"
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
    "\t\tthis.material.uniforms[ 'resolution' ].value.set( 1 / width, 1 / height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms[ 'resolution' ].value.set( 1 / width, 1 / height );\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeFXAAPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "FXAAPass");

    const auto base = nativeShaderPassConstructor();
    const auto shader = FXAAShader::nativeFXAAShader().get("FXAAShader");
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        construct, {home, shader},
        "FXAAPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "setSize", 2, setSize, setSizeSource);

    auto module = JSValue::object();
    module.set("FXAAPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeFXAAPassBinding(const std::string& name) {
    return nativeFXAAPassModule().get(name);
}

JSValue nativeFXAAPassConstructor() {
    return nativeFXAAPassBinding("FXAAPass");
}
