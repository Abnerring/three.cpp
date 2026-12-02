#include "core/JSIterator.h"
#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXLog.h"
#include "loaders/materialx/MaterialXSurfaceMappings.h"
#include "materials/nodes/MeshPhysicalNodeMaterial.h"
#include "nodes/accessors/Bitangent.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Tangent.h"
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
        {"positionLocal", nativePositionBinding("positionLocal")},
        {"normalLocal", nativeNormalBinding("normalLocal")},
        {"tangentLocal", nativeTangentBinding("tangentLocal")},
        {"bitangentLocal", nativeBitangentBinding("bitangentLocal")},
        {"transformNormalToView.shaderNode",
         nativeNormalBinding("transformNormalToView").get("shaderNode")}};
    Args seen;
    Array nodes;

  public:
    void mark(const std::string& name, const JSValue& value) {
        if (value.isObject())
            imports.emplace_back(name, value);
    }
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

JSValue decode(const JSValue& value) {
    if (!value.isObject())
        return value;
    if (value.hasOwn("tsl")) {
        Args args;
        const auto values = value.get("args");
        for (unsigned i = 0; i < values.length(); ++i)
            args.push_back(values.get(i));
        return nativeTSLBaseBinding(value.get("tsl").string()).call({}, args);
    }
    if (value.hasOwn("cycle")) {
        auto cycle = JSValue::object();
        cycle.set("node", cycle);
        return cycle;
    }
    if (value.hasOwn("undefined"))
        return {};
    return value;
}

JsonValue registry() {
    using namespace MaterialXSurfaceMappings;
    auto mod = module(), mappings = mod.get("MaterialXSurfaceMappings"),
         reg = mod.get("surfaceMapperRegistry");
    Object result;
    for (const auto* set :
         {"mappedStandardSurfaceInputs", "mappedGltfPbrInputs", "mappedOpenPbrInputs"}) {
        const auto collection = mod.get(set);
        auto iterator = getJSIterator(collection.get("values").call(collection));
        Array names;
        while (const auto item = stepJSIterator(iterator))
            names.emplace_back(item->string());
        result[set] = names;
    }
    Array functions;
    const auto categories = getSupportedSurfaceCategories();
    for (unsigned i = 0; i < categories.length(); ++i) {
        const auto k = categories.get(i);
        const auto record = getSurfaceMapper(k), fn = record.get("apply");
        functions.emplace_back(Array{k.string(), record.get("category").string(),
                                     fn.get("name").string(), fn.get("length").number(),
                                     mappings.get(k).strictEquals(fn),
                                     mod.get(fn.get("name")).strictEquals(fn), fn.isConstructible(),
                                     getSurfaceMapper(k).strictEquals(record)});
    }
    result["functions"] = functions;
    auto old = getSurfaceMapper("standard_surface");
    mappings.set("standard_surface", 3);
    auto custom = JSValue::object();
    reg.get("set").call(reg, {"new", custom});
    result["mutations"] = Array{getSurfaceMapper("standard_surface").strictEquals(old),
                                getSurfaceMapper("new").strictEquals(custom),
                                getSurfaceMapper("missing").isUndefined(),
                                getSupportedSurfaceCategories().toJSON().value(),
                                !categories.strictEquals(getSupportedSurfaceCategories())};
    reg.get("delete").call(reg, {"new"});
    mappings.set("standard_surface", old.get("apply"));
    return result;
}

JsonValue evaluate(const JSValue& row) {
    using namespace MaterialXSurfaceMappings;
    if (row.strictEquals("registry"))
        return registry();
    const auto mapper = getSurfaceMapper(row.get("category"));
    auto material = row.hasOwn("physical") ? nativeMeshPhysicalNodeMaterialConstructor().construct()
                                           : JSValue::object();
    auto inputs = JSValue::object(), authored = JSValue::object();
    auto log = nativeMaterialXLogConstructor().construct();
    const auto originalCode = nativeMaterialXLogCodes().get("IGNORED_SURFACE_INPUT");
    Graph graph;
    for (const auto& k : row.get("inputs").keys()) {
        auto v = decode(row.get("inputs").get(k));
        inputs.set(k, v);
        graph.mark("input." + k, v);
    }
    const auto names = row.get("authored");
    for (unsigned i = 0; i < names.length(); ++i)
        authored.set(names.get(i), true);
    JSValue set;
    if (row.hasOwn("extendSet")) {
        set = module().get(row.get("extendSet"));
        set.get("add").call(set, {"extra"});
        auto code = JSValue::object();
        code.set("label", "custom-code");
        code.set("severity", "error");
        nativeMaterialXLogCodes().set("IGNORED_SURFACE_INPUT", code);
    }
    Object result;
    try {
        result["returnedUndefined"] =
            mapper.get("apply")
                .call(mapper, {material, inputs, log, "surface", authored, row.get("types")})
                .isUndefined();
        if (row.hasOwn("tangent")) {
            auto geometry = JSValue::object(), builder = JSValue::object();
            geometry.set("hasAttribute",
                         JSValue::function(
                             +[](const JSValue& self, const Args& a, const Args& c) -> JSValue {
                                 if (!self.strictEquals(c[0]) || !a.at(0).strictEquals("tangent"))
                                     throw std::logic_error("geometry attribute receiver");
                                 return c[1];
                             },
                             {geometry, row.get("tangent")}));
            builder.set("geometry", geometry);
            const auto call = material.get("positionNode").get("node").get("bNode").get("node");
            material.set("evaluatedOffset",
                         call.get("shaderNode").get("jsFunc").call({}, {builder}));
        }
    } catch (const JSTypeError&) {
        result["error"] = "TypeError";
    }
    if (row.hasOwn("extendSet")) {
        set.get("delete").call(set, {"extra"});
        nativeMaterialXLogCodes().set("IGNORED_SURFACE_INPUT", originalCode);
    }
    if (row.hasOwn("physical")) {
        auto snapshot = JSValue::object();
        const auto fields = row.get("physical");
        for (unsigned i = 0; i < fields.length(); ++i)
            snapshot.set(fields.get(i), material.get(fields.get(i)));
        material = snapshot;
    }
    Array keys;
    for (const auto& k : material.keys())
        keys.emplace_back(k);
    result["keys"] = keys;
    result["material"] = graph.finish(material);
    result["log"] = log.get("entries").toJSON().value();
    return result;
}
} // namespace

int main() {
    try {
        const auto realm = JSValue::object();
        std::string line;
        while (std::getline(std::cin, line))
            std::cout << evaluate(nativeJSONParse(line)).dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
