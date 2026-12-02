#include "core/JSIterator.h"
#include "core/JSJSON.h"
#include "core/JSPromise.h"
#include "loaders/MaterialXLoader.h"
#include "loaders/materialx/MaterialXDocument.h"
#include "loaders/materialx/MaterialXInterfaceValidation.h"
#include "loaders/materialx/MaterialXLog.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/tsl/TSLBase.h"
#include <iostream>

namespace {
using Value = JSValue;
using Args = std::vector<Value>;
using Object = JsonValue::Object;
using Array = JsonValue::Array;

Value call(const Value& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}
Value tuple(const Args& args) {
    auto array = Value::array();
    for (const auto& item : args)
        array.set(array.length(), item);
    return array;
}
void record(Value events, const Args& args) {
    events.set(events.length(), tuple(args));
}
JsonValue scalar(const Value& v) {
    if (v.isUndefined())
        return "#undefined";
    return v.toJSON().value();
}
JsonValue texture(const Value& v) {
    Object result;
    for (const char* k : {"isTexture", "flipY", "wrapS", "wrapT", "version", "colorSpace"})
        result[k] = scalar(v.get(k));
    return result;
}

class Graph {
    Args seen;
    Value position = nativePositionBinding("positionLocal"),
          normal = nativeNormalBinding("normalLocal"),
          normalToView = nativeNormalBinding("transformNormalToView").get("shaderNode");

  public:
    Array nodes;
    JsonValue encode(const Value& value) {
        if (value.isCallable())
            return "#callback";
        if (!value.isObject())
            return scalar(value);
        if (value.strictEquals(position))
            return "#positionLocal";
        if (value.strictEquals(normal))
            return "#normalLocal";
        if (value.strictEquals(normalToView))
            return "#transformNormalToView.shaderNode";
        if (value.get("isTexture").toBoolean())
            return texture(value);
        if (value.type() == Value::Type::Array) {
            Array array;
            for (unsigned i = 0; i < value.length(); ++i)
                array.push_back(encode(value.get(i)));
            return array;
        }
        if (!value.get("isNode").toBoolean()) {
            if (value.has("elements"))
                return encode(value.get("elements"));
            Array vector;
            for (const char* k : {"x", "y", "z", "w", "r", "g", "b"})
                if (value.has(k))
                    vector.push_back(encode(value.get(k)));
            if (!vector.empty())
                return vector;
            Object obj;
            for (const auto& k : value.keys())
                obj[k] = encode(value.get(k));
            return obj;
        }
        for (size_t i = 0; i < seen.size(); ++i)
            if (seen[i].strictEquals(value))
                return Object{{"ref", i}};
        const auto index = seen.size();
        seen.push_back(value);
        nodes.emplace_back();
        Object node{{"type", scalar(value.get("type"))}};
        for (const char* k : {"nodeType",      "op",          "method",
                              "components",    "convertTo",   "readOnly",
                              "intent",        "node",        "indexNode",
                              "nodes",         "aNode",       "bNode",
                              "cNode",         "condNode",    "ifNode",
                              "elseNode",      "targetNode",  "sourceNode",
                              "shaderNode",    "rawInputs",   "parameters",
                              "functionNodes", "params",      "value",
                              "attributeName", "uvNode",      "levelNode",
                              "biasNode",      "compareNode", "depthNode",
                              "referenceNode", "name"})
            if (value.hasOwn(k))
                node[k] = encode(value.get(k));
        auto layout = value.get("layout");
        if (value.hasOwn("jsFunc") && layout.toBoolean())
            node["layout"] = Object{{"inputs", encode(layout.get("inputs"))},
                                    {"type", encode(layout.get("type"))}};
        nodes[index] = std::move(node);
        return Object{{"ref", index}};
    }
};

Value managerFor(const Value& events, const Value& row) {
    auto manager = Value::object();
    auto handler = Value::object();
    handler.set("load", Value::function(
                            [](const Value& self, const Args& args, const Args& captures) -> Value {
                                record(captures[0],
                                       {"load", args.at(0), self.strictEquals(captures[1]),
                                        args.at(2).isUndefined()});
                                if (captures[2].toBoolean())
                                    args.at(3).call({});
                                else
                                    args.at(1).call({}, {Value::object()});
                                return {};
                            },
                            {events, handler, row.get("failTexture")}));
    manager.set("getHandler",
                Value::function(
                    [](const Value&, const Args& args, const Args& captures) -> Value {
                        record(captures[0], {"handler", args.at(0)});
                        return captures[1];
                    },
                    {events, handler}));
    return manager;
}

Value optionsFor(const Value& events, const Value& row) {
    auto options = row.get("options");
    if (row.get("archive").toBoolean())
        options.set("archiveResolver",
                    Value::function(
                        [](const Value& self, const Args& a, const Args& c) -> Value {
                            record(c[0], {"archive", a.at(0), self.hasOwn("nodesXLib")});
                            return a.at(0).string().find("roughness") != std::string::npos
                                       ? Value("packed/rough.jpg")
                                       : Value(nullptr);
                        },
                        {events}));
    if (row.get("validate").strictEquals("strict"))
        options.set("interfaceValidator",
                    MaterialXInterfaceValidation::createStrictInterfaceValidator());
    else if (row.get("validate").strictEquals("observe"))
        options.set("interfaceValidator",
                    Value::function(
                        [](const Value& self, const Args& a, const Args& c) -> Value {
                            const auto root = a.at(0);
                            record(c[0],
                                   {"validate", root.get("element"), root.get("children").length(),
                                    self.get("nodeResolver")
                                        .strictEquals(root.get("materialX").get("nodeResolver")),
                                    a.at(1).strictEquals(root.get("materialX").get("log"))});
                            call(a.at(1), "add",
                                 {nativeMaterialXLogCodes().get("IGNORED_SURFACE_INPUT"),
                                  "validator marker", "root"});
                            return {};
                        },
                        {events}));
    if (row.get("resolver").toBoolean())
        options.set("nodeResolver",
                    Value::function(
                        [](const Value& self, const Args& a, const Args& c) -> Value {
                            const auto n = a.at(0);
                            record(c[0], {"resolve", n.get("nodePath"), a.at(1),
                                          self.strictEquals(n.get("materialX"))});
                            if (!n.get("element").strictEquals("custom_probe"))
                                return nullptr;
                            auto input = call(n, "getDefaultInputNode", {"amount"});
                            return input.isUndefined()
                                       ? nativeTSLBaseBinding("float").call({}, {0.375})
                                       : input;
                        },
                        {events}));
    if (row.get("observeAccess").toBoolean()) {
        options.set(
            "interfaceValidator",
            Value::function(
                [](const Value&, const Args& args, const Args& captures) -> Value {
                    const auto doc = args.at(0).get("materialX");
                    const auto sum = call(doc, "getMaterialXNode", {"Graph", "sum"});
                    const auto output = call(doc, "getMaterialXNode", {"Graph", "out"});
                    for (const auto& node : {output, call(sum, "getChildByName", {"in1"})}) {
                        auto xml = node.get("nodeXML");
                        auto original = xml.get("getAttribute");
                        xml.set("getAttribute",
                                Value::function(
                                    [](const Value& self, const Args& a, const Args& c) -> Value {
                                        record(c[0], {"attribute", a.at(0)});
                                        return c[1].call(self, a);
                                    },
                                    {captures[0], original}));
                        if (node.strictEquals(output))
                            node.get("referencePath");
                        else
                            call(sum, "getInputTypes");
                        xml.erase("getAttribute");
                    }
                    return {};
                },
                {events}));
        for (const char* key : {"path", "archiveResolver", "uvSpace", "materialName",
                                "interfaceValidator", "nodeResolver", "throwOnErrors"}) {
            JSPropertyDescriptor descriptor;
            descriptor.configurable = descriptor.enumerable = true;
            descriptor.getter = Value::function(
                [](const Value&, const Args&, const Args& c) -> Value {
                    record(c[0], {"option", c[1]});
                    return c[2];
                },
                {events, key, options.get(key)});
            options.defineProperty(key, descriptor);
        }
    }
    return options;
}

JsonValue describeDocument(const Value& doc) {
    Object result;
    auto defs = call(doc, "getDocumentNodeDefs");
    result["defs"] = scalar(defs);
    result["defsCached"] = defs.strictEquals(call(doc, "getDocumentNodeDefs"));
    result["uvSpace"] = scalar(doc.get("uvSpace"));
    result["path"] = scalar(doc.get("path"));
    result["pendingResources"] = doc.get("pendingResources").length();
    Array paths, textures;
    auto nodes = getJSIterator(call(doc.get("nodesXLib"), "entries"));
    while (auto entry = stepJSIterator(nodes)) {
        const auto key = entry->get("0"), n = entry->get(1);
        Args parts;
        auto split = call(key, "split", {"/"});
        for (unsigned i = 0; i < split.length(); ++i)
            parts.push_back(split.get(i));
        paths.push_back(Array{scalar(key), scalar(n.get("element")), scalar(n.get("name")),
                              scalar(n.get("referencePath")),
                              call(doc, "getMaterialXNode", parts).strictEquals(n)});
    }
    auto cache = getJSIterator(call(doc.get("textureCache"), "entries"));
    while (auto entry = stepJSIterator(cache))
        textures.push_back(Array{scalar(entry->get("0")), texture(entry->get(1).get("value"))});
    result["paths"] = std::move(paths);
    result["textures"] = std::move(textures);
    return result;
}

JsonValue evaluate(const Value& row) {
    const auto events = Value::array(), manager = managerFor(events, row),
               options = optionsFor(events, row);
    auto loader = nativeMaterialXLoaderConstructor().construct({manager});
    call(loader, "setPath", {"loader-root/"});
    Object output;
    try {
        Value parsed, doc;
        if (row.get("entry").strictEquals("document")) {
            auto log = nativeMaterialXLogConstructor().construct();
            doc = nativeMaterialXDocumentConstructor().construct({manager, "document-root/", log,
                                                                  options.get("archiveResolver"),
                                                                  options.get("uvSpace")});
            parsed = call(doc, "parse", {row.get("xml"), options.get("materialName"), options});
        } else if (row.get("entry").strictEquals("inspect")) {
            auto result = call(loader, "_parse", {row.get("xml"), options});
            doc = result.get("document");
            parsed = result.get("result");
        } else {
            parsed = call(loader, "parse", {row.get("xml"), options});
        }
        Array names;
        Object materials;
        Graph graph;
        const auto map = parsed.get("materials"), fields = row.get("fields");
        for (const auto& name : map.keys()) {
            names.emplace_back(name);
            Object material;
            for (unsigned i = 0; i < fields.length(); ++i) {
                auto key = fields.get(i);
                material[key.string()] = graph.encode(map.get(name).get(key));
            }
            materials[name] = std::move(material);
        }
        output["names"] = std::move(names);
        output["materials"] = std::move(materials);
        output["nodes"] = std::move(graph.nodes);
        for (const char* key : {"log", "errors", "warnings"})
            output[key] = scalar(parsed.get(key));
        if (doc.isObject()) {
            output["document"] = describeDocument(doc);
            output["logIdentity"] = parsed.get("log").strictEquals(doc.get("log").get("entries"));
        }
    } catch (const JSThrownValue& e) {
        output["error"] = Array{scalar(e.value.get("name")), scalar(e.value.get("message"))};
    }
    output["events"] = scalar(events);
    return output;
}
} // namespace

int main() {
    try {
        const auto realm = Value::object();
        std::string line;
        while (std::getline(std::cin, line))
            std::cout << evaluate(nativeJSONParse(line)).dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
