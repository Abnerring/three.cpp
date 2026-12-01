// Native TSL port of examples/jsm/tsl/display/Sepia.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/Sepia.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue withSource(JSValue function, const char* source) {
    function.setFunctionSourceText(source);
    return function;
}

JSValue nextInput(JSIteratorRecord& iterator) {
    if (iterator.done) return {};
    const auto item = stepJSIterator(iterator);
    return item ? *item : JSValue{};
}

constexpr const char* sepiaBodySource = "( [ color ] ) => {\r\n\r\n\tconst c = vec3( color );\r\n\r\n\t// https://github.com/evanw/glfx.js/blob/master/src/filters/adjust/sepia.js\r\n\r\n\treturn vec4(\r\n\t\tdot( c, vec3( 0.393, 0.769, 0.189 ) ),\r\n\t\tdot( c, vec3( 0.349, 0.686, 0.168 ) ),\r\n\t\tdot( c, vec3( 0.272, 0.534, 0.131 ) ),\r\n\t\tcolor.a\r\n\t);\r\n\r\n}";
JSValue sepiaBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto c = module.get("vec3").call({}, {color});
    return module.get("vec4").call({}, {
        module.get("dot").call({}, {c, module.get("vec3").call({}, {0.393, 0.769, 0.189})}),
        module.get("dot").call({}, {c, module.get("vec3").call({}, {0.349, 0.686, 0.168})}),
        module.get("dot").call({}, {c, module.get("vec3").call({}, {0.272, 0.534, 0.131})}),
        color.get("a")
    });
}

}

JSValue nativeSepiaModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Sepia module");
    const auto module = JSValue::object(nullptr);
    own(module, "dot", nativeTSLBaseBinding("dot"));
    own(module, "Fn", nativeTSLBaseBinding("Fn"));
    own(module, "vec3", nativeTSLBaseBinding("vec3"));
    own(module, "vec4", nativeTSLBaseBinding("vec4"));
    const auto exports = JSValue::object();
    {
        const auto callback = withSource(JSValue::function(sepiaBody, {module}, "", 1), sepiaBodySource);
        const auto shader = module.get("Fn").call({}, {callback});
        own(module, "sepia", shader);
        own(exports, "sepia", shader);
    }
    exports.retainForHeapLifetime();
    cached = JSWeakValue(exports);
    return exports;
}

JSValue nativeSepiaBinding(const std::string& name) {
    return nativeSepiaModule().get(name);
}
