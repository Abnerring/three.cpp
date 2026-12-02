#include "loaders/materialx/MaterialXUtils.h"
#include "constants.h"
#include "core/JSSet.h"
#include "nodes/tsl/TSLBase.h"

namespace MaterialXUtils {
namespace {
JSValue booleanOperators() {
    static thread_local JSWeakValue cached;
    if (const auto operators = cached.lock(); operators && operators->isObject()) return *operators;
    JSSet operators;
    for (const auto* op : {"&&", "||", "^^", "!", "==", "!=", "<", ">", "<=", ">="}) operators.add(op);
    auto result = operators.object();
    result.retainForHeapLifetime();
    cached = JSWeakValue(result);
    return result;
}

JSValue trimLowerCase(const JSValue& value) {
    const auto trimmed = value.get("trim").call(value);
    return trimmed.get("toLowerCase").call(trimmed);
}
}

JSValue textureAddressModeWrapping() {
    static thread_local JSWeakValue cached;
    if (const auto wrapping = cached.lock(); wrapping && wrapping->isObject()) return *wrapping;
    auto wrapping = JSValue::object();
    const auto define = [&](const char* key, int value) {
        JSPropertyDescriptor property;
        property.value = value;
        property.configurable = property.enumerable = property.writable = true;
        wrapping.defineProperty(key, property);
    };
    define("constant", ClampToEdgeWrapping);
    define("clamp", ClampToEdgeWrapping);
    define("periodic", RepeatWrapping);
    define("mirror", MirroredRepeatWrapping);
    wrapping.retainForHeapLifetime();
    cached = JSWeakValue(wrapping);
    return wrapping;
}

JSValue normalizeSpaceName(const JSValue& value, const JSValue& fallback) {
    if (value.type() == JSValue::Type::String) {
        const auto normalized = trimLowerCase(value);
        if (normalized.strictEquals("world")) return "world";
        if (normalized.strictEquals("object") || normalized.strictEquals("model")) return "object";
    }
    return fallback.isUndefined() ? JSValue("world") : fallback;
}

JSValue isBooleanNode(const JSValue& node) {
    if (!node.toBoolean()) return node;
    if (node.get("nodeType").strictEquals("bool")) return true;
    const auto isOperator = node.get("isOperatorNode");
    if (!isOperator.toBoolean()) return isOperator;
    const auto operators = booleanOperators();
    return operators.get("has").call(operators, {node.get("op")});
}

JSValue toBooleanNode(const JSValue& node) {
    const auto tslBool = nativeTSLBaseBinding("bool");
    if (!node.toBoolean()) return tslBool.call({}, {false});
    if (node.type() == JSValue::Type::Boolean) return tslBool.call({}, {node});
    if (node.type() == JSValue::Type::Number) return tslBool.call({}, {node.number() != 0});
    if (isBooleanNode(node).toBoolean()) return node;
    const auto notEqual = node.get("notEqual");
    return notEqual.call(node, {nativeTSLBaseBinding("float").call({}, {0})});
}

int getComponentCountForType(const JSValue& type) {
    if (type.strictEquals("vector2")) return 2;
    if (type.strictEquals("vector3") || type.strictEquals("color3")) return 3;
    return 4;
}

JSValue toVec3Channels(const JSValue& input) {
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto element = nativeTSLBaseBinding("element");
    return vec3.call({}, {element.call({}, {input, 0}), element.call({}, {input, 1}), element.call({}, {input, 2})});
}

JSValue resolveTextureAddressMode(const JSValue& value) {
    if (value.type() != JSValue::Type::String || value.strictEquals("")) return "periodic";
    const auto mode = trimLowerCase(value);
    return textureAddressModeWrapping().has(mode) ? mode : JSValue(nullptr);
}
}
