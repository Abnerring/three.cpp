#include "nodes/core/OutputStructNode.h"

#include "nodes/tsl/TSLCore.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue outputStructMethod(const JSValue& node, const Args& args, const Args& captures) {
    if (captures[0].strictEquals("isCacheable")) return false;
    if (captures[0].strictEquals("generateNodeType")) return OutputStructNode::kNodeType;

    const auto builder = arg(args, 0);
    auto data = invoke(builder, "getDataFromNode")({node});
    auto layout = data.get("membersLayout");
    if (layout.isUndefined()) {
        const auto members = node.get("members");
        layout = JSValue::array();
        for (std::uint32_t i = 0; i < members.length(); ++i) {
            auto entry = JSValue::object();
            entry.set("name", OutputStructNode::memberName(i));
            entry.set("type", invoke(members.get(JSValue(i)), "getNodeType")({builder}));
            entry.set("index", double(i));
            invoke(layout, "push")({entry});
        }
        data.set("membersLayout", layout);
        data.set("structType", invoke(builder, "getOutputStructTypeFromNode")({node, layout}));
    }

    const auto property = invoke(builder, "getOutputStructName")();
    const auto members = node.get("members");
    for (std::uint32_t i = 0; i < members.length(); ++i) {
        const auto index = JSValue(i);
        const auto snippet = invoke(members.get(index), "build")({builder, layout.get(index).get("type")});
        invoke(builder, "addLineFlowCode")({OutputStructNode::memberLine(property.toString(), i, snippet.toString()), node});
    }
    return property;
}
}

JSValue nativeOutputStructNodeConstructor() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto value = weak.lock(); value && value->isConstructible()) return *value;
    const auto constructor = makeConstructor("OutputStructNode", 0,
        +[](const JSValue& newTarget, const Args& args, const Args& captures) -> JSValue {
            auto node = superConstruct(newTarget, captures);
            auto members = JSValue::array();
            for (const auto& member : args) invoke(members, "push")({member});
            node.set("members", members);
            node.set("isOutputStructNode", true);
            return node;
        }, {{"isCacheable", 0}, {"generateNodeType", 0}, {"generate", 1}}, outputStructMethod);
    weak = JSWeakValue(constructor);
    return constructor;
}

JSValue nativeOutputStructNodeModule() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto value = weak.lock(); value && value->isObject()) return *value;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "OutputStructNode module");
    const auto constructor = nativeOutputStructNodeConstructor();
    auto module = JSValue::object(nullptr);
    own(module, "default", constructor);
    own(module, "outputStruct", nativeTSLCoreBinding("nodeProxy").call({}, {constructor}));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeOutputStructNodeBinding(const std::string& name) {
    return nativeOutputStructNodeModule().get(name);
}

std::string OutputStructNode::memberName(int index) {
    // Positional names: m nought, m one, and so on.
    return "m" + std::to_string(index);
}

std::string OutputStructNode::structPrefix(const std::string& propertyName) {
    // A name that is there takes a dot after it; an empty one gives nothing rather than a dot.
    return propertyName.empty() ? std::string() : propertyName + ".";
}

std::string OutputStructNode::memberLine(const std::string& propertyName, int index,
                                         const std::string& snippet) {
    return structPrefix(propertyName) + memberName(index) + " = " + snippet;
}

std::string OutputStructNode::generateAnswer(const std::string& propertyName) {
    return propertyName;
}

bool OutputStructNode::layoutIsCached() {
    return true;
}

bool OutputStructNode::isCacheable() {
    return false;
}
