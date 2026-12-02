#include "loaders/materialx/MaterialXLog.h"

#include <utility>

namespace {
using Values = std::vector<JSValue>;

// Function.prototype.toString exposes the pinned JavaScript source.
const std::string classSource = R"JS(class MaterialXLog {

	constructor() {

		this.entries = [];

	}

	get errors() {

		return this.entries.filter( ( entry ) => entry.severity === 'error' );

	}

	get warnings() {

		return this.entries.filter( ( entry ) => entry.severity === 'warning' );

	}

	add( code, message, nodeName ) {

		const entry = {
			code: code.label,
			severity: code.severity,
			message,
		};
		if ( nodeName !== undefined && nodeName !== null ) {

			entry.nodeName = nodeName;

		}

		this.entries.push( entry );

	}

})JS";

std::string methodSource(const std::string& name) {
    const auto start = classSource.find(name + "(");
    const auto end = classSource.find("\n\t}", start) + 3;
    return classSource.substr(start, end - start);
}

void defineField(JSValue object, const char* name, const JSValue& value) {
    JSPropertyDescriptor field;
    field.value = value;
    field.writable = field.enumerable = field.configurable = true;
    object.defineProperty(name, field);
}

JSValue argument(const Values& args, size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

JSValue filterEntries(const JSValue& self, const Values&, const Values& captures) {
    const auto entries = self.get("entries");
    const auto filter = entries.get("filter");
    auto predicate = JSValue::function(+[](const JSValue&, const Values& args, const Values& expected) -> JSValue {
        return argument(args, 0).get("severity").strictEquals(expected[0]);
    }, captures, "", 1);
    predicate.setFunctionSourceText("( entry ) => entry.severity === '" + captures[0].string() + "'");
    return filter.call(entries, {predicate});
}

JSValue addEntry(const JSValue& self, const Values& args, const Values&) {
    auto entry = JSValue::object();
    const auto code = argument(args, 0);
    defineField(entry, "code", code.get("label"));
    defineField(entry, "severity", code.get("severity"));
    defineField(entry, "message", argument(args, 1));
    const auto name = argument(args, 2);
    if (!name.isUndefined() && !name.isNull()) entry.set("nodeName", name);
    const auto entries = self.get("entries");
    entries.get("push").call(entries, {entry});
    return {};
}
}

JSValue nativeMaterialXLogCodes() {
    static thread_local JSWeakValue cached;
    if (const auto codes = cached.lock(); codes && codes->isObject()) return *codes;
    using namespace MaterialXLogCodes;
    auto codes = JSValue::object();
    const auto define = [&](const char* name, Code code) {
        auto entry = JSValue::object();
        defineField(entry, "label", code.label);
        defineField(entry, "severity", code.severity);
        defineField(codes, name, entry);
    };
    define("UNSUPPORTED_NODE", UNSUPPORTED_NODE);
    define("IGNORED_SURFACE_INPUT", IGNORED_SURFACE_INPUT);
    define("MISSING_REFERENCE", MISSING_REFERENCE);
    define("MISSING_MATERIAL", MISSING_MATERIAL);
    define("INVALID_VALUE", INVALID_VALUE);
    define("TEXTURE_LOAD_FAILED", TEXTURE_LOAD_FAILED);
    define("UNKNOWN_INPUT", UNKNOWN_INPUT);
    define("INVALID_OUTPUT_CONNECTION", INVALID_OUTPUT_CONNECTION);
    define("TYPE_MISMATCH", TYPE_MISMATCH);
    codes.retainForHeapLifetime();
    cached = JSWeakValue(codes);
    return codes;
}

JSValue nativeMaterialXLogConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    auto constructor = JSValue::constructor(+[](const JSValue& receiver, const Values&, const Values&) -> JSValue {
        auto self = receiver;
        self.set("entries", JSValue::array());
        return self;
    }, {}, "MaterialXLog", 0);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    for (const auto* severity : {"error", "warning"}) {
        const std::string name = std::string(severity) + "s";
        auto getter = JSValue::function(filterEntries, {severity}, "get " + name, 0);
        getter.setFunctionSourceText(methodSource("get " + name));
        JSPropertyDescriptor descriptor;
        descriptor.getter = getter;
        descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    }
    JSPropertyDescriptor add;
    add.value = JSValue::function(addEntry, {}, "add", 3);
    add.value->setFunctionSourceText(methodSource("add"));
    add.writable = add.configurable = true;
    prototype.defineProperty("add", add);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

std::vector<MaterialXLogEntry> MaterialXLog::errors() const {
    std::vector<MaterialXLogEntry> result;
    for (const auto& entry : entries) {
        if (entry.severity == "error") result.push_back(entry);
    }
    return result;
}

std::vector<MaterialXLogEntry> MaterialXLog::warnings() const {
    std::vector<MaterialXLogEntry> result;
    for (const auto& entry : entries) {
        if (entry.severity == "warning") result.push_back(entry);
    }
    return result;
}

void MaterialXLog::add(const MaterialXLogCodes::Code& code, std::string message) {
    // const entry = { code: code.label, severity: code.severity, message }
    MaterialXLogEntry entry;
    entry.code = code.label;
    entry.severity = code.severity;
    entry.message = std::move(message);
    entries.push_back(std::move(entry));
}

void MaterialXLog::add(const MaterialXLogCodes::Code& code, std::string message,
                       std::string nodeName) {
    // if ( nodeName !== undefined && nodeName !== null ) entry.nodeName = nodeName
    add(code, std::move(message));
    entries.back().nodeName = std::move(nodeName);
}
