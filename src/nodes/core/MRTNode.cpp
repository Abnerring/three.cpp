#include "nodes/core/MRTNode.h"


#include "../../constants.h"
#include "math/Color.h"
#include "nodes/core/OutputStructNode.h"
#include "nodes/tsl/TSLCore.h"
#include "nodes/utils/UtilityNodeRuntime.h"

#include <unordered_set>

namespace {
using namespace UtilityNodeRuntime;

int getTextureIndex(const JSValue& textures, const JSValue& name) {
    for (int i = 0; i < textures.get("length").toNumber(); ++i)
        if (textures.get(JSValue(i)).get("name").strictEquals(name)) return i;
    return -1;
}

// All MRT nodes in a heap share the two default blend settings.
JSValue defaultBlendMode(int blending) {
    auto mode = JSValue::object();
    mode.set("blending", blending);
    mode.set("blendSrc", SrcAlphaFactor);
    mode.set("blendDst", OneMinusSrcAlphaFactor);
    mode.set("blendEquation", AddEquation);
    mode.set("blendSrcAlpha", nullptr);
    mode.set("blendDstAlpha", nullptr);
    mode.set("blendEquationAlpha", nullptr);
    mode.set("premultiplyAlpha", false);
    return mode;
}

void spreadInto(JSValue target, const JSValue& value) {
    if (value.isNull() || value.isUndefined()) return;
    const auto source = value.toObject();
    for (const auto& key : source.ownPropertyKeys()) {
        const auto field = source.getOwnPropertyDescriptor(key);
        if (field && field->enumerable.value_or(false)) {
            JSPropertyDescriptor copy;
            copy.value = source.get(key);
            copy.writable = copy.enumerable = copy.configurable = true;
            target.defineProperty(key, copy);
        }
    }
}

JSValue mergedDictionary(const JSValue& left, const JSValue& right, const char* field) {
    auto result = JSValue::object();
    spreadInto(result, left.get(field));
    spreadInto(result, right.get(field));
    return result;
}

JSValue setup(JSValue node, const JSValue& builder, const JSValue& basePrototype) {
    const auto outputs = node.get("outputNodes");
    const auto target = invoke(builder.get("renderer"), "getRenderTarget")();
    auto members = JSValue::array();
    const auto textures = target.get("textures");

    if (!outputs.isNull() && !outputs.isUndefined()) {
        const auto object = outputs.toObject();
        std::unordered_set<std::string> visited;
        std::vector<std::string> names;
        for (auto level = object; !level.isNull(); level = level.getPrototype()) {
            for (const auto& name : level.ownPropertyNames()) {
                const auto field = level.getOwnPropertyDescriptor(name);
                if (field && visited.insert(name).second && field->enumerable.value_or(false))
                    names.push_back(name);
            }
        }

        for (const auto& name : names) {
            if (!object.has(name)) continue;
            const auto index = getTextureIndex(textures, name);
            if (index < 0) continue;
            const auto type = invoke(builder, "getOutputType")({index});
            const auto converted = invoke(outputs.get(name), "convert")({type});
            members.set(JSValue(index), converted);
        }
    }

    node.set("members", members);
    return basePrototype.get("setup", node).call(node, {builder});
}

JSValue mrtMethod(const JSValue& receiver, const Args& args, const Args& captures) {
    auto node = receiver;
    const auto& method = captures[0].string();
    const auto value = arg(args, 0);

    if (method == "setup") return setup(node, value, captures[1]);
    if (method == "get" || method == "has") {
        const auto output = node.get("outputNodes").get(value);
        return method == "has" ? JSValue(!output.isUndefined()) : output;
    }
    if (method == "merge") {
        const auto outputs = mergedDictionary(node, value, "outputNodes");
        const auto blends = mergedDictionary(node, value, "blendModes");
        const auto colors = mergedDictionary(node, value, "clearColors");
        auto merged = nativeMRTNodeBinding("mrt").call({}, {outputs});
        merged.set("blendModes", blends);
        merged.set("clearColors", colors);
        return merged;
    }
    if (method == "setBlendMode") {
        auto blends = node.get("blendModes");
        blends.set(value, arg(args, 1));
        return node;
    }
    if (method == "getBlendMode") {
        const auto blend = node.get("blendModes").get(value);
        return blend.toBoolean() ? blend : captures[2];
    }
    auto colors = node.get("clearColors");
    auto color = colors.get(value);
    if (method == "getClearColor") return color.toBoolean() ? color : JSValue(nullptr);
    if (method == "setClearColor") {
        if (!color.toBoolean()) {
            color = nativeColorConstructor().construct();
            colors.set(value, color);
        }
        invoke(color, "set")({arg(args, 1)});
        color.set("a", arg(args, 2, 1));
        return node;
    }
    throw std::logic_error("Unknown MRTNode method: " + method);
}
}

JSValue nativeMRTNodeConstructor() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto value = weak.lock(); value && value->isConstructible()) return *value;

    const auto base = nativeOutputStructNodeConstructor();
    const auto noBlending = defaultBlendMode(NoBlending);
    const auto materialBlending = defaultBlendMode(MaterialBlending);
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            auto node = superConstruct(target, captures);
            node.set("outputNodes", arg(args, 0));
            auto blends = JSValue::object();
            blends.set("output", captures[1]);
            node.set("blendModes", blends);
            node.set("clearColors", JSValue::object());
            node.set("isMRTNode", true);
            return node;
        }, {holder, materialBlending}, MRTNode::kTypeName, 1);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    const auto basePrototype = base.get("prototype");
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(basePrototype);

    JSPropertyDescriptor type;
    type.getter = JSValue::function(
        +[](const JSValue&, const Args&, const Args&) -> JSValue { return MRTNode::kTypeName; },
        {}, "get type", 0);
    type.configurable = true;
    constructor.defineProperty("type", type);
    for (const auto& [name, arity] : std::initializer_list<std::pair<const char*, unsigned>>{
             {"setBlendMode", 2}, {"getBlendMode", 1}, {"setClearColor", 2}, {"getClearColor", 1},
             {"has", 1}, {"get", 1}, {"merge", 1}, {"setup", 1}}) {
        JSPropertyDescriptor descriptor;
        descriptor.value = JSValue::function(mrtMethod, {name, basePrototype, noBlending}, name, arity);
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    }

    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}

JSValue nativeMRTNodeModule() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto value = weak.lock(); value && value->isObject()) return *value;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "MRTNode module");

    const auto constructor = nativeMRTNodeConstructor();
    auto module = JSValue::object(nullptr);
    own(module, "default", constructor);
    own(module, "getTextureIndex", JSValue::function(
        +[](const JSValue&, const Args& args, const Args&) -> JSValue {
            return getTextureIndex(arg(args, 0), arg(args, 1));
        }, {}, "getTextureIndex", 2));
    own(module, "mrt", nativeTSLCoreBinding("nodeProxy").call({}, {constructor}));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeMRTNodeBinding(const std::string& name) {
    return nativeMRTNodeModule().get(name);
}

int MRTNode::textureIndex(const std::vector<std::string>& textureNames, const std::string& name) {
    for (std::size_t i = 0; i < textureNames.size(); ++i) {
        if (textureNames[i] == name) return static_cast<int>(i);
    }
    // The array idiom for a miss.
    return -1;
}

std::string MRTNode::blendMode(bool outputWasGiven, bool nameWasSet,
                               const std::string& givenMode) {
    // A name that was set uses its own mode.
    if (nameWasSet) return givenMode;
    // The output name has a default of its own; every other name falls back to no blending.
    if (outputWasGiven) return kMaterialBlending;
    return kNoBlending;
}

bool MRTNode::skipsUnusedOutput() {
    return true;
}

bool MRTNode::membersArePlacedByIndex() {
    return true;
}

bool MRTNode::leavesGaps(bool declaresSecondOnly) {
    // Declaring only the second output places it at index one, so index nought is absent.
    return declaresSecondOnly;
}

bool MRTNode::argumentWinsOnConflict() {
    return true;
}

bool MRTNode::isCacheable() {
    return false;
}
