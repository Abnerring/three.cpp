#include "core/JSJSON.h"
#include "loaders/materialx/MaterialXInterfaceValidation.h"
#include "loaders/materialx/MaterialXLog.h"
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include <iostream>
#include <stdexcept>

namespace {
using Values = std::vector<JSValue>;
using MaterialXInterfaceValidation::createStrictInterfaceValidator;

void append(JSValue array, const JSValue& value) {
    array.set(array.length(), value);
}

JSValue traceReads(JSValue target, const JSValue& trace, const JSValue& label) {
    if (trace.isUndefined()) return target;
    auto handler = JSValue::object();
    handler.set("get", JSValue::function(+[](const JSValue&, const Values& args, const Values& captures) -> JSValue {
        append(captures[0], captures[1].toString() + "." + args[1].toString());
        return args[0].get(args[1], args[2]);
    }, {trace, label}));
    return JSValue::proxy(target, handler);
}

JSValue hydrate(JSValue node, const JSValue& material, const JSValue& trace) {
    auto children = node.get("children");
    if (children.isUndefined()) node.set("children", children = JSValue::array());
    if (children.type() == JSValue::Type::Array) {
        for (unsigned i = 0; i < children.length(); ++i) children.set(i, hydrate(children.get(i), material, trace));
    }
    node.set("materialX", material);
    node.set("getAttribute", JSValue::function(+[](const JSValue& self, const Values& args, const Values& captures) -> JSValue {
        if (!captures[0].isUndefined()) append(captures[0], "attribute " + args[0].toString());
        const auto attributes = self.get("attributes");
        if (attributes.isObject() && attributes.hasOwn(args[0])) return attributes.get(args[0]);
        if (self.get("undefinedAttributes").toBoolean()) return {};
        return nullptr;
    }, {trace}));
    const auto label = node.get("label");
    return traceReads(node, trace, label);
}

JSValue evaluate(const JSValue& input) {
    auto result = JSValue::object();
    auto trace = input.get("trace").toBoolean() ? JSValue::array() : JSValue{};
    auto log = nativeMaterialXLogConstructor().construct();
    auto entries = log.get("entries");
    result.set("trace", trace);
    result.set("entries", entries);
    auto sources = JSValue::object();
    auto material = JSValue::object();
    material.set("getMaterialXNode", JSValue::function(+[](const JSValue& self, const Values& args, const Values& captures) -> JSValue {
        if (!self.strictEquals(captures[0])) throw std::runtime_error("material receiver");
        if (!captures[2].isUndefined()) append(captures[2], "lookup " + args[0].toString());
        return captures[1].get(args[0]);
    }, {material, sources, trace}));
    const auto data = input.get("sources");
    if (data.isObject()) {
        for (const auto& key : data.keys()) sources.set(key, hydrate(data.get(key), material, trace));
    }
    const auto root = hydrate(input.get("root"), material, trace);
    const auto originalAdd = log.get("add");
    log.set("add", JSValue::function(+[](const JSValue& self, const Values& args, const Values& captures) -> JSValue {
        if (!self.get("entries").strictEquals(captures[0])) throw std::runtime_error("log receiver");
        if (!captures[1].isUndefined()) append(captures[1], "add " + args[0].get("label").toString());
        if (captures[2].toBoolean()) throw std::runtime_error("log stopped");
        if (captures[4].toBoolean() && !args[0].strictEquals(nativeMaterialXLogCodes().get("UNKNOWN_INPUT")))
            throw std::runtime_error("copied log code");
        return captures[3].call(self, args);
    }, {entries, trace, input.get("throwOnAdd"), originalAdd, input.get("replacementCode")}));
    log = traceReads(log, trace, "log");
    auto validator = createStrictInterfaceValidator();
    auto codes = nativeMaterialXLogCodes();
    const auto original = codes.get("UNKNOWN_INPUT");
    if (input.hasOwn("replacementCode")) codes.set("UNKNOWN_INPUT", input.get("replacementCode"));
    const auto changes = input.get("libraryChanges");
    auto library = MaterialXNodeLibrary::library();
    if (input.hasOwn("libraryChanges")) {
        for (const auto& key : changes.keys()) library.set(key, changes.get(key));
    }
    try {
        const auto answer = validator.call({}, {root, log});
        result.set("returnedUndefined", answer.isUndefined());
        if (input.get("factory").toBoolean()) {
            result.set("fresh", !validator.strictEquals(createStrictInterfaceValidator()));
            result.set("name", validator.get("name"));
            result.set("length", validator.get("length"));
            result.set("constructible", validator.construct({root, log}).instanceOf(validator));
        }
    } catch (const JSTypeError&) {
        result.set("threw", "TypeError");
    } catch (const std::runtime_error& error) {
        result.set("threw", error.what());
    }
    if (input.hasOwn("libraryChanges")) {
        for (const auto& key : changes.keys()) library.erase(key);
    }
    if (input.hasOwn("replacementCode")) {
        codes.set("UNKNOWN_INPUT", original);
        result.set("warnings", log.get("warnings"));
    }
    return result;
}
}

int main() {
    try {
        const auto library = MaterialXNodeLibrary::library();
        std::string line;
        while (std::getline(std::cin, line)) {
            auto input = nativeJSONParse(line);
            std::cout << nativeJSONStringify(evaluate(input)).string() << '\n';
            input.collectGarbage();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
