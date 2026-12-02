#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXNodeDefs.h"
#include "loaders/materialx/MaterialXNodeInterfaceRegistry.h"
#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue resolve(JSValue node) {
    auto material = JSValue::object();
    material.set("getDocumentNodeDefs", JSValue::function(+[](const JSValue&, const Args&, const Args& c) -> JSValue {
        return c[0];
    }, {node.has("document") ? node.get("document") : JSValue::object()}));
    node.set("materialX", material);
    node.set("getAttribute", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        return self.get(args.at(0));
    }));
    return MaterialXNodeDefs::resolveNodeDef(node);
}

JSValue evaluate(const JSValue& input) {
    if (input.strictEquals("registry")) return nativeMaterialXNodeInterfaceRegistry();
    if (input.has("category")) return MaterialXNodeDefs::getNodeDefNames(input.get("category"));
    if (input.has("identity")) {
        const auto category = input.get("identity");
        auto names = MaterialXNodeDefs::getNodeDefNames(category);
        const auto same = names.strictEquals(MaterialXNodeDefs::getNodeDefNames(category));
        auto result = JSValue::array();
        result.set(JSValue(0), same);
        if (same) {
            const auto saved = names.get("0");
            names.set("0", "mutated");
            result.set(JSValue(1), MaterialXNodeDefs::getNodeDefNames(category).get("0"));
            names.set("0", saved);
        }
        return result;
    }
    const auto answer = resolve(input);
    if (!input.get("inspectResult").toBoolean() || answer.isNull()) return answer;
    auto identity = JSValue::object();
    const auto original = input.get("document").get(input.get("nodedef"));
    identity.set("copy", !original.strictEquals(answer));
    identity.set("sharedInputs", original.get("inputs").strictEquals(answer.get("inputs")));
    identity.set("result", answer);
    return identity;
}
}

int main() {
    try {
        std::string line;
        while (std::getline(std::cin, line)) {
            const auto input = nativeJSONParse(line);
            std::cout << nativeJSONStringify(evaluate(input)).string() << '\n';
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
