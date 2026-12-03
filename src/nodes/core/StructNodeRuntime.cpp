#include "nodes/core/NodeUtils.h"
#include "nodes/core/StructNode.h"
#include "nodes/core/StructTypeNode.h"
#include "nodes/tsl/TSLCore.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {
using namespace UtilityNodeRuntime;

JSValue makeMembersLayout(const JSValue& members) {
    const auto object = members.toObject();
    std::vector<std::pair<std::string, JSValue>> entries;
    for (const auto& key : object.ownPropertyNames()) {
        const auto descriptor = object.getOwnPropertyDescriptor(key);
        if (descriptor && descriptor->enumerable.value_or(false))
            entries.emplace_back(key, object.get(key));
    }
    auto layout = JSValue::array();
    for (const auto& [key, value] : entries) {
        const bool bare = value.type() == JSValue::Type::String;
        auto member = JSValue::object();
        own(member, "name", key);
        own(member, "type", bare ? value : value.get("type"));
        const auto atomic = bare ? JSValue(false) : value.get("atomic");
        own(member, "atomic", atomic.toBoolean() ? atomic : JSValue(false));
        invoke(layout, "push")({member});
    }
    return layout;
}

template<class Predicate> JSValue findElement(const JSValue& array, Predicate match) {
    const auto length = array.length();
    for (std::size_t i = 0; i < length; ++i) {
        const auto element = array.get(JSValue(static_cast<double>(i)));
        if (match(element))
            return element;
    }
    return {};
}

JSValue typeMethod(const JSValue& self, const Args& args, const Args& captures) {
    const auto& method = captures[0].string();
    if (method == "isCacheable")
        return false;
    if (method == "generate")
        return invoke(self, "getNodeType")({arg(args, 0)});
    const auto layout = self.get("membersLayout");
    if (method == "getLength") {
        double offset = 0, maxAlignment = 1;
        each(layout, [&](const JSValue& member) {
            const auto type = member.get("type");
            const double size =
                nativeNodeUtilsBinding("getMemoryLengthFromType").call({}, {type}).toNumber();
            const double alignment =
                nativeNodeUtilsBinding("getAlignmentFromType").call({}, {type}).toNumber();
            maxAlignment = std::isnan(alignment) ? alignment : std::max(maxAlignment, alignment);
            const double overhang = std::fmod(std::fmod(offset, maxAlignment), alignment);
            if (overhang != 0)
                offset += alignment - overhang;
            offset += size;
        });
        return std::ceil(offset / maxAlignment) * maxAlignment;
    }
    if (method == "getMemberType") {
        const auto name = arg(args, 1);
        const auto member = findElement(layout, [&](const JSValue& item) {
            return item.get("name").strictEquals(name);
        });
        return member.toBoolean() ? member.get("type") : JSValue("void");
    }
    const auto builder = arg(args, 0);
    const auto type = invoke(builder, "getStructTypeFromNode")({self, layout, self.get("name")});
    if (method == "generateNodeType")
        return type.get("name");
    invoke(builder, "addInclude")({self});
    return {};
}

JSValue structMethod(const JSValue& self, const Args& args, const Args& captures) {
    const auto& method = captures[0].string();
    const auto builder = arg(args, 0);
    if (method == "isCacheable")
        return false;
    if (method == "generateNodeType")
        return invoke(self.get("structTypeNode"), "getNodeType")({builder});
    if (method == "getMemberType")
        return invoke(self.get("structTypeNode"), "getMemberType")(args);
    if (method == "_getChildren") {
        const auto children = captures[1].getPrototype().get("_getChildren", self).call(self);
        const auto typeProperty = findElement(children, [&](const JSValue& child) {
            return child.get("childNode").strictEquals(self.get("structTypeNode"));
        });
        invoke(children, "splice")({invoke(children, "indexOf")({typeProperty}), 1});
        invoke(children, "push")({typeProperty});
        return children;
    }
    const auto variable = invoke(builder, "getVarFromNode")({self});
    const auto type = variable.get("type");
    const auto name = invoke(builder, "getPropertyName")({variable}).toString();
    const auto expression = invoke(builder, "generateStruct")(
        {type, self.get("structTypeNode").get("membersLayout"), self.get("values")});
    invoke(builder, "addLineFlowCode")({name + " = " + expression.toString(), self});
    return variable.get("name");
}

JSValue structInstance(const JSValue&, const Args& args, const Args& captures) {
    JSValue values = nullptr;
    if (!args.empty()) {
        const auto params = JSValue::array();
        for (const auto& arg : args)
            invoke(params, "push")({arg});
        if (nativeNodeUtilsBinding("isArrayAsParameter").call({}, {params}).toBoolean()) {
            values = JSValue::object();
            const auto keys = captures[1].toObject().keys();
            for (size_t i = 0; i < args.size(); ++i)
                values.set(i < keys.size() ? JSValue(keys[i]) : JSValue{},
                           nativeTSLCoreBinding("nodeObject").call({}, {args[i]}));
        } else {
            values = args[0];
        }
    }
    return nativeStructNodeConstructor().construct({captures[0], values});
}
} // namespace

JSValue nativeStructTypeNodeConstructor() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto ctor = weak.lock(); ctor && ctor->isConstructible())
        return *ctor;
    const auto ctor = makeConstructor(
        "StructTypeNode", 1,
        [](const JSValue& target, const Args& args, const Args& captures) {
            auto self = superConstruct(target, captures, {"struct"});
            self.set("membersLayout", makeMembersLayout(arg(args, 0)));
            self.set("name", arg(args, 1, nullptr));
            self.set("isStructTypeNode", true);
            return self;
        },
        {{"isCacheable", 0},
         {"getLength", 0},
         {"getMemberType", 2},
         {"generateNodeType", 1},
         {"setup", 1},
         {"generate", 1}},
        typeMethod);
    weak = JSWeakValue(ctor);
    return ctor;
}

JSValue nativeStructNodeConstructor() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto ctor = weak.lock(); ctor && ctor->isConstructible())
        return *ctor;
    const auto ctor = makeConstructor(
        "StructNode", 2,
        [](const JSValue& target, const Args& args, const Args& captures) {
            auto self = superConstruct(target, captures, {"vec3"});
            self.set("structTypeNode", arg(args, 0));
            self.set("values", arg(args, 1));
            self.set("isStructNode", true);
            return self;
        },
        {{"isCacheable", 0},
         {"generateNodeType", 1},
         {"getMemberType", 2},
         {"_getChildren", 0},
         {"generate", 1}},
        structMethod);
    weak = JSWeakValue(ctor);
    return ctor;
}

JSValue nativeStructNodeModule() {
    using namespace UtilityNodeRuntime;
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject())
        return *module;
    auto module = JSValue::object();
    own(module, "default", nativeStructNodeConstructor());
    own(module, "struct",
        JSValue::function(
            [](const JSValue&, const Args& args, const Args&) {
                const auto layout = arg(args, 0);
                const auto type =
                    nativeStructTypeNodeConstructor().construct({layout, arg(args, 1, nullptr)});
                return nativeTSLCoreBinding("nodeProxyConstructor")
                    .call({},
                          {JSValue::function(structInstance, {type, layout}, "struct", 0), type});
            },
            {}, "struct", 1));
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeStructFactory() {
    return nativeStructNodeModule().get("struct");
}
