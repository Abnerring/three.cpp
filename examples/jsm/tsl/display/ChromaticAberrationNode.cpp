// Native TSL port of examples/jsm/tsl/display/ChromaticAberrationNode.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/ChromaticAberrationNode.h"

#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* applySource =
    "( [ uv, strength, center, scale ] ) => {\r\n"
    "\r\n"
    "\t\t\t// Calculate distance from center\r\n"
    "\t\t\tconst offset = uv.sub( center );\r\n"
    "\t\t\tconst distance = offset.length();\r\n"
    "\r\n"
    "\t\t\t// Create stepped scaling zones based on distance\r\n"
    "\t\t\t// Each channel gets different scaling steps\r\n"
    "\t\t\tconst redScale = float( 1.0 ).add( scale.mul( 0.02 ).mul( strength ) ); // Red channel scaled outward\r\n"
    "\t\t\tconst greenScale = float( 1.0 ); // Green stays at original scale\r\n"
    "\t\t\tconst blueScale = float( 1.0 ).sub( scale.mul( 0.02 ).mul( strength ) ); // Blue channel scaled inward\r\n"
    "\r\n"
    "\t\t\t// Create radial distortion based on distance from center\r\n"
    "\t\t\tconst aberrationStrength = strength.mul( distance );\r\n"
    "\r\n"
    "\t\t\t// Calculate scaled UV coordinates for each channel\r\n"
    "\t\t\tconst redUV = center.add( offset.mul( redScale ) );\r\n"
    "\t\t\tconst greenUV = center.add( offset.mul( greenScale ) );\r\n"
    "\t\t\tconst blueUV = center.add( offset.mul( blueScale ) );\r\n"
    "\r\n"
    "\t\t\t// Apply additional chromatic offset based on aberration strength\r\n"
    "\t\t\tconst rOffset = offset.mul( aberrationStrength ).mul( float( 0.01 ) );\r\n"
    "\t\t\tconst gOffset = offset.mul( aberrationStrength ).mul( float( 0.0 ) );\r\n"
    "\t\t\tconst bOffset = offset.mul( aberrationStrength ).mul( float( - 0.01 ) );\r\n"
    "\r\n"
    "\t\t\t// Final UV coordinates combining scale and chromatic aberration\r\n"
    "\t\t\tconst finalRedUV = redUV.add( rOffset );\r\n"
    "\t\t\tconst finalGreenUV = greenUV.add( gOffset );\r\n"
    "\t\t\tconst finalBlueUV = blueUV.add( bOffset );\r\n"
    "\r\n"
    "\t\t\t// Sample texture for each channel\r\n"
    "\t\t\tconst r = textureNode.sample( finalRedUV ).r;\r\n"
    "\t\t\tconst g = textureNode.sample( finalGreenUV ).g;\r\n"
    "\t\t\tconst b = textureNode.sample( finalBlueUV ).b;\r\n"
    "\r\n"
    "\t\t\t// Get original alpha\r\n"
    "\t\t\tconst a = textureNode.sample( uv ).a;\r\n"
    "\r\n"
    "\t\t\treturn vec4( r, g, b, a );\r\n"
    "\r\n"
    "\t\t}";

constexpr const char* outputSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\treturn ApplyChromaticAberration(\r\n"
    "\t\t\t\tuvNode,\r\n"
    "\t\t\t\tthis.strengthNode,\r\n"
    "\t\t\t\tthis.centerNode,\r\n"
    "\t\t\t\tthis.scaleNode\r\n"
    "\t\t\t);\r\n"
    "\r\n"
    "\t\t}";

constexpr const char* factorySource =
    "( node, strength = 1.0, center = null, scale = 1.1 ) => {\r\n"
    "\r\n"
    "\treturn new ChromaticAberrationNode(\r\n"
    "\t\tconvertToTexture( node ),\r\n"
    "\t\tnodeObject( strength ),\r\n"
    "\t\tnodeObject( center ),\r\n"
    "\t\tnodeObject( scale )\r\n"
    "\t);\r\n"
    "\r\n"
    "}";

JSValue applyChromaticAberration(const JSValue&, const Args& args, const Args& captures) {
    const auto& imports = captures[0];
    const auto& texture = captures[1];
    auto inputs = getJSIterator(arg(args, 0));
    const auto uv = nextParameter(inputs);
    const auto strength = nextParameter(inputs);
    const auto center = nextParameter(inputs);
    const auto scale = nextParameter(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto floatNode = imports.get("float");
    const auto offset = invoke(uv, "sub")({center});
    const auto distance = invoke(offset, "length")();
    const auto redScale = invoke(floatNode.call({}, {1}), "add")({invoke(invoke(scale, "mul")({0.02}), "mul")({strength})});
    const auto greenScale = floatNode.call({}, {1});
    const auto blueScale = invoke(floatNode.call({}, {1}), "sub")({invoke(invoke(scale, "mul")({0.02}), "mul")({strength})});
    const auto aberrationStrength = invoke(strength, "mul")({distance});

    const auto redUV = invoke(center, "add")({invoke(offset, "mul")({redScale})});
    const auto greenUV = invoke(center, "add")({invoke(offset, "mul")({greenScale})});
    const auto blueUV = invoke(center, "add")({invoke(offset, "mul")({blueScale})});
    const auto redOffset = invoke(invoke(offset, "mul")({aberrationStrength}), "mul")({floatNode.call({}, {0.01})});
    const auto greenOffset = invoke(invoke(offset, "mul")({aberrationStrength}), "mul")({floatNode.call({}, {0})});
    const auto blueOffset = invoke(invoke(offset, "mul")({aberrationStrength}), "mul")({floatNode.call({}, {-0.01})});

    const auto finalRedUV = invoke(redUV, "add")({redOffset});
    const auto finalGreenUV = invoke(greenUV, "add")({greenOffset});
    const auto finalBlueUV = invoke(blueUV, "add")({blueOffset});
    const auto red = invoke(texture, "sample")({finalRedUV}).get("r");
    const auto green = invoke(texture, "sample")({finalGreenUV}).get("g");
    const auto blue = invoke(texture, "sample")({finalBlueUV}).get("b");
    const auto alpha = invoke(texture, "sample")({uv}).get("a");
    return imports.get("vec4").call({}, {red, green, blue, alpha});
}

JSValue chromaticAberrationOutput(const JSValue&, const Args&, const Args& captures) {
    const auto& self = captures[0];
    const auto& apply = captures[1];
    const auto& uv = captures[2];
    return apply.call({}, {uv, self.get("strengthNode"), self.get("centerNode"), self.get("scaleNode")});
}

JSValue setup(const JSValue& self, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto texture = self.get("textureNode");
    const auto customUV = texture.get("uvNode");
    const auto uv = customUV.toBoolean() ? customUV : imports.get("uv").call();
    const auto fn = imports.get("Fn");
    auto applyBody = JSValue::function(applyChromaticAberration, {imports, texture}, "", 1);
    applyBody.setFunctionSourceText(applySource);
    const auto apply = fn.call({}, {applyBody});
    auto outputBody = JSValue::function(chromaticAberrationOutput, {self, apply, uv}, "", 0);
    outputBody.setFunctionSourceText(outputSource);
    return fn.call({}, {outputBody}).call();
}
} // namespace

JSValue nativeChromaticAberrationNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "ChromaticAberrationNode module");

    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"Fn", "float", "vec4", "nodeObject"}) own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));

    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({"vec4"}, target);
        self.set("textureNode", arg(args, 0));
        self.set("strengthNode", arg(args, 1));
        self.set("centerNode", arg(args, 2));
        self.set("scaleNode", arg(args, 3));
        return self;
    }, {home}, "ChromaticAberrationNode", 4);
    home.set("ctor", ctor);
    const auto base = nativeNodeConstructor();
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
        return "ChromaticAberrationNode";
    }, {}, "get type", 0);
    ctor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    proto.defineProperty("setup", method);

    auto factory = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        const auto& constructor = captures[0];
        const auto& bindings = captures[1];
        const auto strength = arg(args, 1), center = arg(args, 2), scale = arg(args, 3);
        const auto texture = bindings.get("convertToTexture").call({}, {arg(args, 0)});
        const auto nodeObject = bindings.get("nodeObject");
        return constructor.construct({texture,
            nodeObject.call({}, {strength.isUndefined() ? JSValue(1) : strength}),
            nodeObject.call({}, {center.isUndefined() ? JSValue(nullptr) : center}),
            nodeObject.call({}, {scale.isUndefined() ? JSValue(1.1) : scale})});
    }, {ctor, imports}, "chromaticAberration", 1);
    factory.setFunctionSourceText(factorySource);
    const auto module = JSValue::object();
    own(module, "chromaticAberration", factory);
    own(module, "default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeChromaticAberrationNodeBinding(const std::string& name) {
    return nativeChromaticAberrationNodeModule().get(name);
}

JSValue nativeChromaticAberrationNodeConstructor() {
    return nativeChromaticAberrationNodeBinding("default");
}
