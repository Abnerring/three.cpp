#include "loaders/MaterialXLoader.h"
#include "core/JSError.h"
#include "core/JSPromise.h"
#include "core/JSRegExp.h"
#include "loaders/FileLoader.h"
#include "loaders/NativeBlobURL.h"
#include "loaders/materialx/MaterialXArchive.h"
#include "loaders/materialx/MaterialXDocument.h"
#include "loaders/materialx/MaterialXLog.h"
#include "utils.h"

namespace {
using Value = JSValue;
using Args = std::vector<Value>;
Value arg(const Args& a, size_t index, Value fallback = {}) {
    return index < a.size() && !a[index].isUndefined() ? a[index] : fallback;
}
Value call(const Value& self, const char* method, const Args& args = {}) {
    return self.get(method).call(self, args);
}
Value resourcePath(const Value& base, const Value& url) {
    if (base.toBoolean())
        return base;
    if (url.type() == Value::Type::String) {
        return MaterialXLoader::resourcePath("", url.string());
    }
    auto index = call(url, "lastIndexOf", {"/"});
    return index.strictEquals(-1) ? Value("") : call(url, "slice", {0, index.toNumber() + 1});
}
void throwOnErrors(const Value& log, const Value& options) {
    if (options.get("throwOnErrors").strictEquals(false) || log.get("errors").length() == 0)
        return;
    const auto messages =
        call(log.get("errors"), "map",
             {Value::function([](const Value&, const Args& a,
                                 const Args&) -> Value { return arg(a, 0).get("message"); },
                              {}, "", 1)});
    auto details = call(messages, "join", {" "});
    throw JSThrownValue(nativeErrorConstructor().construct(
        {"THREE.MaterialXLoader: MaterialX translation failed with " +
         std::to_string(log.get("errors").length()) + " error(s). " + details.toString()}));
}
std::string decodeBytes(const Value& data) {
    auto view = NativeArray_detail::constructor(1).construct({data});
    auto bytes = std::get<Uint8Array>(NativeArray_detail::unwrap(view).storage());
    return NativeBlobURL::decodeText(std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
}
Value parseBuffer(Value self, const Args& a) {
    auto data = arg(a, 0), url = arg(a, 1, ""), options = arg(a, 2, Value::object());
    call(self, "dispose");
    Value text, archiveResolver = nullptr;
    if (data.toBoolean() &&
        (MaterialXArchive::isZipBuffer(data) ||
         !jsRegExpExec(createNativeRegExp(R"(\.mtlx\.zip$)", "i"), url).isNull())) {
        auto archive = MaterialXArchive::readMtlxArchive(data);
        text = archive.get("text");
        auto resolver = MaterialXArchive::createArchiveResolver(archive.get("files"));
        archiveResolver = resolver.get("resolve");
        self.set("archiveDisposer", resolver.get("dispose"));
    } else
        text = data.type() == Value::Type::String ? data : Value(decodeBytes(data));
    auto combined = Value::object();
    for (const auto& key : options.ownPropertyKeys()) {
        auto desc = options.getOwnPropertyDescriptor(key);
        if (!desc || !desc->enumerable.value_or(false))
            continue;
        JSPropertyDescriptor field;
        field.writable = field.enumerable = field.configurable = true;
        field.value = options.get(key);
        combined.defineProperty(key, field);
    }
    combined.set("archiveResolver", archiveResolver);
    auto path = options.get("path");
    combined.set("path", path.toBoolean() ? path : resourcePath(self.get("path"), url));
    return call(self, "_parse", {text, combined});
}
Value parseText(const Value& self, const Value& text, const Value& options) {
    auto log = nativeMaterialXLogConstructor().construct();
    auto manager = self.get("manager");
    auto path = options.get("path");
    if (!path.toBoolean())
        path = self.get("path");
    auto resolver = options.get("archiveResolver");
    auto doc = nativeMaterialXDocumentConstructor().construct(
        {manager, path, log, resolver.toBoolean() ? resolver : Value(nullptr), options.get("uvSpace")});
    auto parse = doc.get("parse");
    auto name = options.get("materialName");
    auto settings = Value::object();
    settings.set("interfaceValidator", options.get("interfaceValidator"));
    settings.set("nodeResolver", options.get("nodeResolver"));
    auto parsed = parse.call(doc, {text, name.toBoolean() ? name : Value(nullptr), settings});
    auto result = Value::object();
    result.set("document", doc);
    result.set("log", log);
    result.set("result", parsed);
    return result;
}
Value load(const Value& loader, const Args& a) {
    auto url = arg(a, 0), options = arg(a, 4, Value::object());
    auto failure = Value::function(
        [](const Value&, const Args& args, const Args& captures) -> Value {
            auto reason = arg(args, 0);
            if (captures[2].toBoolean())
                captures[2].call({}, {reason});
            else
                ThreeUtils::error({reason});
            call(captures[0].get("manager"), "itemError", {captures[1]});
            call(captures[0].get("manager"), "itemEnd", {captures[1]});
            return {};
        },
        {loader, url, arg(a, 3)}, "_onError", 1);
    call(loader.get("manager"), "itemStart", {url});
    auto file = nativeFileLoaderConstructor().construct({loader.get("manager")});
    file = call(file, "setPath", {loader.get("path")});
    file = call(file, "setResponseType", {"arraybuffer"});
    auto received = Value::function(
        [](const Value&, const Args& args, const Args& captures) -> Value {
            try {
                auto parsed =
                    call(captures[0], "_parseBuffer", {arg(args, 0), captures[1], captures[2]});
                auto finished = Value::function(
                    [](const Value&, const Args&, const Args& c) -> Value {
                        auto result = c[0].get("result"), log = c[0].get("log");
                        result.set("errors", log.get("errors"));
                        result.set("warnings", log.get("warnings"));
                        call(c[1], "_throwOnErrors", {log, c[2]});
                        c[3].call({}, {result});
                        call(c[1].get("manager"), "itemEnd", {c[4]});
                        return {};
                    },
                    {parsed, captures[0], captures[2], captures[3], captures[1]});
                auto ready = call(parsed.get("document"), "waitForResources");
                call(call(ready, "then", {finished}), "catch", {captures[4]});
            } catch (...) {
                captures[4].call({}, {nativeExceptionValue(std::current_exception())});
            }
            return {};
        },
        {loader, url, options, arg(a, 1), failure}, "", 1);
    call(file, "load", {url, received, arg(a, 2), failure});
    return loader;
}
Value loaderMethod(const Value& receiver, const Args& args, const Args& captures) {
    const auto& name = captures[0].string();
    auto self = receiver;
    if (name == "dispose") {
        if (self.get("archiveDisposer").toBoolean()) {
            call(self, "archiveDisposer");
            self.set("archiveDisposer", nullptr);
        }
        return self;
    }
    if (name == "_throwOnErrors") {
        throwOnErrors(arg(args, 0), arg(args, 1));
        return {};
    }
    if (name == "_parseBuffer")
        return parseBuffer(self, args);
    if (name == "_parse")
        return parseText(self, arg(args, 0), arg(args, 1, Value::object()));
    if (name == "load")
        return load(self, args);
    if (name == "loadAsync") {
        auto progress = arg(args, 1), options = arg(args, 2, Value::object());
        if (progress.isObject() && !progress.isCallable()) {
            options = progress;
            progress = {};
        }
        return createNativePromise(Value::function(
            [](const Value&, const Args& args, const Args& c) -> Value {
                call(c[0], "load", {c[1], arg(args, 0), c[2], arg(args, 1), c[3]});
                return {};
            },
            {self, arg(args, 0), progress, options}));
    }
    const bool buffer = name == "parseBuffer";
    const auto options = arg(args, buffer ? 2 : 1, Value::object());
    auto parsed = buffer ? call(self, "_parseBuffer", {arg(args, 0), arg(args, 1, ""), options})
                         : call(self, "_parse", {arg(args, 0), options});
    call(self, "_throwOnErrors", {parsed.get("log"), options});
    return parsed.get("result");
}
} // namespace

JSValue nativeMaterialXLoaderConstructor() {
    static thread_local JSWeakValue cached;
    if (auto ctor = cached.lock(); ctor && ctor->isConstructible())
        return *ctor;
    auto ctor = Value::builtinConstructor(
        [](const Value& target, const Args& a, const Args&) -> Value {
            auto self = nativeLoaderConstructor().construct({arg(a, 0)}, target);
            self.set("archiveDisposer", nullptr);
            return self;
        },
        {}, "MaterialXLoader", 1);
    ctor.setPrototype(nativeLoaderConstructor());
    auto proto = ctor.get("prototype");
    proto.setPrototype(Loader::prototype());
    for (auto [name, arity] : {std::pair{"dispose", 0},
                               {"load", 4},
                               {"loadAsync", 2},
                               {"parseBuffer", 1},
                               {"_parseBuffer", 1},
                               {"parse", 1},
                               {"_parse", 1},
                               {"_throwOnErrors", 2}}) {
        JSPropertyDescriptor method;
        method.writable = method.configurable = true;
        method.value = Value::function(loaderMethod, {name}, name, arity);
        proto.defineProperty(name, method);
    }
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(ctor);
    return ctor;
}

MaterialXLoader::MaterialXLoader(JSValue manager)
    : Loader(nativeMaterialXLoaderConstructor().construct({manager}), Existing{}) {}
MaterialXLoader& MaterialXLoader::dispose() {
    call(object_, "dispose");
    return *this;
}
JSValue MaterialXLoader::parse(JSValue text) {
    return call(object_, "parse", {text});
}
JSValue MaterialXLoader::parse(JSValue text, JSValue options) {
    return call(object_, "parse", {text, options});
}
JSValue MaterialXLoader::parseBuffer(JSValue data, JSValue url, JSValue options) {
    return call(object_, "parseBuffer", {data, url, options});
}
JSValue MaterialXLoader::load(JSValue url, JSValue onLoad, JSValue progress, JSValue error) {
    return call(object_, "load", {url, onLoad, progress, error});
}
JSValue MaterialXLoader::load(JSValue url, JSValue onLoad, JSValue progress, JSValue error,
                              JSValue options) {
    return call(object_, "load", {url, onLoad, progress, error, options});
}
JSValue MaterialXLoader::loadAsync(JSValue url, JSValue progress, JSValue options) {
    return call(object_, "loadAsync", {url, progress, options});
}

std::string MaterialXLoader::resourcePath(const std::string& path, const std::string& url) {
    if (!path.empty())
        return path;
    const auto index = url.rfind('/');
    return index == std::string::npos ? std::string{} : url.substr(0, index + 1);
}
