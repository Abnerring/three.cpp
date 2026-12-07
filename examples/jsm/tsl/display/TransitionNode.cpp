// Native TSL port of examples/jsm/tsl/display/TransitionNode.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/display/TransitionNode.h"

#include "nodes/accessors/UV.h"
#include "nodes/core/Node.h"
#include "nodes/math/MathNode.h"
#include "nodes/math/OperatorNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/RTTNode.h"

namespace {
using namespace TSLFunctionRuntime;

constexpr const char* transitionSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\tconst texelOne = sampleTexture( textureNodeA );\r\n"
    "\t\t\tconst texelTwo = sampleTexture( textureNodeB );\r\n"
    "\r\n"
    "\t\t\tconst color = vec4().toVar();\r\n"
    "\r\n"
    "\t\t\tIf( useTextureNode.equal( int( 1 ) ), () => {\r\n"
    "\r\n"
    "\t\t\t\tconst transitionTexel = sampleTexture( mixTextureNode );\r\n"
    "\t\t\t\tconst r = mixRatioNode.mul( thresholdNode.mul( 2.0 ).add( 1.0 ) ).sub( thresholdNode );\r\n"
    "\t\t\t\tconst mixf = clamp( sub( transitionTexel.r, r ).mul( float( 1.0 ).div( thresholdNode ) ), 0.0, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\tcolor.assign( mix( texelOne, texelTwo, mixf ) );\r\n"
    "\r\n"
    "\t\t\t} ).Else( () => {\r\n"
    "\r\n"
    "\t\t\t\tcolor.assign( mix( texelTwo, texelOne, mixRatioNode ) );\r\n"
    "\r\n"
    "\t\t\t} );\r\n"
    "\r\n"
    "\t\t\treturn color;\r\n"
    "\r\n"
    "\t\t}";

constexpr const char* maskSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\t\tconst transitionTexel = sampleTexture( mixTextureNode );\r\n"
    "\t\t\t\tconst r = mixRatioNode.mul( thresholdNode.mul( 2.0 ).add( 1.0 ) ).sub( thresholdNode );\r\n"
    "\t\t\t\tconst mixf = clamp( sub( transitionTexel.r, r ).mul( float( 1.0 ).div( thresholdNode ) ), 0.0, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\tcolor.assign( mix( texelOne, texelTwo, mixf ) );\r\n"
    "\r\n"
    "\t\t\t}";

constexpr const char* linearSource =
    "() => {\r\n"
    "\r\n"
    "\t\t\t\tcolor.assign( mix( texelTwo, texelOne, mixRatioNode ) );\r\n"
    "\r\n"
    "\t\t\t}";

constexpr const char* factorySource =
    "( nodeA, nodeB, mixTextureNode, mixRatio, threshold, useTexture ) => new TransitionNode( convertToTexture( nodeA ), convertToTexture( nodeB ), convertToTexture( mixTextureNode ), nodeObject( mixRatio ), nodeObject( threshold ), nodeObject( useTexture ) )";

JSValue sampleTexture(const JSValue& texture, const JSValue& uv) {
    const auto customUV = texture.get("uvNode");
    const auto coordinate = customUV.toBoolean() ? customUV : uv.call();
    return invoke(texture, "sample")({coordinate});
}

JSValue maskedTransition(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& mask = captures[1];
    const auto& ratio = captures[2];
    const auto& threshold = captures[3];
    const auto& texelA = captures[4];
    const auto& texelB = captures[5];
    const auto& color = captures[6];

    const auto maskTexel = sampleTexture(mask, imports.get("uv"));
    const auto multiplyRatio = invoke(ratio, "mul");
    const auto thresholdScale = invoke(invoke(threshold, "mul")({2}), "add")({1});
    const auto limit = invoke(multiplyRatio({thresholdScale}), "sub")({threshold});
    const auto delta = imports.get("sub").call({}, {maskTexel.get("r"), limit});
    const auto weight = invoke(delta, "mul")({invoke(imports.get("float").call({}, {1}), "div")({threshold})});
    const auto mixFactor = imports.get("clamp").call({}, {weight, 0, 1});
    invoke(color, "assign")({imports.get("mix").call({}, {texelA, texelB, mixFactor})});
    return {};
}

JSValue linearTransition(const JSValue&, const Args&, const Args& captures) {
    const auto& mix = captures[0];
    const auto& ratio = captures[1];
    const auto& texelA = captures[2];
    const auto& texelB = captures[3];
    const auto& color = captures[4];
    invoke(color, "assign")({mix.call({}, {texelB, texelA, ratio})});
    return {};
}

JSValue transitionBody(const JSValue&, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    const auto& textureA = captures[1];
    const auto& textureB = captures[2];
    const auto& mask = captures[3];
    const auto& ratio = captures[4];
    const auto& threshold = captures[5];
    const auto& useTexture = captures[6];
    const auto uv = imports.get("uv");
    const auto texelA = sampleTexture(textureA, uv);
    const auto texelB = sampleTexture(textureB, uv);
    const auto color = invoke(imports.get("vec4").call(), "toVar")();

    const auto condition = invoke(useTexture, "equal")({imports.get("int").call({}, {1})});
    auto masked = JSValue::function(maskedTransition, {imports, mask, ratio, threshold, texelA, texelB, color}, "", 0);
    masked.setFunctionSourceText(maskSource);
    const auto branch = imports.get("If").call({}, {condition, masked});
    auto linear = JSValue::function(linearTransition, {imports.get("mix"), ratio, texelA, texelB, color}, "", 0);
    linear.setFunctionSourceText(linearSource);
    invoke(branch, "Else")({linear});
    return color;
}

JSValue setup(const JSValue& self, const Args&, const Args& captures) {
    const auto& imports = captures[0];
    auto body = JSValue::function(transitionBody, {imports, self.get("textureNodeA"), self.get("textureNodeB"),
        self.get("mixTextureNode"), self.get("mixRatioNode"), self.get("thresholdNode"), self.get("useTextureNode")}, "", 0);
    body.setFunctionSourceText(transitionSource);
    return imports.get("Fn").call({}, {body}).call();
}
} // namespace

JSValue nativeTransitionNodeModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "TransitionNode module");

    const auto imports = JSValue::object(nullptr);
    for (const auto* name : {"nodeObject", "Fn", "float", "vec4", "If", "int"})
        own(imports, name, nativeTSLBaseBinding(name));
    own(imports, "uv", nativeUVBinding("uv"));
    own(imports, "convertToTexture", nativeRTTNodeBinding("convertToTexture"));
    own(imports, "clamp", nativeMathNodeBinding("clamp"));
    own(imports, "mix", nativeMathNodeBinding("mix"));
    own(imports, "sub", nativeOperatorNodeBinding("sub"));

    auto home = JSValue::object(nullptr);
    auto ctor = JSValue::builtinConstructor([](const JSValue& target, const Args& args, const Args& captures) {
        auto self = captures[0].get("ctor").getPrototype().construct({"vec4"}, target);
        self.set("textureNodeA", arg(args, 0));
        self.set("textureNodeB", arg(args, 1));
        self.set("mixTextureNode", arg(args, 2));
        self.set("mixRatioNode", arg(args, 3));
        self.set("thresholdNode", arg(args, 4));
        self.set("useTextureNode", arg(args, 5));
        return self;
    }, {home}, "TransitionNode", 6);
    home.set("ctor", ctor);
    const auto base = nativeNodeConstructor();
    ctor.setPrototype(base);
    auto proto = ctor.get("prototype");
    proto.setPrototype(base.get("prototype"));
    JSPropertyDescriptor type;
    type.configurable = true;
    type.getter = JSValue::function([](const JSValue&, const Args&, const Args&) -> JSValue {
        return "TransitionNode";
    }, {}, "get type", 0);
    ctor.defineProperty("type", type);
    JSPropertyDescriptor method;
    method.configurable = method.writable = true;
    method.value = JSValue::function(setup, {imports}, "setup", 0);
    proto.defineProperty("setup", method);

    auto factory = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        const auto& constructor = captures[0];
        const auto& convert = captures[1];
        const auto& nodeObject = captures[2];
        return constructor.construct({convert.call({}, {arg(args, 0)}), convert.call({}, {arg(args, 1)}),
            convert.call({}, {arg(args, 2)}), nodeObject.call({}, {arg(args, 3)}), nodeObject.call({}, {arg(args, 4)}),
            nodeObject.call({}, {arg(args, 5)})});
    }, {ctor, imports.get("convertToTexture"), imports.get("nodeObject")}, "transition", 6);
    factory.setFunctionSourceText(factorySource);
    const auto module = JSValue::object();
    own(module, "default", ctor);
    own(module, "transition", factory);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeTransitionNodeBinding(const std::string& name) {
    return nativeTransitionNodeModule().get(name);
}

JSValue nativeTransitionNodeConstructor() {
    return nativeTransitionNodeBinding("default");
}
