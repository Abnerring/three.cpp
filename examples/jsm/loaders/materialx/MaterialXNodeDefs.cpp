#include "loaders/materialx/MaterialXNodeDefs.h"
#include "loaders/materialx/MaterialXNodeInterfaceRegistry.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"

namespace MaterialXNodeDefs {
namespace {
using Args = std::vector<JSValue>;
using Entry = std::pair<JSValue, JSValue>;

std::vector<Entry> entries(const JSValue& source) {
    const auto object = source.toObject();
    std::vector<Entry> result;
    for (const auto& key : object.ownPropertyKeys()) {
        if (key.isSymbol()) continue;
        const auto descriptor = object.getOwnPropertyDescriptor(key);
        if (descriptor && descriptor->enumerable.value_or(false)) result.emplace_back(key, object.get(key));
    }
    return result;
}

JSValue withName(const JSValue& name, const JSValue& definition) {
    auto result = JSValue::object();
    result.set("name", name);
    const auto object = definition.toObject();
    for (const auto& key : object.ownPropertyKeys()) {
        const auto property = object.getOwnPropertyDescriptor(key);
        if (!property || !property->enumerable.value_or(false)) continue;
        JSPropertyDescriptor descriptor;
        descriptor.enumerable = descriptor.configurable = descriptor.writable = true;
        descriptor.value = object.get(key);
        result.defineProperty(key, descriptor);
    }
    return result;
}

JSValue getOutputType(const JSValue& definition) {
    const auto keys = definition.get("outputs").toObject().keys();
    if (keys.size() > 1) return "multioutput";
    auto type = definition.get("outputs").get("out");
    if (type.isNull() || type.isUndefined()) {
        const auto first = keys.empty() ? JSValue{} : JSValue(keys.front());
        type = definition.get("outputs").get(first);
    }
    return type.isUndefined() ? JSValue(nullptr) : type;
}

bool matchesInputs(const JSValue& definition, const JSValue& node) {
    auto iterator = getJSIterator(node.get("children"));
    while (const auto child = stepJSIterator(iterator)) {
        try {
            if (!child->get("element").strictEquals("input")) continue;
            const auto declared = definition.get("inputs").get(child->get("name"));
            if (declared.toBoolean() &&
                (!child->get("type").toBoolean() || declared.get("type").strictEquals(child->get("type")))) continue;
        } catch (...) {
            closeJSIterator(iterator, std::current_exception());
        }
        closeJSIterator(iterator);
        return false;
    }
    return true;
}

JSValue stdlibNames() {
    static thread_local JSWeakValue cached;
    if (const auto map = cached.lock(); map && map->isObject()) return *map;
    JSMap categories;
    for (const auto& [name, definition] : entries(nativeMaterialXNodeInterfaceRegistry().get("nodedefs"))) {
        const auto category = definition.get("node");
        auto names = categories.get(category);
        if (names.isUndefined()) categories.set(category, names = JSValue::array());
        names.set(names.length(), name);
    }
    auto result = categories.object();
    result.retainForHeapLifetime();
    cached = JSWeakValue(result);
    return result;
}
}

JSValue getNodeDefNames(const JSValue& category) {
    const auto names = JSMap(stdlibNames()).get(category);
    return names.isUndefined() ? JSValue::array() : names;
}

JSValue resolveNodeDef(const JSValue& node) {
    const auto registry = nativeMaterialXNodeInterfaceRegistry();
    const auto material = node.get("materialX");
    const auto document = material.get("getDocumentNodeDefs").call(material);
    const auto attribute = [&](const char* name) { return node.get("getAttribute").call(node, {name}); };
    const auto explicitName = attribute("nodedef");
    if (explicitName.toBoolean()) {
        auto definition = registry.get("nodedefs").get(explicitName);
        if (!definition.toBoolean()) definition = document.get(explicitName);
        if (definition.toBoolean()) return withName(explicitName, definition);
    }
    auto version = attribute("version");
    if (!version.toBoolean()) version = "";
    const auto names = getNodeDefNames(node.get("element"));
    auto mapName = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto name = args.empty() ? JSValue{} : args[0];
        auto pair = JSValue::array();
        pair.set(JSValue(0), name);
        pair.set(JSValue(1), captures[0].get("nodedefs").get(name));
        return pair;
    }, {registry}, "", 1);
    const auto mapped = names.get("map").call(names, {mapName});
    // Materialize stdlib candidates before enumerating document getters, as in the two spreads.
    auto candidates = JSValue::array();
    auto mappedIterator = getJSIterator(mapped);
    while (const auto candidate = stepJSIterator(mappedIterator)) candidates.set(candidates.length(), *candidate);
    for (const auto& [name, definition] : entries(document)) {
        if (definition.get("node").strictEquals(node.get("element"))) {
            auto pair = JSValue::array();
            pair.set(JSValue(0), name);
            pair.set(JSValue(1), definition);
            candidates.set(candidates.length(), pair);
        }
    }
    JSValue roughMatch = nullptr;
    for (unsigned i = 0; i < candidates.length(); ++i) {
        auto pair = getJSIterator(candidates.get(i));
        const auto name = stepJSIterator(pair).value_or(JSValue{});
        const auto definition = stepJSIterator(pair).value_or(JSValue{});
        if (!pair.done) closeJSIterator(pair);
        auto defVersion = definition.get("version");
        if (!defVersion.toBoolean()) defVersion = "";
        if (!defVersion.strictEquals(version) &&
            !(definition.get("isdefaultversion").strictEquals(true) && version.strictEquals(""))) continue;
        const auto outputType = getOutputType(definition);
        if (node.get("type").toBoolean() && !outputType.strictEquals("multioutput") &&
            !outputType.strictEquals(node.get("type"))) continue;
        if (matchesInputs(definition, node)) return withName(name, definition);
        if (roughMatch.isNull()) roughMatch = withName(name, definition);
    }
    return roughMatch;
}
}
