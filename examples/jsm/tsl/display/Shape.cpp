// Native TSL port of examples/jsm/tsl/display/Shape.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/Shape.h"

#include "nodes/accessors/UV.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource = "( [ scale = float( 1.0 ), softness = float( 0.5 ), coord = uv() ] ) => {\r\n\r\n\t// Center UV coordinates (-0.5 to 0.5)\r\n\tconst centered = coord.sub( 0.5 );\r\n\r\n\t// Calculate distance from center (0 at center, ~0.707 at corners)\r\n\tconst dist = length( centered ).mul( 2.0 );\r\n\r\n\t// Calculate inner and outer edges based on scale and softness\r\n\tconst outer = scale;\r\n\tconst inner = scale.sub( softness.mul( scale ) );\r\n\r\n\t// Smoothstep for soft/hard transition\r\n\treturn smoothstep( outer, inner, dist );\r\n\r\n}";

JSValue circleBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto scale = nextParameter(inputs, [&] { return imports.get("float").call({}, {1}); });
    const auto softness = nextParameter(inputs, [&] { return imports.get("float").call({}, {0.5}); });
    const auto coord = nextParameter(inputs, [&] { return imports.get("uv").call({}, {}); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto centered = invoke(coord, "sub")({0.5});
    const auto distance = invoke(imports.get("length").call({}, {centered}), "mul")({2});
    const auto inner = invoke(scale, "sub")({invoke(softness, "mul")({scale})});
    return imports.get("smoothstep").call({}, {scale, inner, distance});
}
}

JSValue nativeTSLShapeModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Shape module");
    const auto imports = JSValue::object(nullptr);
    own(imports, "Fn", nativeTSLBaseBinding("Fn"));
    own(imports, "float", nativeTSLBaseBinding("float"));
    own(imports, "length", nativeTSLBaseBinding("length"));
    own(imports, "smoothstep", nativeTSLBaseBinding("smoothstep"));
    own(imports, "uv", nativeUVBinding("uv"));
    auto callback = JSValue::function(circleBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "circle", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeTSLShapeBinding(const std::string& name) {
    return nativeTSLShapeModule().get(name);
}
