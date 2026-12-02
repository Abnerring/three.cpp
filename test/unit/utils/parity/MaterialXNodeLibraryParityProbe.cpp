#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include "nodes/accessors/Camera.h"
#include "nodes/accessors/ModelNode.h"
#include "nodes/accessors/Position.h"
#include "nodes/core/StackNode.h"
#include "nodes/tsl/TSLBase.h"

#include <iostream>

namespace {
using Array = JsonValue::Array;
using Object = JsonValue::Object;
using Args = std::vector<JSValue>;

const auto& fields() {
    static constexpr const char* data[]{
        "nodeType",   "op",        "method",     "components",    "convertTo",  "readOnly",
        "intent",     "node",      "indexNode",  "nodes",         "aNode",      "bNode",
        "cNode",      "condNode",  "ifNode",     "elseNode",      "targetNode", "sourceNode",
        "shaderNode", "rawInputs", "parameters", "functionNodes", "params",     "value"};
    return data;
}

class Graph {
    std::vector<std::pair<std::string, JSValue>> imports{
        {"positionWorld", nativePositionBinding("positionWorld")},
        {"cameraPosition", nativeCameraBinding("cameraPosition")},
        {"modelNormalMatrix", nativeModelNodeBinding("modelNormalMatrix")},
        {"modelWorldMatrix", nativeModelNodeBinding("modelWorldMatrix")},
        {"modelWorldMatrixInverse", nativeModelNodeBinding("modelWorldMatrixInverse")}};
    Args seen;
    Array nodes;

  public:
    JsonValue encode(const JSValue& v) {
        if (v.isUndefined())
            return "#undefined";
        if (v.isCallable())
            return "#callback";
        if (!v.isObject())
            return v.toJSON().value();
        if (v.type() == JSValue::Type::Array) {
            Array a;
            for (unsigned i = 0; i < v.length(); ++i)
                a.push_back(encode(v.get(i)));
            return a;
        }
        for (const auto& [name, obj] : imports)
            if (obj.strictEquals(v))
                return "#" + name;
        if (!v.get("isNode").toBoolean()) {
            if (v.has("elements"))
                return encode(v.get("elements"));
            Array vector;
            for (const auto* k : {"x", "y", "z", "w", "r", "g", "b"})
                if (v.has(k))
                    vector.push_back(encode(v.get(k)));
            if (!vector.empty())
                return vector;
            Object plain;
            for (const auto& k : v.keys())
                plain[k] = encode(v.get(k));
            return plain;
        }
        for (unsigned i = 0; i < seen.size(); ++i)
            if (seen[i].strictEquals(v))
                return Object{{"ref", i}};
        const auto id = seen.size();
        seen.push_back(v);
        nodes.emplace_back();
        Object data{{"type", v.get("type").toString()}};
        for (const auto* k : fields())
            if (v.hasOwn(k))
                data[k] = encode(v.get(k));
        if (v.hasOwn("jsFunc")) {
            const auto layout = v.get("layout");
            if (layout.toBoolean())
                data["layout"] = Object{{"inputs", encode(layout.get("inputs"))},
                                        {"type", encode(layout.get("type"))}};
        }
        nodes[id] = std::move(data);
        return Object{{"ref", id}};
    }
    JsonValue finish(const JSValue& v) {
        auto root = encode(v);
        return Object{{"root", root}, {"nodes", std::move(nodes)}};
    }
};

JSValue decode(const JSValue& v) {
    if (!v.isObject())
        return v;
    if (v.hasOwn("undef"))
        return {};
    if (v.hasOwn("type")) {
        auto host = JSValue::object();
        host.set("type", v.get("type"));
        host.set("getChildByName",
                 JSValue::function(
                     +[](const JSValue& self, const Args& a, const Args& c) -> JSValue {
                         if (!self.strictEquals(c[0]) || !a.at(0).strictEquals("in"))
                             throw std::logic_error("MaterialX node receiver");
                         return c[1];
                     },
                     {host, v.get("input")}));
        return host;
    }
    Args args;
    const auto values = v.get("args");
    for (unsigned i = 0; i < values.length(); ++i)
        args.push_back(values.get(i));
    auto node = nativeTSLBaseBinding(v.get("tsl").string()).call({}, args);
    if (v.hasOwn("nodeType"))
        node.set("nodeType", v.get("nodeType"));
    return node;
}

JsonValue evaluate(const JSValue& input) {
    const auto library = MaterialXNodeLibrary::library();
    if (input.strictEquals("registry")) {
        Array rows;
        Args functions;
        for (const auto& key : library.keys()) {
            const auto entry = library.get(key), callback = entry.get("nodeFunc");
            if (!callback.isCallable())
                throw std::logic_error(key + " is not callable");
            unsigned index = 0;
            while (index < functions.size() && !functions[index].strictEquals(callback))
                ++index;
            if (index == functions.size())
                functions.push_back(callback);
            rows.emplace_back(Object{{"key", key},
                                     {"name", entry.get("name").toString()},
                                     {"params", entry.get("params").toJSON().value()},
                                     {"usesNode", entry.get("usesNode").toBoolean()},
                                     {"identity", index}});
        }
        return rows;
    }
    Args args;
    const auto values = input.get("args");
    for (unsigned i = 0; i < values.length(); ++i)
        args.push_back(decode(values.get(i)));
    auto callback = library.get(input.get("key")).get("nodeFunc");
    try {
        auto output = callback.call({}, args);
        if (input.get("body").toBoolean()) {
            auto call = output.get("node");
            const auto stack = nativeStackNodeConstructor().construct();
            const auto previous = nativeTSLBaseBinding("getCurrentStack").call();
            nativeTSLBaseBinding("setCurrentStack").call({}, {stack});
            const auto body = call.get("shaderNode").get("jsFunc");
            const auto result = body.call({}, {call.get("rawInputs")});
            const auto statements = stack.get("nodes");
            unsigned i = 0;
            for (; i < statements.length(); ++i)
                if (statements.get(i).get("type").strictEquals("LoopNode"))
                    break;
            if (i == statements.length())
                throw std::logic_error("fractal body did not produce a loop");
            auto params = statements.get(i).get("params");
            params.get(params.length() - 1).call();
            output = JSValue::array();
            output.set("0", result);
            output.set("1", statements);
            nativeTSLBaseBinding("setCurrentStack").call({}, {previous});
        }
        return Graph().finish(output);
    } catch (const JSTypeError&) {
        return "#TypeError";
    }
}
} // namespace

int main() {
    try {
        auto keeper = MaterialXNodeLibrary::library();
        std::string line;
        while (std::getline(std::cin, line)) {
            std::cout << evaluate(nativeJSONParse(line)).dump() << '\n';
            keeper.collectGarbage();
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
