#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXUtils.h"
#include "nodes/tsl/TSLBase.h"
#include <cmath>
#include <iostream>
#include <limits>

namespace {
using Args = std::vector<JSValue>;

JSValue array(const Args& items) {
    auto result = JSValue::array();
    for (const auto& item : items) result.set(result.length(), item);
    return result;
}

JSValue decode(const JSValue& request) {
    const auto kind = request.get("fixture");
    if (kind.strictEquals("NaN")) return std::numeric_limits<double>::quiet_NaN();
    if (kind.strictEquals("-0")) return -0.0;
    if (kind.strictEquals("symbol")) return JSValue::symbol("value");
    if (kind.strictEquals("boxed")) return request.get("value").toObject();
    if (kind.strictEquals("float")) return nativeTSLBaseBinding("float").call({}, {4});
    if (kind.strictEquals("bool")) return nativeTSLBaseBinding("bool").call({}, {true});
    if (kind.strictEquals("comparison")) {
        const auto four = nativeTSLBaseBinding("float").call({}, {4});
        return four.get("lessThan").call(four, {5});
    }
    if (kind.strictEquals("vec4")) return nativeTSLBaseBinding("vec4").call({}, {1, 2, 3, 4});
    return request.get("value");
}

JSValue literal(const JSValue& value) {
    if (value.isUndefined()) return "#undefined";
    if (value.isSymbol()) return "#symbol";
    if (value.type() == JSValue::Type::Number) {
        if (std::isnan(value.number())) return "#NaN";
        if (value.number() == 0 && std::signbit(value.number())) return "#-0";
    }
    return value;
}

JSValue graph(const JSValue& node, const JSValue& input) {
    if (input.isObject() && node.strictEquals(input)) return "#input";
    if (!node.isObject()) return literal(node);
    const auto type = node.get("type");
    if (type.strictEquals("VarNode")) return array({type, node.get("intent"), graph(node.get("node"), input)});
    if (type.strictEquals("OperatorNode"))
        return array({type, node.get("op"), graph(node.get("aNode"), input), graph(node.get("bNode"), input)});
    if (type.strictEquals("ConstNode")) return array({type, node.get("nodeType"), literal(node.get("value"))});
    if (type.strictEquals("ArrayElementNode"))
        return array({type, graph(node.get("node"), input), graph(node.get("indexNode"), input)});
    if (type.strictEquals("JoinNode")) {
        const auto nodes = node.get("nodes");
        auto channels = JSValue::array();
        for (unsigned i = 0; i < nodes.length(); ++i) channels.set(i, graph(nodes.get(i), input));
        return array({type, node.get("nodeType"), channels});
    }
    throw std::runtime_error("Unknown graph node: " + type.toString());
}

JSValue wrapping() {
    using namespace MaterialXUtils;
    auto modes = TEXTURE_ADDRESS_MODE_WRAPPING.object();
    auto keys = JSValue::array();
    for (const auto& key : modes.keys()) keys.set(keys.length(), array({key, modes.get(key)}));
    const auto original = modes.get("clamp");
    modes.erase("clamp");
    modes.set("custom", false);
    const auto originalPrototype = modes.getPrototype();
    auto prototype = JSValue::object(originalPrototype);
    prototype.set("inherited", false);
    modes.setPrototype(prototype);
    auto result = array({keys, modes.strictEquals(TEXTURE_ADDRESS_MODE_WRAPPING.object()),
                         resolveTextureAddressMode(" CLAMP "), resolveTextureAddressMode(" CuSTOM "),
                         resolveTextureAddressMode(" INHERITED ")});
    modes.setPrototype(originalPrototype);
    modes.set("clamp", original);
    modes.erase("custom");
    return result;
}

JSValue evaluate(const JSValue& request) {
    using namespace MaterialXUtils;
    const auto op = request.get("op").string();
    if (op == "wrapping") return wrapping();
    if (op == "receiver") {
        auto input = JSValue::object();
        input.set("notEqual", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) {
            return array({self.strictEquals(captures[0]), graph(args.at(0), {})});
        }, {input}));
        return toBooleanNode(input);
    }
    const auto value = decode(request);
    if (op == "components") return getComponentCountForType(value);
    if (op == "address") return resolveTextureAddressMode(value);
    if (op == "space") {
        const auto fallback = request.get("fallback");
        const auto result = normalizeSpaceName(value, fallback);
        return array({literal(result), result.strictEquals(fallback)});
    }
    if (op == "is") return literal(isBooleanNode(value));
    if (op == "bool") return graph(toBooleanNode(value), value);
    if (op == "vec3") return graph(toVec3Channels(value), value);
    throw std::runtime_error("Unknown operation: " + op);
}
}

int main() {
    try {
        const auto realm = JSValue::object();
        std::string line;
        while (std::getline(std::cin, line)) {
            const auto input = nativeJSONParse(line);
            JSValue output;
            try {
                output = evaluate(input);
            } catch (const JSTypeError&) {
                output = "#TypeError";
            }
            std::cout << nativeJSONStringify(output).string() << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
