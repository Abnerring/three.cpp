#include "animation/AnimationUtils.h"
#include "math/Vector2.h"
#include "nodes/accessors/Camera.h"
#include "nodes/accessors/ModelNode.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Texture3DNode.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/core/Node.h"
#include "nodes/core/StackNode.h"
#include "nodes/core/UniformNode.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/SampleNode.h"
#include "textures/Data3DTexture.h"
#include "textures/Texture.h"
#include "tsl/display/MotionBlur.h"
#include "tsl/display/DotScreenNode.h"
#include "tsl/display/ChromaticAberrationNode.h"
#include "tsl/display/CRT.h"
#include "tsl/display/RGBShiftNode.h"
#include "tsl/display/SharpenNode.h"
#include "tsl/display/SobelOperatorNode.h"
#include "tsl/display/Shape.h"
#include "tsl/display/boxBlur.h"
#include "tsl/display/hashBlur.h"
#include "tsl/display/lensDirt.h"
#include "tsl/display/radialBlur.h"
#include "tsl/display/FilmNode.h"
#include "tsl/display/Lut3DNode.h"
#include "tsl/display/TransitionNode.h"
#include "tsl/utils/GroundedSkybox.h"
#include "tsl/utils/Raymarching.h"
#include "tsl/utils/SoftParticles.h"
#include <iostream>
#include <stdexcept>

namespace {
using namespace TSLFunctionRuntime;

const std::vector<std::string> fields{
    "nodeType", "node", "value", "method", "op", "aNode", "bNode", "cNode", "nodes", "condNode",
    "ifNode", "elseNode", "targetNode", "sourceNode", "convertTo", "components", "intent", "name",
    "shaderNode", "rawInputs", "jsFunc", "layout", "params", "snippet", "uvNode", "levelNode"
};

void push(JSValue array, const JSValue& item) { array.set(array.length(), item); }

JSValue array(const Args& items) {
    auto out = JSValue::array();
    for (const auto& item : items) push(out, item);
    return out;
}

JSValue node(const char* type, const Args& args) {
    return nativeTSLBaseBinding(type).call({}, args);
}

class Graph {
    const bool display;
    std::vector<std::string> nodeFields = fields;
    const std::vector<std::pair<JSValue, const char*>> accessors{
        {nativeCameraBinding("cameraPosition"), "@cameraPosition"},
        {nativeCameraBinding("cameraNear"), "@cameraNear"},
        {nativeCameraBinding("cameraFar"), "@cameraFar"},
        {nativePositionBinding("positionWorld"), "@positionWorld"},
        {nativePositionBinding("positionView"), "@positionView"},
        {nativePositionBinding("positionGeometry"), "@positionGeometry"},
        {nativeModelNodeBinding("modelWorldMatrixInverse"), "@modelWorldMatrixInverse"}
    };
    Args seen;
    JSValue objects = JSValue::array();

    JSValue encode(const JSValue& value) {
        for (const auto& [source, name] : accessors) if (value.sameValue(source)) return name;
        if (value.isUndefined()) return "@undefined";
        if (value.isCallable()) {
            if (!value.get("isFn").toBoolean()) return "@function";
            auto out = JSValue::object();
            own(out, "fn", encode(value.get("shaderNode")));
            return out;
        }
        if (!value.isObject()) return value;
        if (value.get("isDepthTexture").toBoolean()) return "@depthTexture";
        if (display && value.sameValue(nativeScreenNodeBinding("screenSize"))) return "@screenSize";
        if (display && value.sameValue(nativeScreenNodeBinding("screenCoordinate"))) return "@screenCoordinate";
        if (display && value.get("isTexture").toBoolean()) return "@texture/" + value.get("name").toString();
        if (display && value.get("isVector2").toBoolean()) return array({value.get("x"), value.get("y")});
        if (value.get("isVector3").toBoolean()) return array({value.get("x"), value.get("y"), value.get("z")});
        auto ref = JSValue::object();
        for (std::size_t i = 0; i < seen.size(); ++i) if (value.sameValue(seen[i])) {
            own(ref, "ref", i);
            return ref;
        }
        own(ref, "ref", seen.size());
        seen.push_back(value);
        auto row = JSValue::object(), entries = JSValue::array();
        const auto isArray = value.type() == JSValue::Type::Array;
        const auto isNode = value.get("isNode").toBoolean();
        own(row, "kind", isArray ? JSValue("array") : isNode ? value.get("type") : JSValue("object"));
        own(row, "entries", entries);
        push(objects, row);
        if (isArray) {
            for (unsigned i = 0; i < value.length(); ++i) push(entries, encode(value.get(JSValue(i))));
        } else {
            for (const auto& key : isNode ? nodeFields : value.keys()) {
                if (value.hasOwn(key)) push(entries, array({key, encode(value.get(key))}));
            }
        }
        return ref;
    }

  public:
    explicit Graph(bool display = false, bool sampleMode = false) : display(display) {
        if (display) nodeFields.insert(nodeFields.end(), {"attributeName", "textureNode", "referenceNode", "_value", "readOnly", "indexNode"});
        if (sampleMode) nodeFields.push_back("sampler");
    }
    JSValue operator()(const JSValue& root) {
        auto out = JSValue::object();
        own(out, "root", encode(root));
        own(out, "objects", objects);
        return out;
    }
};

template<typename Predicate>
JSValue find(const JSValue& root, const Predicate& predicate, Args& seen) {
    if (!root.isObject() && !root.isCallable()) return {};
    for (const auto& value : seen) if (root.sameValue(value)) return {};
    seen.push_back(root);
    if (predicate(root)) return root;
    if (root.isCallable()) {
        return find(root.get("shaderNode"), predicate, seen);
    }
    const auto keys = root.get("isNode").toBoolean() ? fields : root.keys();
    for (const auto& key : keys) {
        if (!root.hasOwn(key)) continue;
        const auto found = find(root.get(key), predicate, seen);
        if (!found.isUndefined()) return found;
    }
    return {};
}

template<typename Predicate>
JSValue find(const JSValue& root, const Predicate& predicate, const char* failure) {
    Args seen;
    const auto found = find(root, predicate, seen);
    if (found.isUndefined()) throw std::runtime_error(failure);
    return found;
}

template<typename Callback>
JSValue stacked(const Callback& callback) {
    const auto read = nativeTSLBaseBinding("getCurrentStack");
    const auto write = nativeTSLBaseBinding("setCurrentStack");
    const auto previous = read.call({}, {});
    const auto stack = nativeStackNodeConstructor().construct();
    write.call({}, {stack});
    try {
        const auto value = callback();
        auto out = JSValue::object();
        own(out, "value", value);
        own(out, "nodes", stack.get("nodes"));
        write.call({}, {previous});
        return out;
    } catch (...) {
        write.call({}, {previous});
        throw;
    }
}

bool firstLayoutInput(const JSValue& value, const char* name) {
    const auto layout = value.get("layout");
    if (!layout.isObject()) return false;
    const auto inputs = layout.get("inputs");
    if (!inputs.isObject() || inputs.length() == 0) return false;
    return inputs.get("0").get("name").strictEquals(name);
}

JSValue skybox(bool small) {
    const auto radius = node("float", {small ? 12 : 80});
    const auto height = node("float", {small ? 0.0 : 4.25});
    const auto invocation = getGroundProjectedNormal(radius, height);
    const auto shader = nativeGroundedSkyboxModule().get("getGroundProjectedNormal").get("shaderNode");
    const auto result = stacked([&] { return invoke(shader, "jsFunc")({array({radius, height})}); });
    auto nodes = result.get("nodes");
    auto layers = JSValue::array();
    for (int i = 0; i < 3; ++i) {
        const auto branch = find(nodes, [](const JSValue& item) {
            const auto alternative = item.get("ifNode");
            return alternative.isObject() && alternative.get("jsFunc").isCallable();
        }, "Ground projection conditional missing");
        nodes = stacked([&] { return invoke(branch.get("ifNode"), "jsFunc")(); }).get("nodes");
        push(layers, nodes);
    }
    auto out = JSValue::object();
    own(out, "invocation", invocation);
    own(out, "result", result);
    own(out, "layers", layers);
    return Graph()(out);
}

JSValue raymarch(bool nodeSteps) {
    auto callbacks = JSValue::array();
    const auto steps = nodeSteps ? node("float", {13}) : JSValue(7);
    const auto callback = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto inputs = args[0];
        push(captures[0], inputs);
        invoke(inputs.get("positionRay").get("y"), "addAssign")({inputs.get("stepSize")});
        return {};
    }, {callbacks}, "", 1);
    const auto result = stacked([&] {
        return nativeRaymarchingModule().get("RaymarchingBox").call({}, {steps, callback});
    });
    if (callbacks.length() != 0) throw std::runtime_error("Raymarch callback ran before loop setup");
    const auto loop = find(result.get("nodes"), [](const JSValue& value) {
        return value.get("type").strictEquals("LoopNode");
    }, "Raymarch loop missing");
    const auto body = stacked([&] {
        return invoke(loop.get("params").get("1").get("shaderNode"), "jsFunc")({JSValue::object()});
    });
    if (callbacks.length() != 1) throw std::runtime_error("Raymarch callback count differs");
    const auto slab = find(result.get("nodes"), [](const JSValue& value) {
        return firstLayoutInput(value, "orig");
    }, "Raymarch intersection shader missing");
    const auto hit = stacked([&] {
        auto inputs = JSValue::object();
        own(inputs, "orig", node("vec3", {2, -.5, 1}));
        own(inputs, "dir", node("vec3", {-1, .25, -.125}));
        return invoke(slab, "jsFunc")({inputs});
    });
    auto out = JSValue::object();
    own(out, "result", result);
    own(out, "callbacks", callbacks);
    own(out, "body", body);
    own(out, "hit", hit);
    return Graph()(out);
}

JSValue soft(const JSValue& mode) {
    auto reads = JSValue::array(), params = JSValue::object();
    const std::vector<std::pair<std::string, JSValue>> values{
        {"opacity", node("float", {.75})}, {"distance", node("float", {3.5})},
        {"contrast", 4}, {"viewportDepth", node("float", {.25})}
    };
    for (const auto& [key, value] : values) {
        if (mode.strictEquals("getters")) {
            JSPropertyDescriptor desc;
            desc.getter = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
                const auto key = captures[1];
                push(captures[0], key);
                return key.strictEquals("distance") || key.strictEquals("viewportDepth") ? JSValue{} : captures[2];
            }, {reads, key, value});
            desc.enumerable = true;
            params.defineProperty(key, desc);
        } else {
            own(params, key.c_str(), value);
        }
    }
    const auto result = stacked([&] { return softParticles(mode.strictEquals("default") ? JSValue{} : params); });
    const auto curve = find(result.get("value"), [](const JSValue& value) {
        return firstLayoutInput(value, "input");
    }, "Soft particle contrast curve missing");
    const auto contrast = stacked([&] {
        return invoke(curve, "jsFunc")({array({node("float", {.625}), node("float", {3})})});
    });
    auto out = JSValue::object();
    own(out, "result", result);
    own(out, "reads", reads);
    own(out, "contrast", contrast);
    return Graph()(out);
}

JSValue dotScreenEffect(const JSValue& mode) {
    const auto module = nativeDotScreenNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "dotScreen"})
        throw std::runtime_error("Unexpected DotScreenNode exports");
    const auto ctor = module.get("default"), factory = module.get("dotScreen");
    const auto color = node("vec4", {.18, .39, .74, .61});
    const auto suppliedAngle = node("float", {-.37});
    const auto suppliedScale = node("float", {2.75});
    auto effect = mode.strictEquals("nodes") ? ctor.construct({color, suppliedAngle, suppliedScale}) :
        mode.strictEquals("partial") ? factory.call({}, {color, {}, 0}) : factory.call({}, {color});
    auto output = JSValue::object();
    own(output, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"),
        effect.instanceOf(ctor), effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType")}));
    own(output, "identity", array({effect.get("inputNode").sameValue(color), effect.get("angle").sameValue(suppliedAngle),
        effect.get("scale").sameValue(suppliedScale), ctor.construct({.125}).get("inputNode").strictEquals(.125),
        factory.call({}, {.125}).get("inputNode").sameValue(node("nodeObject", {.125}))}));
    own(output, "angle", effect.get("angle"));
    own(output, "scale", effect.get("scale"));
    own(output, "input", color);
    auto invocation = invoke(effect, "setup")();
    if (mode.strictEquals("changed")) effect.set("inputNode", node("vec4", {.07, .81, .48, .13}));
    const auto result = stacked([&] { return invoke(invocation.get("node").get("shaderNode"), "jsFunc")(); });
    const auto nested = find(result.get("value"), [](const JSValue& candidate) {
        return candidate.get("isShaderCallNodeInternal").toBoolean();
    }, "DotScreenNode pattern call missing");
    if (mode.strictEquals("changed")) {
        effect.set("angle", suppliedAngle);
        effect.set("scale", suppliedScale);
    }
    own(output, "invocation", invocation);
    own(output, "result", result);
    own(output, "pattern", stacked([&] { return invoke(nested.get("shaderNode"), "jsFunc")(); }));
    return Graph(true)(output);
}

JSValue texture(const char* name, const JSValue& uv = {}) {
    auto image = nativeTextureConstructor().construct();
    image.set("name", name);
    return nativeTextureNodeBinding("texture").call({}, {image, uv});
}

JSValue chromaticAberrationEffect(const JSValue& mode) {
    const auto exports = JSValue::array();
    for (const auto& name : nativeChromaticAberrationNodeModule().ownPropertyNames()) push(exports, name);
    const auto ctor = nativeChromaticAberrationNodeConstructor();
    const auto factory = nativeChromaticAberrationNodeBinding("chromaticAberration");
    const auto coord = node("vec2", {.125, .875});
    const auto original = texture("original", mode.strictEquals("default") ? JSValue{} : coord);
    const auto strength = node("float", {-.25});
    const auto center = node("vec2", {.3, .65});
    const auto scale = node("float", {1.75});
    const auto calls = JSValue::array();
    JSValue source = original;
    if (mode.strictEquals("converted")) source = node("vec4", {.18, .39, .74, .61});
    if (mode.strictEquals("pass")) {
        source = JSValue::object();
        own(source, "isPassNode", true);
        own(source, "getTextureNode", JSValue::function([](const JSValue&, const Args&, const Args& captures) {
            push(captures[0], "getTextureNode");
            return captures[1];
        }, {calls, original}, "getTextureNode", 0));
    }
    if (mode.strictEquals("sample") || mode.strictEquals("changed")) {
        auto callback = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            push(captures[0], arg(args, 0));
            return invoke(captures[1], "sample")({arg(args, 0)});
        }, {calls, original}, "", 1);
        source = nativeSampleNodeConstructor().construct({callback, coord});
    }
    JSValue effect;
    if (mode.strictEquals("nodes")) effect = ctor.construct({source, strength, center, scale});
    else if (mode.strictEquals("default")) effect = factory.call({}, {source});
    else if (mode.strictEquals("values"))
        effect = factory.call({}, {source, 0, nativeVector2Constructor().construct({.25, .75}), 0});
    else effect = factory.call({}, {source, {}, center});

    auto selected = effect.get("textureNode");
    const auto missing = ctor.construct({source});
    const auto out = JSValue::object();
    own(out, "exports", exports);
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"),
        effect.get("setup").get("length"), effect.instanceOf(ctor), effect.instanceOf(nativeNodeConstructor()),
        effect.get("nodeType")}));
    own(out, "identity", array({selected.sameValue(source), selected.sameValue(original),
        missing.get("textureNode").sameValue(source), effect.get("strengthNode").sameValue(strength),
        effect.get("centerNode").sameValue(center), effect.get("scaleNode").sameValue(scale)}));
    own(out, "constructorOmissions", array({missing.get("strengthNode"), missing.get("centerNode"), missing.get("scaleNode")}));
    own(out, "coord", coord);
    own(out, "parameters", array({effect.get("strengthNode"), effect.get("centerNode"), effect.get("scaleNode")}));
    own(out, "texture", selected);
    const auto invocation = invoke(effect, "setup")();
    if (mode.strictEquals("changed")) {
        effect.set("textureNode", texture("replacement"));
        selected.set("uvNode", node("vec2", {.25, .5}));
        effect.set("strengthNode", strength);
        effect.set("centerNode", node("vec2", {.4, .5}));
        effect.set("scaleNode", scale);
    }
    own(out, "invocation", invocation);
    const auto outer = invocation.get("node").get("shaderNode");
    const auto output = stacked([&] { return invoke(outer, "jsFunc")(); });
    own(out, "output", output);
    const auto apply = output.get("value").get("node");
    const auto inner = apply.get("shaderNode");
    try {
        own(out, "result", stacked([&] { return invoke(inner, "jsFunc")({apply.get("rawInputs")}); }));
    } catch (const JSTypeError&) {
        if (!mode.strictEquals("default")) throw;
        own(out, "error", "TypeError");
    }
    if (mode.strictEquals("nodes")) {
        own(out, "sources", array({factory.toString(), outer.get("jsFunc").toString(), inner.get("jsFunc").toString()}));
    }
    own(out, "calls", calls);
    return Graph(true)(out);
}

JSValue rgbShiftEffect(const JSValue& mode) {
    const auto module = nativeRGBShiftNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "rgbShift"})
        throw std::runtime_error("Unexpected RGBShiftNode exports");
    const auto ctor = module.get("default"), factory = module.get("rgbShift");
    const auto coord = node("vec2", {.125, .875});
    auto original = texture("original", mode.strictEquals("default") ? JSValue{} : coord);
    const auto amount = node("float", {-.25}), angle = node("float", {.375});
    const auto calls = JSValue::array();
    JSValue source = original;
    if (mode.strictEquals("converted")) source = node("vec4", {.18, .39, .74, .61});
    if (mode.strictEquals("pass")) {
        source = JSValue::object();
        own(source, "isPassNode", true);
        own(source, "getTextureNode", JSValue::function([](const JSValue&, const Args&, const Args& captures) {
            push(captures[0], "getTextureNode");
            return captures[1];
        }, {calls, original}, "", 0));
    }
    if (mode.strictEquals("sample")) {
        const auto callback = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            push(captures[0], arg(args, 0));
            return invoke(captures[1], "sample")({arg(args, 0)});
        }, {calls, original}, "", 1);
        source = nativeSampleNodeConstructor().construct({callback, coord});
    }
    JSValue effect;
    if (mode.strictEquals("nodes")) effect = ctor.construct({source, amount, angle});
    else if (mode.strictEquals("zero")) effect = factory.call({}, {source, 0, {}});
    else effect = factory.call({}, {source});
    const auto selected = effect.get("textureNode");
    auto out = JSValue::object();
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), effect.instanceOf(ctor),
        effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType")}));
    own(out, "identity", array({selected.sameValue(source), selected.sameValue(original),
        ctor.construct({source}).get("textureNode").sameValue(source), effect.get("amount").sameValue(amount),
        effect.get("angle").sameValue(angle)}));
    own(out, "coord", coord);
    own(out, "amount", effect.get("amount"));
    own(out, "angle", effect.get("angle"));
    own(out, "texture", selected);
    const auto invocation = invoke(effect, "setup")();
    if (mode.strictEquals("changed")) {
        effect.set("textureNode", texture("replacement"));
        original.set("uvNode", node("vec2", {.25, .5}));
        effect.set("amount", amount);
        effect.set("angle", angle);
    }
    own(out, "invocation", invocation);
    own(out, "result", stacked([&] { return invoke(invocation.get("node").get("shaderNode"), "jsFunc")(); }));
    own(out, "calls", calls);
    return Graph(true)(out);
}

JSValue sharpenEffect(const JSValue& mode) {
    const auto module = nativeSharpenNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "sharpen"})
        throw std::runtime_error("Unexpected SharpenNode exports");
    const auto ctor = module.get("default"), factory = module.get("sharpen");
    auto original = texture("original", node("vec2", {.125, .875}));
    const auto amount = node("float", {.75}), denoise = node("bool", {true});
    const auto source = mode.strictEquals("converted") ? node("vec4", {.15, .35, .7, .6}) : original;
    auto effect = mode.strictEquals("nodes") ? ctor.construct({source, amount, denoise}) :
        mode.strictEquals("zero") ? factory.call({}, {source, 0, true}) : factory.call({}, {source});
    const auto selected = effect.get("textureNode");
    const auto target = effect.get("_renderTarget"), output = invoke(effect, "getTextureNode")();
    auto out = JSValue::object(), events = JSValue::array();
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), effect.instanceOf(ctor),
        effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType"), effect.get("isSharpenNode"), effect.get("updateBeforeType")}));
    own(out, "target", array({target.get("width"), target.get("height"), target.get("depthBuffer"), target.get("texture").get("type"),
        target.get("texture").get("name"), output.get("isPassTextureNode"), output.get("passNode").sameValue(effect),
        output.get("value").sameValue(target.get("texture")), effect.get("_material").isNull()}));
    own(out, "identity", array({selected.sameValue(source), selected.get("isRTTNode"), ctor.construct({source}).get("textureNode").sameValue(source),
        effect.get("sharpness").sameValue(amount), effect.get("denoise").sameValue(denoise)}));
    own(out, "sharpness", effect.get("sharpness"));
    own(out, "denoise", effect.get("denoise"));
    const auto listen = [&](const JSValue& object, const char* label) {
        invoke(object, "addEventListener")({"dispose", JSValue::function([](const JSValue&, const Args&, const Args& captures) {
            push(captures[0], captures[1]);
            return JSValue{};
        }, {events, label}, "", 0)});
    };
    listen(effect, "node");
    listen(target, "target");
    if (mode.strictEquals("default")) invoke(effect, "dispose")();
    invoke(effect, "setSize")({7, 3});
    invoke(effect, "setSize")({7, 3});
    own(out, "size", array({target.get("width"), target.get("height"), invoke(effect, "getTextureNode")().sameValue(output)}));

    auto properties = JSValue::object(), builder = JSValue::object();
    auto context = JSValue::object();
    own(builder, "getSharedContext", JSValue::function([](const JSValue& self, const Args&, const Args&) {
        return self.get("context");
    }, {}, "", 0));
    own(builder, "getNodeProperties", JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
        if (!arg(args, 0).sameValue(captures[1])) throw std::runtime_error("Unexpected node properties key");
        return captures[0];
    }, {properties, effect}, "", 1));
    own(builder, "context", context);
    const auto firstOutput = invoke(effect, "setup")({builder});
    const auto material = effect.get("_material"), first = material.get("fragmentNode");
    listen(material, "material");
    own(out, "first", array({firstOutput.sameValue(output), properties.get("textureNode").sameValue(selected), material.get("name"),
        material.get("version"), material.get("isNodeMaterial"), material.get("contextNode").get("value").sameValue(context)}));
    if (mode.strictEquals("changed")) {
        effect.set("textureNode", texture("replacement"));
        original.set("value", texture("mutated").get("value"));
        effect.set("sharpness", amount);
        effect.set("denoise", denoise);
        builder.set("context", JSValue::object());
        const auto again = invoke(effect, "setup")({builder});
        const auto next = material.get("fragmentNode");
        own(out, "second", array({again.sameValue(output), effect.get("_material").sameValue(material), next.sameValue(first),
            properties.get("textureNode").sameValue(effect.get("textureNode")), material.get("version"),
            material.get("contextNode").get("value").sameValue(builder.get("context"))}));
        own(out, "secondGraph", stacked([&] { return invoke(next.get("node").get("shaderNode"), "jsFunc")(); }));
    }
    own(out, "firstGraph", stacked([&] { return invoke(first.get("node").get("shaderNode"), "jsFunc")(); }));
    invoke(effect, "dispose")();
    own(out, "events", events);
    return Graph(true, true)(out);
}

JSValue sobelEffect(const JSValue& mode) {
    const auto module = nativeSobelOperatorNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "sobel"})
        throw std::runtime_error("Unexpected SobelOperatorNode exports");
    const auto ctor = module.get("default"), factory = module.get("sobel");
    const auto coord = node("vec2", {.125, .875});
    auto original = texture("original", mode.strictEquals("default") ? JSValue{} : coord);
    const auto setSize = [](const JSValue& textureNode, int width, int height) {
        auto image = JSValue::object();
        own(image, "width", width);
        own(image, "height", height);
        textureNode.get("value").set("image", image);
    };
    setSize(original, 8, 4);
    const auto calls = JSValue::array();
    JSValue source = original;
    if (mode.strictEquals("converted")) source = node("vec4", {.18, .39, .74, .61});
    if (mode.strictEquals("pass")) {
        source = JSValue::object();
        own(source, "isPassNode", true);
        own(source, "getTextureNode", JSValue::function([](const JSValue&, const Args&, const Args& captures) {
            push(captures[0], "getTextureNode");
            return captures[1];
        }, {calls, original}, "", 0));
    }
    if (mode.strictEquals("sample")) {
        auto callback = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            push(captures[0], arg(args, 0));
            return invoke(captures[1], "sample")({arg(args, 0)});
        }, {calls, original}, "", 1);
        source = nativeSampleNodeConstructor().construct({callback, coord});
    }
    auto effect = mode.strictEquals("explicit") ? ctor.construct({source}) : factory.call({}, {source});
    const auto selected = effect.get("textureNode"), uniform = effect.get("_invSize"), value = uniform.get("value");
    const auto currentSize = [&] { return array({value.get("x"), value.get("y")}); };
    auto out = JSValue::object(), sizes = array({currentSize()});
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), effect.instanceOf(ctor),
        effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType"), effect.get("updateBeforeType"),
        effect.get("setup").get("length"), effect.get("updateBefore").get("length")}));
    own(out, "identity", array({selected.sameValue(source), selected.sameValue(original),
        ctor.construct({source}).get("textureNode").sameValue(source), !ctor.construct({source}).get("_invSize").sameValue(uniform)}));
    own(out, "sizes", sizes);
    own(out, "coord", coord);
    own(out, "texture", selected);
    if (mode.strictEquals("sample")) {
        bool threw = false;
        try { invoke(effect, "updateBefore")(); } catch (const JSTypeError&) { threw = true; }
        if (!threw) throw std::runtime_error("updateBefore on a sample without a texture must throw");
    } else {
        push(sizes, invoke(effect, "updateBefore")().isUndefined());
        push(sizes, currentSize());
    }
    const auto invocation = invoke(effect, "setup")();
    if (mode.strictEquals("changed")) {
        effect.set("textureNode", texture("replacement"));
        original.set("uvNode", node("vec2", {.25, .5}));
        setSize(effect.get("textureNode"), 16, 2);
        invoke(effect, "updateBefore")();
        push(sizes, currentSize());
        push(sizes, effect.get("_invSize").sameValue(uniform));
        push(sizes, effect.get("_invSize").get("value").sameValue(value));
        effect.set("_invSize", nativeUniformFactory().call({}, {node("vec2", {.75, .375}).get("value")}));
    }
    own(out, "uniform", effect.get("_invSize"));
    own(out, "invocation", invocation);
    own(out, "result", stacked([&] { return invoke(invocation.get("node").get("shaderNode"), "jsFunc")(); }));
    own(out, "calls", calls);
    return Graph(true)(out);
}

JSValue displayEffect(const std::string& kind, const JSValue& mode) {
    const auto coord = node("vec2", {.125, .875});
    JSValue module;
    Args args;
    if (kind == "circle") {
        module = nativeTSLShapeModule();
        if (mode.strictEquals("partial")) args = {JSValue{}, node("float", {.25})};
        if (mode.strictEquals("explicit")) args = {node("float", {.8}), node("float", {0}), coord};
    } else if (kind == "motionBlur") {
        module = nativeMotionBlurModule();
        args = {texture("source"), node("vec2", {.25, -.125})};
        if (mode.strictEquals("explicit")) args.push_back(node("int", {5}));
    } else if (kind == "boxBlur") {
        module = nativeBoxBlurModule();
        args = {mode.strictEquals("converted") ? node("vec4", {.1, .2, .3, .5}) :
            texture("source", mode.strictEquals("explicit") ? coord : JSValue{})};
        auto options = JSValue::object();
        if (mode.strictEquals("explicit")) {
            own(options, "size", node("int", {2}));
            own(options, "separation", node("int", {3}));
        } else if (mode.strictEquals("premultiplied")) {
            own(options, "premultipliedAlpha", true);
        } else if (mode.strictEquals("zero")) {
            own(options, "size", 0);
            own(options, "separation", -2);
        }
        if (!options.keys().empty()) args.push_back(options);
    } else if (kind == "radialBlur") {
        module = nativeRadialBlurModule();
        args = {mode.strictEquals("converted") ? node("vec4", {.1, .2, .3, .5}) :
            texture("source", mode.strictEquals("explicit") ? coord : JSValue{})};
        auto options = JSValue::object();
        if (mode.strictEquals("explicit")) {
            own(options, "center", node("vec2", {.25, .75}));
            own(options, "weight", node("float", {.7}));
            own(options, "decay", node("float", {.6}));
            own(options, "count", node("int", {5}));
            own(options, "exposure", node("float", {1.25}));
        } else if (mode.strictEquals("premultiplied")) {
            own(options, "count", 4);
            own(options, "premultipliedAlpha", 1);
        } else if (mode.strictEquals("zero")) {
            own(options, "count", 0);
            own(options, "weight", 0);
            own(options, "exposure", 0);
        }
        if (!options.keys().empty()) args.push_back(options);
    } else if (kind == "hashBlur") {
        module = nativeHashBlurModule();
        args = {mode.strictEquals("converted") ? node("vec4", {.1, .2, .3, .5}) :
            texture("source", mode.strictEquals("explicit") ? coord : JSValue{})};
        auto options = JSValue::object();
        if (mode.strictEquals("explicit")) {
            own(options, "repeats", node("float", {6}));
            args.insert(args.end(), {node("float", {.375}), options});
        } else if (mode.strictEquals("premultiplied")) {
            own(options, "repeats", 4);
            own(options, "premultipliedAlpha", true);
            args.insert(args.end(), {JSValue{}, options});
        } else if (mode.strictEquals("zero")) {
            own(options, "repeats", 0);
            own(options, "premultipliedAlpha", false);
            args.insert(args.end(), {node("float", {0}), options});
        }
    } else {
        module = nativeLensDirtModule();
        const auto source = mode.strictEquals("converted") ? node("vec4", {.1, .2, .3, 1}) :
            texture("source", mode.strictEquals("explicit") ? coord : JSValue{});
        args = {source, texture("dirt")};
        if (mode.strictEquals("explicit")) args.push_back(node("float", {.375}));
    }
    if (module.ownPropertyNames() != std::vector<std::string>{kind})
        throw std::runtime_error("Unexpected display addon exports for " + kind);
    const auto fn = module.get(kind);
    const auto invocation = fn.call({}, args);
    const auto result = stacked([&] { return invoke(fn.get("shaderNode"), "jsFunc")({array(args)}); });
    auto out = JSValue::object();
    own(out, "invocation", invocation);
    own(out, "result", result);
    if (kind == "motionBlur" || kind == "hashBlur" || kind == "boxBlur" || kind == "radialBlur") {
        const auto loop = find(result.get("nodes"), [](const JSValue& value) {
            return value.get("type").strictEquals("LoopNode");
        }, "Blur loop missing");
        const auto body = stacked([&] {
            auto index = JSValue::object();
            own(index, "i", node(kind == "hashBlur" ? "float" : "int", {3}));
            return invoke(loop.get("params").get("1").get("shaderNode"), "jsFunc")({index});
        });
        own(out, "body", body);
        if (kind == "radialBlur") {
            const auto noise = find(result.get("nodes"), [](const JSValue& value) {
                const auto layout = value.get("layout");
                return layout.isObject() && layout.get("inputs").get("0").get("name").strictEquals("position");
            }, "Radial blur screen noise missing");
            own(out, "noise", stacked([&] {
                return invoke(noise, "jsFunc")({array({nativeScreenNodeBinding("screenCoordinate")})});
            }));
        }
        if (kind == "boxBlur") {
            const auto inner = find(body.get("nodes"), [](const JSValue& value) {
                return value.get("type").strictEquals("LoopNode");
            }, "Box blur inner loop missing");
            own(out, "sample", stacked([&] {
                auto index = JSValue::object();
                own(index, "j", node("int", {-1}));
                return invoke(inner.get("params").get("1").get("shaderNode"), "jsFunc")({index});
            }));
        }
    }
    return Graph(true)(out);
}

JSValue lut3DEffect(const JSValue& mode) {
    const auto module = nativeLut3DNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "lut3D"})
        throw std::runtime_error("Unexpected Lut3DNode exports");
    const auto ctor = nativeLut3DNodeConstructor();
    const auto factory = nativeLut3DNodeBinding("lut3D");
    const auto base = node("vec4", {.18, .39, .74, .61});
    const auto intensity = node("float", {.375});
    const auto calls = JSValue::array();
    const auto sampled = [&](const char* name) {
        auto texture = nativeData3DTextureConstructor().construct({nullptr, 4, 4, 4});
        texture.set("name", name);
        const auto source = nativeTexture3DNodeBinding("texture3D").call({}, {texture});
        const auto callback = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            auto coord = arg(args, 0);
            push(captures[0], array({captures[1], coord}));
            return invoke(captures[2], "sample")({coord});
        }, {calls, name, source}, "", 1);
        return nativeSampleNodeConstructor().construct({callback});
    };
    const auto lut = sampled("lut");
    Args args{base, lut, 4, intensity};
    const bool raw = mode.strictEquals("raw");
    const bool changed = mode.strictEquals("changed");
    if (raw || mode.strictEquals("numeric")) args[3] = 0.0;
    auto effect = raw ? ctor.construct(args) : factory.call({}, args);
    const auto setup = effect.get("setup");
    const auto out = JSValue::object();
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), setup.get("length"),
        effect.instanceOf(ctor), effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType")}));
    own(out, "properties", array({effect.get("inputNode"), effect.get("lutNode"), effect.get("size"), effect.get("intensityNode")}));
    own(out, "identity", array({effect.get("inputNode").sameValue(base), effect.get("lutNode").sameValue(lut),
        effect.get("intensityNode").sameValue(intensity)}));

    const auto reads = JSValue::array();
    auto values = JSValue::object();
    if (changed) {
        for (const auto* key : {"inputNode", "lutNode", "size", "intensityNode"}) {
            own(values, key, effect.get(key));
            JSPropertyDescriptor desc;
            desc.configurable = true;
            desc.getter = JSValue::function([](const JSValue&, const Args&, const Args& captures) {
                push(captures[0], captures[2]);
                return captures[1].get(captures[2]);
            }, {reads, values, key}, "", 0);
            effect.defineProperty(key, desc);
        }
    }
    const auto invocation = setup.call(effect);
    if (changed) {
        values.set("inputNode", node("vec4", {.62, .23, .48, .19}));
        values.set("lutNode", sampled("replacement"));
        values.set("size", nativeUniformFactory().call({}, {8}));
        values.set("intensityNode", node("float", {.875}));
    }
    const auto shader = invocation.get("node").get("shaderNode");
    own(out, "invocation", invocation);
    own(out, "result", stacked([&] { return invoke(shader, "jsFunc")(); }));
    own(out, "calls", calls);
    own(out, "reads", reads);
    if (changed) own(out, "argumentsAfterSetup", values);
    return Graph(true)(out);
}

JSValue filmEffect(const JSValue& mode) {
    const auto module = nativeFilmNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "film"})
        throw std::runtime_error("Unexpected FilmNode exports");
    const auto ctor = nativeFilmNodeConstructor();
    const auto factory = nativeFilmNodeBinding("film");
    const auto input = node("vec4", {.18, .39, .74, .61});
    const auto intensity = node("float", {.375});
    const auto uv = node("vec2", {.25, .875});
    const bool defaults = mode.strictEquals("default");
    const bool raw = mode.strictEquals("raw");
    const bool numeric = mode.strictEquals("numeric");
    const bool changed = mode.strictEquals("changed");
    Args args{input, intensity, uv};
    if (defaults) args.resize(1);
    if (raw) args = {input, JSValue(), false};
    if (numeric) args[1] = 0.0;
    auto effect = raw || mode.strictEquals("nodes") ? ctor.construct(args) : factory.call({}, args);
    const auto out = JSValue::object();
    const auto setup = effect.get("setup");
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), setup.get("length"),
        effect.instanceOf(ctor), effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType")}));
    own(out, "properties", array({effect.get("inputNode"), effect.get("intensityNode"), effect.get("uvNode")}));
    own(out, "identity", array({effect.get("inputNode").sameValue(input), effect.get("intensityNode").sameValue(intensity),
        effect.get("uvNode").sameValue(uv)}));

    const auto reads = JSValue::array();
    auto values = JSValue::object();
    if (changed) {
        for (const auto* key : {"inputNode", "intensityNode", "uvNode"}) {
            own(values, key, effect.get(key));
            JSPropertyDescriptor desc;
            desc.configurable = true;
            desc.getter = JSValue::function([](const JSValue&, const Args&, const Args& captures) {
                push(captures[0], captures[2]);
                return captures[1].get(captures[2]);
            }, {reads, values, key}, "", 0);
            effect.defineProperty(key, desc);
        }
    }
    const auto invocation = setup.call(effect);
    if (changed) {
        values.set("inputNode", node("vec4", {.62, .23, .48, .19}));
        values.set("intensityNode", node("float", {.875}));
        values.set("uvNode", node("vec2", {.5, .375}));
    }
    const auto shader = invocation.get("node").get("shaderNode");
    own(out, "invocation", invocation);
    own(out, "result", stacked([&] { return invoke(shader, "jsFunc")(); }));
    own(out, "reads", reads);
    if (changed) own(out, "argumentsAfterSetup", values);
    return Graph(true)(out);
}

JSValue transitionEffect(const JSValue& mode) {
    const auto module = nativeTransitionNodeModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"default", "transition"})
        throw std::runtime_error("Unexpected TransitionNode exports");
    const auto ctor = nativeTransitionNodeConstructor();
    const auto factory = nativeTransitionNodeBinding("transition");
    const auto coordA = node("vec2", {.125, .875});
    const auto coordMask = node("vec2", {.3, .65});
    const auto newCoordA = node("vec2", {.25, .5});
    const auto newCoordMask = node("vec2", {.75, .5});
    const auto ratio = node("float", {.375});
    const auto threshold = node("float", {.25});
    const auto useTexture = node("int", {1});
    const auto calls = JSValue::array();
    const auto sampled = [&](const char* name, const JSValue& coord) {
        const auto source = texture(name);
        const auto callback = JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
            push(captures[0], array({captures[1], arg(args, 0)}));
            return invoke(captures[2], "sample")({arg(args, 0)});
        }, {calls, name, source}, "", 1);
        return nativeSampleNodeConstructor().construct({callback, coord});
    };
    const auto a = sampled("a", coordA);
    const auto b = sampled("b", {});
    const auto mask = sampled("mask", coordMask);
    Args args{a, b, mask, ratio, threshold, useTexture};
    if (mode.strictEquals("converted")) {
        args[0] = node("vec4", {.18, .39, .74, .61});
        const auto pass = [&](const char* name, const JSValue& input) {
            const auto value = JSValue::object();
            own(value, "isPassNode", true);
            own(value, "getTextureNode", JSValue::function([](const JSValue&, const Args&, const Args& captures) {
                push(captures[0], captures[1]);
                return captures[2];
            }, {calls, name, input}, "getTextureNode", 0));
            return value;
        };
        args[1] = pass("b pass", b);
        args[2] = pass("mask pass", mask);
    } else if (mode.strictEquals("numeric")) {
        args[3] = 0.0;
        args[4] = 0.0;
        args[5] = 0;
    } else if (mode.strictEquals("omitted")) {
        args.resize(3);
    }
    JSValue effect = mode.strictEquals("nodes") ? ctor.construct(args) : factory.call({}, args);
    auto selectedA = effect.get("textureNodeA");
    auto selectedMask = effect.get("mixTextureNode");
    const auto out = JSValue::object();
    own(out, "classInfo", array({ctor.get("type"), ctor.get("length"), factory.get("length"), effect.get("setup").get("length"),
        effect.instanceOf(ctor), effect.instanceOf(nativeNodeConstructor()), effect.get("nodeType")}));
    own(out, "identity", array({selectedA.sameValue(a), effect.get("textureNodeB").sameValue(b), selectedMask.sameValue(mask),
        effect.get("mixRatioNode").sameValue(ratio), effect.get("thresholdNode").sameValue(threshold),
        effect.get("useTextureNode").sameValue(useTexture)}));
    own(out, "coordinates", array({coordA, coordMask, newCoordA, newCoordMask}));
    own(out, "textures", array({selectedA, effect.get("textureNodeB"), selectedMask}));
    own(out, "parameters", array({effect.get("mixRatioNode"), effect.get("thresholdNode"), effect.get("useTextureNode")}));
    const auto invocation = invoke(effect, "setup")();
    own(out, "invocation", invocation);
    const auto outer = invocation.get("node").get("shaderNode");
    if (mode.strictEquals("changed")) {
        effect.set("textureNodeA", texture("replacement A"));
        effect.set("textureNodeB", texture("replacement B"));
        effect.set("mixTextureNode", texture("replacement mask"));
        effect.set("mixRatioNode", node("float", {.875}));
        effect.set("thresholdNode", node("float", {.125}));
        effect.set("useTextureNode", node("int", {0}));
        selectedA.set("uvNode", newCoordA);
    }
    JSValue output;
    try {
        output = stacked([&] { return invoke(outer, "jsFunc")(); });
    } catch (const JSTypeError&) {
        if (!mode.strictEquals("omitted")) throw;
        own(out, "error", "TypeError");
        own(out, "calls", calls);
        return Graph(true)(out);
    }
    own(out, "output", output);
    own(out, "callsBeforeBranches", calls.length());
    const auto condition = find(output.get("nodes"), [](const JSValue& value) {
        return value.get("type").strictEquals("ConditionalNode");
    }, "Transition branches missing");
    if (mode.strictEquals("changed")) selectedMask.set("uvNode", newCoordMask);
    const auto ifBody = condition.get("ifNode");
    const auto elseBody = condition.get("elseNode");
    own(out, "masked", stacked([&] { return invoke(ifBody, "jsFunc")(); }));
    own(out, "linear", stacked([&] { return invoke(elseBody, "jsFunc")(); }));
    if (mode.strictEquals("nodes")) {
        const auto raw = ctor.construct({a, b, mask, 0, 0, 0});
        own(out, "rawParameters", array({raw.get("mixRatioNode"), raw.get("thresholdNode"), raw.get("useTextureNode")}));
        own(out, "sources", array({factory.toString(), outer.get("jsFunc").toString(),
            ifBody.get("jsFunc").toString(), elseBody.get("jsFunc").toString()}));
    }
    own(out, "calls", calls);
    return Graph(true)(out);
}

JSValue crtEffect(const std::string& kind, const JSValue& mode) {
    const auto module = nativeTSLCRTModule();
    if (module.ownPropertyNames() != std::vector<std::string>{"barrelMask", "barrelUV", "colorBleeding", "scanlines", "vignette"})
        throw std::runtime_error("Unexpected CRT exports");
    const auto fn = module.get(kind);
    const auto body = fn.get("shaderNode").get("jsFunc");
    const auto coord = node("vec2", {.125, .875});
    const auto color = node("vec3", {.2, .4, .6});
    auto calls = JSValue::array();
    const bool defaults = mode.strictEquals("default");
    const bool zero = mode.strictEquals("zero");
    Args args;
    if (kind == "barrelUV") {
        if (defaults) args = {JSValue{}};
        else args = {zero ? JSValue(0) : node("float", {.275}), coord};
    } else if (kind == "barrelMask") {
        const auto input = mode.strictEquals("edge") ? node("vec2", {0, 1}) :
            mode.strictEquals("outside") ? node("vec2", {-0.03125, 1.0625}) : coord;
        args = {input};
    } else if (kind == "colorBleeding") {
        const auto input = texture("crt-source", coord);
        auto source = input;
        if (mode.strictEquals("converted")) source = color;
        if (mode.strictEquals("pass")) {
            source = JSValue::object();
            own(source, "isPassNode", true);
            own(source, "getTextureNode", JSValue::function([](const JSValue& self, const Args&, const Args& captures) {
                push(captures[0], self.get("isPassNode"));
                return captures[1];
            }, {calls, input}, "getTextureNode", 0));
        }
        if (mode.strictEquals("sample")) {
            source = nativeSampleNodeConstructor().construct({JSValue::function([](const JSValue&, const Args& args, const Args& captures) {
                const auto uv = arg(args, 0);
                push(captures[0], uv);
                return invoke(captures[1], "sample")({uv});
            }, {calls, input}, "", 1), coord});
        }
        args = {source};
        if (zero) args.push_back(0);
        if (mode.strictEquals("explicit")) args.push_back(node("float", {.125}));
    } else if (kind == "scanlines") {
        args = {color};
        if (!defaults) args = {color, zero ? JSValue(0) : node("float", {.625}), 8, .375, coord};
    } else {
        args = {color};
        if (!defaults) args = {color, zero ? JSValue(0) : node("float", {.75}), .625, coord};
    }

    auto out = JSValue::object();
    own(out, "metadata", array({fn.get("length"), fn.get("isFn"), body.get("length"), body.toString()}));
    own(out, "invocation", fn.call({}, args));
    const auto wrap = nativeTSLBaseBinding("nodeObject");
    for (auto& value : args) value = wrap.call({}, {value});
    const auto result = stacked([&] { return body.call({}, {array(args)}); });
    own(out, "result", result);
    own(out, "calls", calls);
    if (mode.strictEquals("pass") && (calls.length() != 1 || !calls.get(JSValue(0)).strictEquals(true)))
        throw std::runtime_error("CRT must call pass.getTextureNode once with the original receiver");
    if (mode.strictEquals("sample") && calls.length() != 4) throw std::runtime_error("CRT must sample four screen coordinates");
    if (kind == "vignette") {
        const auto call = find(result, [](const JSValue& value) {
            return value.get("rawInputs").type() == JSValue::Type::Array && value.get("shaderNode").get("jsFunc").isCallable();
        }, "CRT vignette must use Shape.circle");
        own(out, "circle", stacked([&] { return invoke(call.get("shaderNode"), "jsFunc")({call.get("rawInputs")}); }));
    }
    return Graph(true, true)(out);
}
JSValue evaluate(const JSValue& request) {
    const auto kind = request.get("kind");
    const auto mode = request.get("mode");
    if (kind.strictEquals("skybox")) return skybox(mode.strictEquals("small"));
    if (kind.strictEquals("raymarch")) return raymarch(mode.strictEquals("node"));
    if (kind.strictEquals("soft")) return soft(mode);
    if (kind.strictEquals("dotScreen")) return dotScreenEffect(mode);
    if (kind.strictEquals("rgbShift")) return rgbShiftEffect(mode);
    if (kind.strictEquals("chromaticAberration")) return chromaticAberrationEffect(mode);
    if (kind.strictEquals("sobel")) return sobelEffect(mode);
    if (kind.strictEquals("sharpen")) return sharpenEffect(mode);
    if (kind.strictEquals("film")) return filmEffect(mode);
    if (kind.strictEquals("lut3D")) return lut3DEffect(mode);
    if (kind.strictEquals("barrelMask") || kind.strictEquals("barrelUV") || kind.strictEquals("colorBleeding") ||
        kind.strictEquals("scanlines") || kind.strictEquals("vignette")) return crtEffect(kind.toString(), mode);
    if (kind.strictEquals("transition")) return transitionEffect(mode);
    if (kind.strictEquals("circle") || kind.strictEquals("motionBlur") || kind.strictEquals("lensDirt") ||
        kind.strictEquals("hashBlur") || kind.strictEquals("boxBlur") || kind.strictEquals("radialBlur"))
        return displayEffect(kind.toString(), mode);
    throw std::runtime_error("Unknown TSL addon scenario");
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        const auto cases = Animation_detail::parseJSON(input);
        auto out = JSValue::array();
        for (unsigned i = 0; i < cases.length(); ++i) {
            const auto request = cases.get(JSValue(i));
            try {
                push(out, evaluate(request));
            } catch (const std::exception& error) {
                std::cerr << request.get("kind").toString() << '/' << request.get("mode").toString()
                          << ": " << error.what() << '\n';
                return 1;
            }
        }
        std::cout << out.toJSON()->dump();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
