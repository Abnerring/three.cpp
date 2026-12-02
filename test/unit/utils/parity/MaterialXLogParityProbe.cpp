#include "loaders/materialx/MaterialXLog.h"

#include "core/JSValue.h"

#include <iostream>
#include <string>

namespace {
JSValue entryToValue(const MaterialXLogEntry& entry) {
    auto value = JSValue::object(nullptr);
    value.set("code", JSValue(entry.code));
    value.set("severity", JSValue(entry.severity));
    value.set("message", JSValue(entry.message));
    value.set("hasNodeName", JSValue(entry.nodeName.has_value()));
    if (entry.nodeName.has_value()) value.set("nodeName", JSValue(*entry.nodeName));
    return value;
}

JSValue entriesToArray(const std::vector<MaterialXLogEntry>& entries) {
    auto array = JSValue::array();
    std::size_t index = 0;
    for (const auto& entry : entries) array.set(index++, entryToValue(entry));
    return array;
}

using Values = std::vector<JSValue>;

JSValue list(const Values& items) {
    auto result = JSValue::array();
    for (const auto& item : items) result.set(result.length(), item);
    return result;
}

JSValue keys(const JSValue& object) {
    Values result;
    for (const auto& name : object.keys()) result.emplace_back(name);
    return list(result);
}

JSValue nativeBehavior() {
    auto out = JSValue::object();
    const auto ctor = nativeMaterialXLogConstructor();
    auto codes = nativeMaterialXLogCodes();
    auto prototype = ctor.get("prototype");
    auto log = ctor.construct();
    const auto entries = log.get("entries");
    const auto add = log.get("add");
    const auto errors = prototype.getOwnPropertyDescriptor("errors").value();
    const auto warnings = prototype.getOwnPropertyDescriptor("warnings").value();
    const auto method = prototype.getOwnPropertyDescriptor("add").value();
    out.set("source", list({ctor.nativeFunctionSource(), errors.getter->nativeFunctionSource(),
                            warnings.getter->nativeFunctionSource(), add.nativeFunctionSource()}));
    out.set("shape", list({ctor.get("name"), ctor.get("length"), keys(prototype), keys(log),
                           errors.getter->get("name"), *errors.enumerable, *errors.configurable,
                           warnings.getter->get("name"), add.get("length"), *method.writable,
                           *method.enumerable, *method.configurable}));
    auto code = codes.get("INVALID_VALUE");
    out.set("codes", JSValue::fromJSON(codes.toJSON().value()));
    out.set("codeKeys", keys(codes));
    out.set("identity", list({nativeMaterialXLogConstructor().strictEquals(ctor), nativeMaterialXLogCodes().strictEquals(codes),
                              nativeMaterialXLogCodes().get("INVALID_VALUE").strictEquals(code),
                              !ctor.construct().get("entries").strictEquals(entries)}));
    auto payload = JSValue::object();
    payload.set("test", true);
    const auto initial = add.call(log, {code, payload, payload});
    code.set("label", "changed");
    code.set("severity", "warning");
    add.call(log, {code, nullptr, ""});
    add.call(log, {code, false, 0});
    add.call(log, {code, 0, false});
    add.call(log, {code, "omitNull", nullptr});
    add.call(log, {JSValue::object()});
    auto first = entries.get("0");
    const auto filtered = log.get("errors");
    out.set("values", list({initial.isUndefined(), keys(first), keys(entries.get("5")),
                            first.get("message").strictEquals(payload), first.get("nodeName").strictEquals(payload),
                            filtered.get("0").strictEquals(first), !filtered.strictEquals(log.get("errors")),
                            entries.get("4").hasOwn("nodeName"), entries.get("5").hasOwn("message"),
                            entries.get("5").get("message").isUndefined(), filtered.length(),
                            log.get("warnings").length()}));
    first.set("severity", "warning");
    out.set("refilter", list({log.get("errors").length(), log.get("warnings").length(), filtered.length()}));
    out.set("entries", entries);

    // Replacing the public entries object must redirect all three operations.
    auto replacement = JSValue::object();
    log.set("entries", replacement);
    auto trace = JSValue::array();
    Values captures{replacement, trace};
    replacement.set("push", JSValue::function(+[](const JSValue& self, const Values& args, const Values& captures) -> JSValue {
        auto trace = captures[1];
        trace.set(trace.length(), list({"push", self.strictEquals(captures[0]), args.at(0).get("code")}));
        return true;
    }, captures));
    replacement.set("filter", JSValue::function(+[](const JSValue& self, const Values& args, const Values& captures) -> JSValue {
        const auto check = args.at(0);
        auto sample = JSValue::object();
        sample.set("severity", "warning");
        auto trace = captures[1];
        trace.set(trace.length(), list({"filter", self.strictEquals(captures[0]), check.get("length"),
                                       check.nativeFunctionSource(), check.call({}, {sample})}));
        return captures[0];
    }, captures));
    auto replacementCode = JSValue::object();
    for (const auto* key : {"label", "severity"}) {
        JSPropertyDescriptor descriptor;
        descriptor.getter = JSValue::function(+[](const JSValue&, const Values&, const Values& captures) -> JSValue {
            auto trace = captures[0];
            trace.set(trace.length(), captures[1]);
            return captures[1];
        }, {trace, key});
        replacementCode.defineProperty(key, descriptor);
    }
    codes.set("INVALID_VALUE", replacementCode);
    out.set("replaced", nativeMaterialXLogCodes().get("INVALID_VALUE").strictEquals(replacementCode));
    const auto pushed = add.call(log, {replacementCode, "custom"});
    out.set("dynamic", list({pushed.isUndefined(), log.get("errors").strictEquals(replacement),
                             log.get("warnings").strictEquals(replacement), trace}));
    bool badCodeThrows = false;
    try { add.call(log, {nullptr}); } catch (const JSTypeError&) { badCodeThrows = true; }
    bool classCallThrows = false;
    try { ctor.call(); } catch (const JSTypeError&) { classCallThrows = true; }
    out.set("throws", list({badCodeThrows, classCallThrows}));
    return out;
}
}  // namespace

int main() {
    try {
        MaterialXLog log;
        const auto emptyErrors = log.errors().size();
        const auto emptyWarnings = log.warnings().size();

        log.add(MaterialXLogCodes::UNSUPPORTED_NODE, "node is unsupported");
        log.add(MaterialXLogCodes::IGNORED_SURFACE_INPUT, "surface input ignored", "surfaceShader");
        log.add(MaterialXLogCodes::TYPE_MISMATCH, "type mismatch");
        log.add(MaterialXLogCodes::MISSING_REFERENCE, "reference missing");
        log.add(MaterialXLogCodes::TEXTURE_LOAD_FAILED, "texture failed", "imageNode");

        auto codes = JSValue::object(nullptr);
        for (const auto& [name, code] : {std::pair<const char*, const MaterialXLogCodes::Code>{
                                             "UNSUPPORTED_NODE", MaterialXLogCodes::UNSUPPORTED_NODE},
                                         {"IGNORED_SURFACE_INPUT", MaterialXLogCodes::IGNORED_SURFACE_INPUT},
                                         {"MISSING_REFERENCE", MaterialXLogCodes::MISSING_REFERENCE},
                                         {"MISSING_MATERIAL", MaterialXLogCodes::MISSING_MATERIAL},
                                         {"INVALID_VALUE", MaterialXLogCodes::INVALID_VALUE},
                                         {"TEXTURE_LOAD_FAILED", MaterialXLogCodes::TEXTURE_LOAD_FAILED},
                                         {"UNKNOWN_INPUT", MaterialXLogCodes::UNKNOWN_INPUT},
                                         {"INVALID_OUTPUT_CONNECTION",
                                          MaterialXLogCodes::INVALID_OUTPUT_CONNECTION},
                                         {"TYPE_MISMATCH", MaterialXLogCodes::TYPE_MISMATCH}}) {
            auto value = JSValue::object(nullptr);
            value.set("label", JSValue(code.label));
            value.set("severity", JSValue(code.severity));
            codes.set(name, value);
        }

        auto output = JSValue::object(nullptr);
        output.set("emptyErrors", JSValue(static_cast<double>(emptyErrors)));
        output.set("emptyWarnings", JSValue(static_cast<double>(emptyWarnings)));
        output.set("codes", codes);
        output.set("entryCount", JSValue(static_cast<double>(log.entries.size())));
        output.set("entries", entriesToArray(log.entries));
        output.set("errors", entriesToArray(log.errors()));
        output.set("warnings", entriesToArray(log.warnings()));
        output.set("native", nativeBehavior());
        std::cout << output.toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "exception: " << error.what() << '\n';
        return 1;
    }
}
