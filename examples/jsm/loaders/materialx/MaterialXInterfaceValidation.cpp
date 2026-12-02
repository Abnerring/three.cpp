#include "loaders/materialx/MaterialXInterfaceValidation.h"
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include "loaders/materialx/MaterialXLog.h"
#include "core/JSIterator.h"
#include <initializer_list>
#include <optional>
#include <utility>

namespace MaterialXInterfaceValidation {
namespace {
using Values = std::vector<JSValue>;
using Entries = std::vector<std::pair<JSValue, JSValue>>;

void own(JSValue& object, const JSValue& key, const JSValue& value) {
    JSPropertyDescriptor property;
    property.writable = property.enumerable = property.configurable = true;
    property.value = value;
    object.defineProperty(key, property);
}

template<class Visitor>
void forChildren(const JSValue& node, Visitor visitor) {
    auto iterator = getJSIterator(node.get("children"));
    while (const auto child = stepJSIterator(iterator)) {
        try { visitor(*child); }
        catch (...) { closeJSIterator(iterator, std::current_exception()); }
    }
}

Entries entries(const JSValue& value) {
    const auto object = value.toObject();
    Entries result;
    for (const auto& key : object.ownPropertyKeys()) {
        if (key.isSymbol()) continue;
        const auto property = object.getOwnPropertyDescriptor(key);
        if (property && property->enumerable.value_or(false)) result.emplace_back(key, object.get(key));
    }
    return result;
}

struct Interface {
    JSValue inputs, outputs;
};

std::optional<Interface> resolveInterface(const JSValue& node) {
    const auto definition = node.get("nodeDef");
    if (!definition.toBoolean()) return std::nullopt;
    auto inputs = JSValue::object();
    for (const auto& [name, input] : entries(definition.get("inputs"))) own(inputs, name, input.get("type"));
    // These reads are observable on document-provided definitions.
    definition.get("name");
    definition.get("node");
    return Interface{inputs, definition.get("outputs")};
}

JSValue sourceOutputType(const JSValue& source, const JSValue& outputName) {
    if (source.get("element").strictEquals("output")) {
        const auto type = source.get("type");
        source.get("name");
        return type;
    }
    const auto iface = resolveInterface(source);
    if (!iface) return nullptr;
    if (outputName.toBoolean()) {
        if (iface->outputs.get(outputName).toBoolean()) return iface->outputs.get(outputName);
        return nullptr;
    }
    if (source.get("type").toBoolean() && !source.get("type").strictEquals("multioutput")) return source.get("type");
    if (iface->outputs.get("out").toBoolean()) return iface->outputs.get("out");
    const auto outputs = entries(iface->outputs);
    if (outputs.size() == 1) return outputs.front().second;
    if (source.get("type").toBoolean()) return source.get("type");
    return nullptr;
}

std::string formatElement(const JSValue& node, const JSValue& tag, std::initializer_list<const char*> names) {
    std::string attributes;
    for (const auto* name : names) {
        const auto attribute = node.get("getAttribute").call(node, {name});
        if (attribute.isNull() || attribute.strictEquals("")) continue;
        if (!attributes.empty()) attributes += ' ';
        attributes += std::string(name) + "=\"" + attribute.toString() + "\"";
    }
    return "<" + tag.toString() + " " + attributes + ">";
}

std::string formatNode(const JSValue& node) {
    return formatElement(node, node.get("element"), {"name", "type", "nodedef"});
}

bool typesCompatible(const JSValue& expected, const JSValue& actual) {
    return !expected.toBoolean() || !actual.toBoolean() || expected.strictEquals(actual) ||
        (expected.strictEquals("float") && actual.strictEquals("integer")) ||
        (expected.strictEquals("integer") && actual.strictEquals("float"));
}

struct Validator {
    JSValue library, codes, log;

    // Obtain the log method before formatting, matching JS argument evaluation
    // when a document getter or a diagnostic handler mutates the log.
    template<class Format>
    void report(const char* code, const JSValue& parent, Format format) const {
        const auto add = log.get("add");
        add.call(log, {codes.get(code), format(), parent.get("name")});
    }

    void connection(const JSValue& input, const JSValue& parent) const {
        const auto material = input.get("materialX");
        const auto path = input.get("referencePath");
        if (!path.toBoolean()) return;
        const auto source = material.get("getMaterialXNode").call(material, {path});
        if (!source.toBoolean()) return;

        const auto outputType = sourceOutputType(source, input.get("output"));
        const auto snippet = formatElement(input, "input",
            {"name", "type", "nodename", "nodegraph", "interfacename", "output", "value"});
        if (input.get("output").toBoolean() && outputType.isNull()) {
            report("INVALID_OUTPUT_CONNECTION", parent, [&] {
                return "No output found for port connection: " + snippet;
            });
            return;
        }
        if (!typesCompatible(input.get("type"), outputType)) {
            report("TYPE_MISMATCH", parent, [&] {
                return "Mismatched types in port connection: " + snippet;
            });
        }
    }

    void declaredInput(const Interface& iface, const JSValue& node, const JSValue& child) const {
        if (!child.get("element").strictEquals("input")) return;
        const auto name = child.get("name");
        if (!name.toBoolean()) return;
        if (iface.inputs.get(name).isUndefined()) {
            report("UNKNOWN_INPUT", node, [&] {
                auto message = "Node interface error: Input '" + name.toString() + "' doesn't match declaration: ";
                return message + formatNode(node);
            });
        } else if (child.get("type").toBoolean() && iface.inputs.get(name).toBoolean() &&
                   child.get("hasReference").strictEquals(false)) {
            const auto expected = iface.inputs.get(name);
            if (!typesCompatible(expected, child.get("type"))) {
                report("TYPE_MISMATCH", node, [&] {
                    auto message = "Input '" + name.toString() + "' type '";
                    message += child.get("type").toString();
                    message += "' doesn't match nodedef type '" + iface.inputs.get(name).toString() + "' on ";
                    return message + formatNode(node);
                });
            }
        }
        if (child.get("hasReference").toBoolean()) connection(child, node);
    }

    void validate(const JSValue& node) const {
        const auto recurse = [&](const JSValue& child) { validate(child); };
        if (node.get("element").strictEquals("materialx")) {
            forChildren(node, recurse);
            return;
        }
        const auto element = node.get("element");
        if (element.strictEquals("materialx") || element.strictEquals("input") || element.strictEquals("output")) return;
        if (node.get("element").strictEquals("nodegraph")) {
            forChildren(node, recurse);
            return;
        }

        if (const auto iface = resolveInterface(node)) {
            forChildren(node, [&](const JSValue& child) { declaredInput(*iface, node, child); });
        } else if (library.get(node.get("element")).isUndefined() && !node.get("element").strictEquals("surfacematerial")) {
            forChildren(node, [&](const JSValue& child) {
                if (child.get("element").strictEquals("input") && child.get("hasReference").toBoolean()) connection(child, node);
            });
        }
        forChildren(node, [&](const JSValue& child) {
            if (!child.get("element").strictEquals("input") && !child.get("element").strictEquals("output")) validate(child);
        });
    }
};
}

JSValue createStrictInterfaceValidator(const JSValue& nodeLibrary) {
    return JSValue::constructor(+[](const JSValue&, const Values& args, const Values& captures) -> JSValue {
        const Validator validator{captures[0], captures[1], args.size() > 1 ? args[1] : JSValue{}};
        validator.validate(args.empty() ? JSValue{} : args[0]);
        return {};
    }, {nodeLibrary, nativeMaterialXLogCodes()}, "validateMaterialXInterfaces", 2, JSValue::ConstructorKind::Callable);
}

JSValue createStrictInterfaceValidator() {
    return createStrictInterfaceValidator(MaterialXNodeLibrary::library());
}
}
