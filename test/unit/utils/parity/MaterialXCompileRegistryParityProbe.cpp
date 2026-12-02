#include "core/JSJSON.h"
#include "core/JSMap.h"
#include "loaders/materialx/MaterialXLog.h"
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include "loaders/materialx/compile/MaterialXCompileRegistry.h"
#include "nodes/accessors/Bitangent.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Tangent.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "textures/Texture.h"

#include "nodes/accessors/Position.h"

#include "nodes/tsl/TSLBase.h"

#include <iostream>

namespace {
using Array = JsonValue::Array;
using Object = JsonValue::Object;
using Args = std::vector<JSValue>;

const auto& fields() {
    static constexpr const char* data[]{"nodeType",
                                        "op",
                                        "method",
                                        "components",
                                        "convertTo",
                                        "readOnly",
                                        "intent",
                                        "node",
                                        "indexNode",
                                        "nodes",
                                        "aNode",
                                        "bNode",
                                        "cNode",
                                        "condNode",
                                        "ifNode",
                                        "elseNode",
                                        "targetNode",
                                        "sourceNode",
                                        "shaderNode",
                                        "rawInputs",
                                        "parameters",
                                        "functionNodes",
                                        "params",
                                        "value",
                                        "scaleNode",
                                        "normalMapType",
                                        "unpackNormalMode",
                                        "uvNode",
                                        "gradNode",
                                        "index",
                                        "attributeName"};
    return data;
}

class Graph {
    std::vector<std::pair<std::string, JSValue>> imports{
        {"positionLocal", nativePositionBinding("positionLocal")},
        {"positionWorld", nativePositionBinding("positionWorld")},
        {"normalLocal", nativeNormalBinding("normalLocal")},
        {"normalWorld", nativeNormalBinding("normalWorld")},
        {"tangentLocal", nativeTangentBinding("tangentLocal")},
        {"tangentWorld", nativeTangentBinding("tangentWorld")},
        {"bitangentLocal", nativeBitangentBinding("bitangentLocal")},
        {"bitangentWorld", nativeBitangentBinding("bitangentWorld")}};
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
        if (v.get("isTexture").toBoolean())
            return "#texture";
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

using MaterialXCompileRegistry::compileNodeFromRegistry;
using MaterialXCompileRegistry::createMaterialXCompileRegistry;
using TSLFunctionRuntime::arg;

JSValue tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}
JSValue array(const Args& values) {
    auto a = JSValue::array();
    for (auto& v : values)
        a.set(a.length(), v);
    return a;
}
void method(JSValue owner, const char* name, JSValue::NativeFunction body,
            const Args& captures = {}) {
    owner.set(name, JSValue::function(body, captures));
}
JSValue fixtureValue(const JSValue& v) {
    if (v.isObject() && v.hasOwn("tsl")) {
        Args data;
        for (unsigned i = 0; i < v.get("args").length(); ++i)
            data.push_back(v.get("args").get(i));
        return tsl(v.get("tsl").string().c_str(), data);
    }
    if (v.isObject() && v.hasOwn("undefined"))
        return {};
    return v;
}
JSValue input(const JSValue& spec) {
    auto v = spec;
    method(
        v, "getVector",
        +[](const JSValue& node, const Args&, const Args&) { return node.get("vector"); });
    return v;
}
void trace(const JSValue& list, const std::string& text) {
    auto t = list;
    t.set(t.length(), text);
}
JSValue sampleNode(const JSValue& values, const JSValue& key) {
    if (values.hasOwn(key))
        return values.get(key);
    double n = 0;
    for (const auto ch : key.string())
        n += ch;
    return tsl("float", {double(static_cast<unsigned>(n) % 41 + 1) / 16});
}
JsonValue run(const JSValue& row) {
    auto registry = createMaterialXCompileRegistry();
    if (row.strictEquals("registry")) {
        auto other = createMaterialXCompileRegistry();
        JSMap a(registry), b(other);
        auto iter = getJSIterator(a.keys());
        Array output;
        Args seen;
        while (auto key = stepJSIterator(iter)) {
            auto fn = a.get(*key);
            unsigned id = 0;
            while (id < seen.size() && !fn.strictEquals(seen[id]))
                ++id;
            if (id == seen.size())
                seen.push_back(fn);
            output.emplace_back(Array{key->string(), id, fn.get("name").toString(),
                                      fn.get("length").number(), fn.strictEquals(b.get(*key)),
                                      fn.get("toString").call(fn).toString()});
        }
        return output;
    }
    auto node = JSValue::object(), ctx = JSValue::object(), children = JSValue::object(),
         values = JSValue::object();
    auto events = JSValue::array(), material = JSValue::object(),
         log = nativeMaterialXLogConstructor().construct();
    material.set("log", log);
    node.set("materialX", material);
    node.set("element", row.get("element"));
    node.set("type", row.get("type"));
    node.set("name", row.get("name"));
    if (row.hasOwn("values"))
        for (const auto& k : row.get("values").keys())
            values.set(k, fixtureValue(row.get("values").get(k)));
    if (row.hasOwn("children"))
        for (const auto& k : row.get("children").keys())
            children.set(k, input(row.get("children").get(k)));
    if (row.hasOwn("file")) {
        auto file = JSValue::object();
        method(file, "getTexture",
               +[](const JSValue&, const Args&, const Args& c) {
                   trace(c[1], "getTexture");
                   return c[0];
               },
               {row.get("file").toBoolean() ? nativeTextureConstructor().construct()
                                            : JSValue(nullptr),
                events});
        method(file, "getColorSpaceNode",
               +[](const JSValue&, const Args&, const Args& c) -> JSValue {
                   trace(c[1], "getColorSpaceNode");
                   if (!c[0].toBoolean())
                       return nullptr;
                   return JSValue::function(+[](const JSValue&, const Args& a, const Args&) {
                       return tsl("mul", {a[0], 0.61});
                   });
               },
               {row.get("colorSpace"), events});
        children.set("file", file);
    }
    method(node, "getNodeByName",
           +[](const JSValue&, const Args& a, const Args& c) {
               trace(c[1], "get " + a[0].string());
               return sampleNode(c[0], a[0]);
           },
           {values, events});
    method(node, "getNodesByNames",
           +[](const JSValue&, const Args& a, const Args& c) {
               Args out;
               for (const auto& name : a) {
                   trace(c[1], "input " + name.string());
                   out.push_back(sampleNode(c[0], name));
               }
               return array(out);
           },
           {values, events});
    method(node, "getChildByName",
           +[](const JSValue&, const Args& a, const Args& c) {
               trace(c[1], "child " + a[0].string());
               return c[0].get(a[0]);
           },
           {children, events});
    method(node, "getNodeDefInputType",
           +[](const JSValue&, const Args& a, const Args& c) {
               trace(c[1], "def " + a[0].string());
               return c[0].isObject() ? c[0].get(a[0]) : JSValue{};
           },
           {row.get("defs"), events});
    method(node, "getClassFromType",
           +[](const JSValue&, const Args& a, const Args& c) {
               trace(c[1], "class " + a[0].toString());
               return c[0].toBoolean() ? nativeTSLBaseBinding(c[0].string()) : JSValue{};
           },
           {row.get("class"), events});
    method(node, "declaresInput",
           +[](const JSValue&, const Args& a, const Args& c) {
               trace(c[1], "declares " + a[0].string());
               return c[0];
           },
           {row.get("factor"), events});
    method(node, "getTextureAddressModes",
           +[](const JSValue&, const Args&, const Args& c) {
               trace(c[1], "address");
               return c[0];
           },
           {row.get("address"), events});
    ctx.set("compileRegistry", registry);
    for (const auto* key :
         {"getTexcoordNode", "mxTransformUv", "mxFromBottomLeftUvSpace", "mxHextileCoord",
          "mxHextileComputeBlendWeights", "invertConstantMatrixValues"}) {
        method(ctx, key,
               +[](const JSValue& self, const Args& a, const Args& c) -> JSValue {
                   if (!self.strictEquals(c[2]))
                       throw std::logic_error("context receiver");
                   const auto key = c[0].string();
                   trace(c[1], key);
                   if (key == "getTexcoordNode")
                       return a[0];
                   if (key == "mxTransformUv")
                       return tsl("add", {tsl("mul", {a[2], a[0]}), a[1]});
                   if (key == "mxFromBottomLeftUvSpace")
                       return tsl("mul", {a[0], .8});
                   if (key == "mxHextileComputeBlendWeights")
                       return tsl("mul", {tsl("add", {a[0], a[1]}), a[2]});
                   if (key == "invertConstantMatrixValues") {
                       trace(c[1], "size " + a[1].toString());
                       return c[3].get("singular").toBoolean() ? JSValue(nullptr) : a[0];
                   }
                   auto tiles = JSValue::object();
                   tiles.set("coords", array({a[0], a[1], a[2]}));
                   tiles.set("ddx", array({a[2], a[3], a[4]}));
                   tiles.set("ddy", array({a[4], a[5], a[6]}));
                   tiles.set("weights", tsl("vec3", {.1, .3, .6}));
                   return tiles;
               },
               {key, events, ctx, row});
    }
    for (unsigned size : {3u, 4u}) {
        Args cells;
        for (unsigned i = 0; i < size * size; ++i)
            cells.emplace_back(i % (size + 1) == 0 ? 1 : 0);
        ctx.set(size == 3 ? "IDENTITY_MAT3_VALUES" : "IDENTITY_MAT4_VALUES", array(cells));
    }
    auto library = JSValue::object();
    if (row.get("realLibrary").toBoolean())
        library = MaterialXNodeLibrary::library();
    if (row.hasOwn("custom")) {
        auto entry = row.get("custom");
        library.set(row.get("element"), entry);
        method(entry, "nodeFunc",
               +[](const JSValue& self, const Args& a, const Args& c) {
                   if (!self.strictEquals(c[0]))
                       throw std::logic_error("entry receiver");
                   auto copy = a;
                   if (!copy.empty() && copy.back().strictEquals(c[1]))
                       copy.back() = "#nodeX";
                   return array(copy);
               },
               {entry, node});
    }
    if (row.get("normalDefaults").toBoolean()) {
        auto entry = JSValue::object(), defaults = JSValue::object();
        entry.set("params", array({"in", "scale", "normal", "tangent", "bitangent"}));
        method(defaults, "normal",
               +[](const JSValue&, const Args&, const Args& c) {
                   trace(c[0], "default normal");
                   return tsl("vec3", {0, 0, 1});
               },
               {events});
        defaults.set("tangent", 0.73);
        entry.set("defaults", defaults);
        method(entry, "nodeFunc",
               +[](const JSValue& self, const Args& a, const Args& c) -> JSValue {
                   if (!self.strictEquals(c[0]))
                       throw std::logic_error("normalmap receiver");
                   return array(a);
               },
               {entry});
        library.set("normalmap", entry);
    }
    ctx.set("nodeLibrary", library);
    if (row.get("override").toBoolean()) {
        auto fn = JSValue::function(
            +[](const JSValue& self, const Args& a, const Args& c) -> JSValue {
                return array(
                    {self.isUndefined(), a[0].strictEquals(c[0]), a[1], a[2].strictEquals(c[1])});
            },
            {node, ctx});
        JSMap(registry).set(node.get("element"), fn);
    }
    JSValue result;
    try {
        result = compileNodeFromRegistry(node, row.get("out"), ctx);
    } catch (const JSTypeError&) {
        result = "#TypeError";
    }
    return Object{{"graph", Graph().finish(result)},
                  {"log", log.get("entries").toJSON().value()},
                  {"events", events.toJSON().value()}};
}
} // namespace

int main() {
    try {
        auto keeper = createMaterialXCompileRegistry();
        std::string line;
        while (std::getline(std::cin, line)) {
            std::cout << run(nativeJSONParse(line)).dump() << '\n';
            keeper.collectGarbage();
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
