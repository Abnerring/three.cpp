#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXHextile.h"
#include "nodes/tsl/TSLBase.h"

#include <iostream>
#include <stdexcept>

namespace {
using Array = JsonValue::Array;
using Object = JsonValue::Object;

class Graph {
    std::vector<JSValue> seen;
    Array nodes;

    JsonValue encode(const JSValue& value) {
        if (!value.isObject()) return value.toJSON().value();
        if (value.type() == JSValue::Type::Array) {
            Array items;
            for (unsigned i = 0; i < value.length(); ++i) items.push_back(encode(value.get(i)));
            return items;
        }
        if (!value.get("isNode").toBoolean()) {
            // Constant vectors store their numeric components on a Vector2/3.
            Array components;
            for (const auto* key : {"x", "y", "z", "w"})
                if (value.has(key)) components.push_back(encode(value.get(key)));
            if (components.empty()) throw std::runtime_error("Unrecognized constant type");
            return components;
        }
        for (std::size_t i = 0; i < seen.size(); ++i)
            if (seen[i].strictEquals(value)) return Object{{"ref", i}};
        const auto index = nodes.size();
        seen.push_back(value);
        nodes.emplace_back();
        Object fields{{"type", value.get("type").string()}};
        for (const auto* key : {"nodeType", "readOnly", "intent", "op", "method", "node", "indexNode",
                                "nodes", "aNode", "bNode", "cNode", "value"}) {
            if (value.hasOwn(key)) fields[key] = encode(value.get(key));
        }
        nodes[index] = std::move(fields);
        return Object{{"ref", index}};
    }

  public:
    JsonValue result(const JSValue& outputs, const JSValue& blend) {
        Object roots;
        for (const auto& key : outputs.ownPropertyNames())
            roots[key] = encode(outputs.get(key));
        roots["blend"] = encode(blend);
        return Object{{"roots", roots}, {"nodes", std::move(nodes)}};
    }
};

JSValue vector(const JSValue& values) {
    std::vector<JSValue> args;
    for (unsigned i = 0; i < values.length(); ++i) args.push_back(values.get(i));
    return nativeTSLBaseBinding("vec" + std::to_string(args.size())).call({}, args);
}

JsonValue run(const JSValue& row) {
    const auto coords = MaterialXHextile::mxHextileCoord(
        vector(row.get("coord")), row.get("rotation"), vector(row.get("rotationRange")),
        row.get("scale"), vector(row.get("scaleRange")), row.get("offset"), vector(row.get("offsetRange")));
    const auto weights = row.has("tileWeights") ? vector(row.get("tileWeights")) : coords.get("weights");
    const auto blend = MaterialXHextile::mxHextileComputeBlendWeights(
        vector(row.get("luminance")), weights, row.get("falloff"));
    return Graph().result(coords, blend);
}
} // namespace

int main() {
    try {
        const std::string input((std::istreambuf_iterator<char>(std::cin)), {});
        const auto fixtures = nativeJSONParse(input);
        Array rows;
        for (unsigned i = 0; i < fixtures.length(); ++i) rows.push_back(run(fixtures.get(i)));
        std::cout << JsonValue(std::move(rows)).dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
