// Native TSL port of examples/jsm/tsl/display/CRT.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/CRT.h"

#include "nodes/accessors/UV.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/math/ConditionalNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"
#include "nodes/utils/Timer.h"
#include "tsl/display/Shape.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* barrelUVSource =
    "( [ curvature = float( 0.1 ), coord = uv() ] ) => {\r\n"
    "\r\n"
    "\t// Center UV coordinates (-1 to 1)\r\n"
    "\tconst centered = coord.sub( 0.5 ).mul( 2.0 );\r\n"
    "\r\n"
    "\t// Calculate squared distance from center\r\n"
    "\tconst r2 = dot( centered, centered );\r\n"
    "\r\n"
    "\t// Barrel distortion: push center outward (bulge effect)\r\n"
    "\tconst distortion = float( 1.0 ).sub( r2.mul( curvature ) );\r\n"
    "\r\n"
    "\t// Calculate scale to compensate for edge expansion\r\n"
    "\t// At corners r² = 2, so we scale by the inverse of corner distortion\r\n"
    "\tconst cornerDistortion = float( 1.0 ).sub( curvature.mul( 2.0 ) );\r\n"
    "\r\n"
    "\t// Apply distortion and compensate scale to keep edges aligned\r\n"
    "\tconst distorted = centered.div( distortion ).mul( cornerDistortion ).mul( 0.5 ).add( 0.5 );\r\n"
    "\r\n"
    "\treturn distorted;\r\n"
    "\r\n"
    "}";

constexpr const char* barrelMaskSource =
    "( [ coord ] ) => {\r\n"
    "\r\n"
    "\tconst outOfBounds = coord.x.lessThan( 0.0 )\r\n"
    "\t\t.or( coord.x.greaterThan( 1.0 ) )\r\n"
    "\t\t.or( coord.y.lessThan( 0.0 ) )\r\n"
    "\t\t.or( coord.y.greaterThan( 1.0 ) );\r\n"
    "\r\n"
    "\treturn select( outOfBounds, float( 0.0 ), float( 1.0 ) );\r\n"
    "\r\n"
    "}";

constexpr const char* colorBleedingSource =
    "( [ color, amount = float( 0.002 ) ] ) => {\r\n"
    "\r\n"
    "\tconst inputTexture = convertToTexture( color );\r\n"
    "\r\n"
    "\t// Get the original color\r\n"
    "\tconst original = inputTexture.sample( screenUV ).rgb;\r\n"
    "\r\n"
    "\t// Sample colors from the left (simulating signal trailing)\r\n"
    "\tconst left1 = inputTexture.sample( screenUV.sub( vec2( amount, 0.0 ) ) ).rgb;\r\n"
    "\tconst left2 = inputTexture.sample( screenUV.sub( vec2( amount.mul( 2.0 ), 0.0 ) ) ).rgb;\r\n"
    "\tconst left3 = inputTexture.sample( screenUV.sub( vec2( amount.mul( 3.0 ), 0.0 ) ) ).rgb;\r\n"
    "\r\n"
    "\t// Red bleeds more (travels further in analog signal)\r\n"
    "\tconst bleedR = original.r\r\n"
    "\t\t.add( left1.r.mul( 0.4 ) )\r\n"
    "\t\t.add( left2.r.mul( 0.2 ) )\r\n"
    "\t\t.add( left3.r.mul( 0.1 ) );\r\n"
    "\r\n"
    "\t// Green bleeds medium\r\n"
    "\tconst bleedG = original.g\r\n"
    "\t\t.add( left1.g.mul( 0.25 ) )\r\n"
    "\t\t.add( left2.g.mul( 0.1 ) );\r\n"
    "\r\n"
    "\t// Blue bleeds least\r\n"
    "\tconst bleedB = original.b\r\n"
    "\t\t.add( left1.b.mul( 0.15 ) );\r\n"
    "\r\n"
    "\t// Normalize and clamp\r\n"
    "\tconst r = clamp( bleedR.div( 1.7 ), 0.0, 1.0 );\r\n"
    "\tconst g = clamp( bleedG.div( 1.35 ), 0.0, 1.0 );\r\n"
    "\tconst b = clamp( bleedB.div( 1.15 ), 0.0, 1.0 );\r\n"
    "\r\n"
    "\treturn vec3( r, g, b );\r\n"
    "\r\n"
    "}";

constexpr const char* scanlinesSource =
    "( [ color, intensity = float( 0.3 ), count = float( 240.0 ), speed = float( 0.0 ), coord = uv() ] ) => {\r\n"
    "\r\n"
    "\t// Animate scanlines scrolling down (like CRT vertical sync roll)\r\n"
    "\tconst animatedY = coord.y.sub( time.mul( speed ) );\r\n"
    "\r\n"
    "\t// Create scanline pattern\r\n"
    "\tconst scanline = sin( animatedY.mul( count ) );\r\n"
    "\tconst scanlineIntensity = scanline.mul( 0.5 ).add( 0.5 ).mul( intensity );\r\n"
    "\r\n"
    "\t// Darken alternate lines\r\n"
    "\treturn color.mul( float( 1.0 ).sub( scanlineIntensity ) );\r\n"
    "\r\n"
    "}";

constexpr const char* vignetteSource =
    "( [ color, intensity = float( 0.4 ), smoothness = float( 0.5 ), coord = uv() ] ) => {\r\n"
    "\r\n"
    "\t// Use circle for radial gradient (1.42 ≈ √2 covers full diagonal)\r\n"
    "\tconst mask = circle( float( 1.42 ), smoothness, coord );\r\n"
    "\r\n"
    "\t// Apply vignette: center = 1, edges = (1 - intensity)\r\n"
    "\tconst vignetteAmount = mix( float( 1.0 ).sub( intensity ), float( 1.0 ), mask );\r\n"
    "\r\n"
    "\treturn color.mul( vignetteAmount );\r\n"
    "\r\n"
    "}";

JSValue barrelUVBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto floatNode = imports.get("float");
    auto inputs = getJSIterator(arg(args, 0));
    const auto curvature = nextParameter(inputs, [&] { return floatNode.call({}, {0.1}); });
    const auto coord = nextParameter(inputs, [&] { return imports.get("uv").call(); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto centered = invoke(invoke(coord, "sub")({0.5}), "mul")({2.0});
    const auto r2 = imports.get("dot").call({}, {centered, centered});
    const auto distortion = invoke(floatNode.call({}, {1.0}), "sub")({invoke(r2, "mul")({curvature})});
    const auto cornerDistortion = invoke(floatNode.call({}, {1.0}), "sub")({invoke(curvature, "mul")({2.0})});
    const auto expanded = invoke(centered, "div")({distortion});
    const auto scaled = invoke(expanded, "mul")({cornerDistortion});
    return invoke(invoke(scaled, "mul")({0.5}), "add")({0.5});
}

JSValue barrelMaskBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto coord = first(arg(args, 0));
    auto outside = invoke(coord.get("x"), "lessThan")({0.0});
    outside = invoke(outside, "or")({invoke(coord.get("x"), "greaterThan")({1.0})});
    outside = invoke(outside, "or")({invoke(coord.get("y"), "lessThan")({0.0})});
    outside = invoke(outside, "or")({invoke(coord.get("y"), "greaterThan")({1.0})});
    const auto floatNode = imports.get("float");
    return imports.get("select").call({}, {outside, floatNode.call({}, {0.0}), floatNode.call({}, {1.0})});
}

JSValue colorBleedingBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextParameter(inputs);
    const auto amount = nextParameter(inputs, [&] { return imports.get("float").call({}, {0.002}); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto texture = imports.get("convertToTexture").call({}, {color});
    const auto coord = imports.get("screenUV");
    const auto vec2 = imports.get("vec2");
    const auto original = invoke(texture, "sample")({coord}).get("rgb");
    const auto left1 = invoke(texture, "sample")({invoke(coord, "sub")({vec2.call({}, {amount, 0.0})})}).get("rgb");
    const auto twice = invoke(amount, "mul")({2.0});
    const auto left2 = invoke(texture, "sample")({invoke(coord, "sub")({vec2.call({}, {twice, 0.0})})}).get("rgb");
    const auto threeTimes = invoke(amount, "mul")({3.0});
    const auto left3 = invoke(texture, "sample")({invoke(coord, "sub")({vec2.call({}, {threeTimes, 0.0})})}).get("rgb");

    auto red = invoke(original.get("r"), "add")({invoke(left1.get("r"), "mul")({0.4})});
    red = invoke(red, "add")({invoke(left2.get("r"), "mul")({0.2})});
    red = invoke(red, "add")({invoke(left3.get("r"), "mul")({0.1})});
    auto green = invoke(original.get("g"), "add")({invoke(left1.get("g"), "mul")({0.25})});
    green = invoke(green, "add")({invoke(left2.get("g"), "mul")({0.1})});
    const auto blue = invoke(original.get("b"), "add")({invoke(left1.get("b"), "mul")({0.15})});

    const auto clamp = imports.get("clamp");
    const auto clampedRed = clamp.call({}, {invoke(red, "div")({1.7}), 0.0, 1.0});
    const auto clampedGreen = clamp.call({}, {invoke(green, "div")({1.35}), 0.0, 1.0});
    const auto clampedBlue = clamp.call({}, {invoke(blue, "div")({1.15}), 0.0, 1.0});
    return imports.get("vec3").call({}, {clampedRed, clampedGreen, clampedBlue});
}

JSValue scanlinesBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto floatNode = imports.get("float");
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextParameter(inputs);
    const auto intensity = nextParameter(inputs, [&] { return floatNode.call({}, {0.3}); });
    const auto count = nextParameter(inputs, [&] { return floatNode.call({}, {240.0}); });
    const auto speed = nextParameter(inputs, [&] { return floatNode.call({}, {0.0}); });
    const auto coord = nextParameter(inputs, [&] { return imports.get("uv").call(); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto animatedY = invoke(coord.get("y"), "sub")({invoke(imports.get("time"), "mul")({speed})});
    const auto wave = imports.get("sin").call({}, {invoke(animatedY, "mul")({count})});
    const auto shifted = invoke(invoke(wave, "mul")({0.5}), "add")({0.5});
    const auto scanlineIntensity = invoke(shifted, "mul")({intensity});
    return invoke(color, "mul")({invoke(floatNode.call({}, {1.0}), "sub")({scanlineIntensity})});
}

JSValue vignetteBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto floatNode = imports.get("float");
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextParameter(inputs);
    const auto intensity = nextParameter(inputs, [&] { return floatNode.call({}, {0.4}); });
    const auto smoothness = nextParameter(inputs, [&] { return floatNode.call({}, {0.5}); });
    const auto coord = nextParameter(inputs, [&] { return imports.get("uv").call(); });
    if (!inputs.done) closeJSIterator(inputs);

    const auto mask = imports.get("circle").call({}, {floatNode.call({}, {1.42}), smoothness, coord});
    const auto edge = invoke(floatNode.call({}, {1.0}), "sub")({intensity});
    const auto vignetteAmount = imports.get("mix").call({}, {edge, floatNode.call({}, {1.0}), mask});
    return invoke(color, "mul")({vignetteAmount});
}
} // namespace

JSValue nativeTSLCRTModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "CRT module");

    const auto imports = JSValue::object(nullptr);
    for (auto name : {"float", "vec2", "vec3"}) own(imports, name, nativeTSLBaseBinding(name));
    for (auto name : {"sin", "mix", "clamp", "dot"}) own(imports, name, nativeMathNodeBinding(name));
    own(imports, "screenUV", nativeScreenNodeBinding("screenUV"));
    own(imports, "select", nativeConditionalNodeBinding("select"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    own(imports, "time", nativeTimerTime());
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "circle", nativeTSLShapeBinding("circle"));

    const auto fn = nativeTSLBaseBinding("Fn");
    const auto module = JSValue::object();
    const auto add = [&](const char* name, JSValue::NativeFunction body, const char* source) {
        auto callback = JSValue::function(body, {imports}, "", 1);
        callback.setFunctionSourceText(source);
        own(module, name, fn.call({}, {callback}));
    };
    add("barrelMask", barrelMaskBody, barrelMaskSource);
    add("barrelUV", barrelUVBody, barrelUVSource);
    add("colorBleeding", colorBleedingBody, colorBleedingSource);
    add("scanlines", scanlinesBody, scanlinesSource);
    add("vignette", vignetteBody, vignetteSource);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeTSLCRTBinding(const std::string& name) {
    return nativeTSLCRTModule().get(name);
}
