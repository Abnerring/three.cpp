#include "loaders/materialx/MaterialXInterfaceValidation.h"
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

// MaterialXNodeLibrary.js dispatches 105 categories at the pinned revision.
// Validation only tests if the lookup is undefined. An ordinary object also
// preserves inherited lookups such as "constructor".
JSValue builtinCategories() {
    auto library = JSValue::object();
    for (const auto* name : {
        "add", "subtract", "multiply", "divide", "modulo", "absval", "sign", "floor", "ceil",
        "round", "power", "sin", "cos", "tan", "asin", "acos", "atan2", "sqrt", "ln", "exp",
        "fract", "clamp", "min", "max", "normalize", "magnitude", "dot", "dotproduct",
        "viewdirection", "crossproduct", "distance", "invert", "transformmatrix", "transformnormal",
        "transformpoint", "transformvector", "normalmap", "transpose", "determinant", "invertmatrix",
        "creatematrix", "remap", "range", "open_pbr_anisotropy", "smoothstep", "luminance",
        "rgbtohsv", "hsvtorgb", "mix", "minus", "difference", "screen", "overlay", "burn", "dodge",
        "colorcorrect", "unpremult", "combine2", "combine3", "combine4", "ramplr", "ramptb",
        "ramp4", "ramp_gradient", "ramp", "splitlr", "splittb", "noise2d", "noise3d", "fractal2d",
        "fractal3d", "cellnoise2d", "cellnoise3d", "randomfloat", "randomcolor", "worleynoise2d",
        "worleynoise3d", "unifiednoise2d", "unifiednoise3d", "place2d", "safepower", "contrast",
        "saturate", "extract", "separate2", "separate3", "separate4", "reflect", "refract", "time",
        "frame", "ifgreater", "ifgreatereq", "ifequal", "rotate2d", "rotate3d", "heighttonormal",
        "and", "or", "xor", "not", "checkerboard", "circle", "bump", "blackbody",
    }) own(library, name, true);
    return library;
}

JSValue moduleData() {
    static thread_local JSWeakValue cached;
    if (auto data = cached.lock(); data && data->isObject()) return *data;
    auto data = JSValue::object();
    own(data, "library", builtinCategories());
    for (const auto& code : {MaterialXLogCodes::UNKNOWN_INPUT, MaterialXLogCodes::TYPE_MISMATCH,
                             MaterialXLogCodes::INVALID_OUTPUT_CONNECTION}) {
        auto object = JSValue::object();
        own(object, "label", code.label);
        own(object, "severity", code.severity);
        own(data, code.label, object);
    }
    data.retainForHeapLifetime();
    cached = JSWeakValue(data);
    return data;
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
    void report(const MaterialXLogCodes::Code& code, const JSValue& parent, Format format) const {
        const auto add = log.get("add");
        add.call(log, {codes.get(code.label), format(), parent.get("name")});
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
            report(MaterialXLogCodes::INVALID_OUTPUT_CONNECTION, parent, [&] {
                return "No output found for port connection: " + snippet;
            });
            return;
        }
        if (!typesCompatible(input.get("type"), outputType)) {
            report(MaterialXLogCodes::TYPE_MISMATCH, parent, [&] {
                return "Mismatched types in port connection: " + snippet;
            });
        }
    }

    void declaredInput(const Interface& iface, const JSValue& node, const JSValue& child) const {
        if (!child.get("element").strictEquals("input")) return;
        const auto name = child.get("name");
        if (!name.toBoolean()) return;
        if (iface.inputs.get(name).isUndefined()) {
            report(MaterialXLogCodes::UNKNOWN_INPUT, node, [&] {
                auto message = "Node interface error: Input '" + name.toString() + "' doesn't match declaration: ";
                return message + formatNode(node);
            });
        } else if (child.get("type").toBoolean() && iface.inputs.get(name).toBoolean() &&
                   child.get("hasReference").strictEquals(false)) {
            const auto expected = iface.inputs.get(name);
            if (!typesCompatible(expected, child.get("type"))) {
                report(MaterialXLogCodes::TYPE_MISMATCH, node, [&] {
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
    }, {nodeLibrary, moduleData()}, "validateMaterialXInterfaces", 2, JSValue::ConstructorKind::Callable);
}

JSValue createStrictInterfaceValidator() {
    return createStrictInterfaceValidator(moduleData().get("library"));
}
}
