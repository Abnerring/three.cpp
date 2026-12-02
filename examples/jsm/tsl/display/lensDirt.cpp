// Native TSL port of examples/jsm/tsl/display/lensDirt.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/lensDirt.h"

#include "nodes/accessors/UV.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* bodySource = "( [ textureNode, dirtTextureNode, intensity = float( 1 ) ] ) => {\r\n\r\n\ttextureNode = convertToTexture( textureNode );\r\n\r\n\tconst targetUV = textureNode.uvNode || uv();\r\n\r\n\tconst dirtSize = vec2( dirtTextureNode.size( 0 ) ).toConst();\r\n\tconst aspect = screenSize.x.div( screenSize.y ).div( dirtSize.x.div( dirtSize.y ) ).toConst();\r\n\tconst dirtUV = targetUV.sub( 0.5 ).mul( vec2( min( aspect, 1 ), min( aspect.reciprocal(), 1 ) ) ).add( 0.5 ).toConst();\r\n\r\n\tconst dirt = dirtTextureNode.sample( dirtUV ).rgb.mul( textureNode.sample( targetUV ).rgb ).mul( intensity );\r\n\r\n\treturn vec4( dirt, 1 );\r\n\r\n}";

JSValue lensDirtBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    auto textureNode = nextParameter(inputs);
    const auto dirtTexture = nextParameter(inputs);
    const auto intensity = nextParameter(inputs, [&] { return imports.get("float").call({}, {1}); });
    if (!inputs.done) closeJSIterator(inputs);

    textureNode = imports.get("convertToTexture").call({}, {textureNode});
    auto targetUV = textureNode.get("uvNode");
    if (!targetUV.toBoolean()) targetUV = imports.get("uv").call({}, {});
    const auto vec2 = imports.get("vec2");
    const auto dirtSize = invoke(vec2.call({}, {invoke(dirtTexture, "size")({0})}), "toConst")();
    const auto screenSize = imports.get("screenSize");
    const auto screenAspect = invoke(screenSize.get("x"), "div")({screenSize.get("y")});
    const auto aspectRatio = invoke(screenAspect, "div")({invoke(dirtSize.get("x"), "div")({dirtSize.get("y")})});
    const auto aspect = invoke(aspectRatio, "toConst")();
    const auto stretchUV = invoke(invoke(targetUV, "sub")({0.5}), "mul");
    const auto min = imports.get("min");
    const auto scale = vec2.call({}, {min.call({}, {aspect, 1}), min.call({}, {invoke(aspect, "reciprocal")(), 1})});
    const auto dirtUV = invoke(invoke(stretchUV({scale}), "add")({0.5}), "toConst")();
    const auto dirtRGB = invoke(dirtTexture, "sample")({dirtUV}).get("rgb");
    const auto revealed = invoke(dirtRGB, "mul")({invoke(textureNode, "sample")({targetUV}).get("rgb")});
    return imports.get("vec4").call({}, {invoke(revealed, "mul")({intensity}), 1});
}
}

JSValue nativeLensDirtModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "lensDirt module");
    const auto imports = JSValue::object(nullptr);
    own(imports, "float", nativeTSLBaseBinding("float"));
    own(imports, "Fn", nativeTSLBaseBinding("Fn"));
    own(imports, "vec2", nativeTSLBaseBinding("vec2"));
    own(imports, "vec4", nativeTSLBaseBinding("vec4"));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "min", nativeTSLBaseBinding("min"));
    own(imports, "screenSize", nativeScreenNodeBinding("screenSize"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    auto callback = JSValue::function(lensDirtBody, {imports}, "", 1);
    callback.setFunctionSourceText(bodySource);
    const auto module = JSValue::object();
    own(module, "lensDirt", imports.get("Fn").call({}, {callback}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeLensDirtBinding(const std::string& name) {
    return nativeLensDirtModule().get(name);
}
