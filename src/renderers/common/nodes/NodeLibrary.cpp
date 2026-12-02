#include "renderers/common/nodes/NodeLibrary.h"
#include "core/JSError.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "materials/MaterialClassRuntime.h"
#include "utils.h"

namespace {
using Args = std::vector<JSValue>;
using MaterialClassRuntime::arg;

JSValue call(const JSValue& self, const char* method, const Args& args) {
    return self.get(method).call(self, args);
}
JSValue orNull(const JSValue& value) {
    return value.toBoolean() ? value : JSValue(nullptr);
}

JSValue fromMaterial(const JSValue& self, const Args& args, const Args&) {
    const auto material = arg(args, 0);
    if (material.get("isNodeMaterial").toBoolean()) return material;
    const auto ctor = call(self, "getMaterialNodeClass", {material.get("type")});
    if (ctor.isNull()) return nullptr;
    auto result = ctor.construct();
    MaterialClassRuntime::forIn(material, [&](const std::string& key) { result.set(key, material.get(key)); });
    return result;
}

JSValue addType(const JSValue&, const Args& args, const Args&) {
    const auto nodeClass = arg(args, 0), type = arg(args, 1), library = arg(args, 2);
    if (call(library, "has", {type}).toBoolean()) {
        ThreeUtils::warn({"Redefinition of node " + type.toString()});
        return {};
    }
    if (!nodeClass.isCallable()) {
        throw JSThrownValue(nativeErrorConstructor().construct({
            "THREE.NodeLibrary: Node class " + nodeClass.get("name").toString() + " is not a class."}));
    }
    if (type.isCallable() || type.isObject() || type.isNull()) {
        throw JSThrownValue(nativeErrorConstructor().construct({
            "THREE.NodeLibrary: Base class " + type.toString() + " is not a class."}));
    }
    call(library, "set", {type, nodeClass});
    return {};
}
JSValue addMapping(const JSValue& self, const Args& args, const Args& captures) {
    call(self, "addType", {arg(args, 0), arg(args, 1), self.get(captures[0])});
    return {};
}
JSValue getMapping(const JSValue& self, const Args& args, const Args& captures) {
    return orNull(call(self.get(captures[0]), "get", {arg(args, 0)}));
}
JSValue getLightNodeClass(const JSValue&, const Args& args, const Args&) {
    ThreeUtils::warnOnce({"NodeLibrary: \"getLightNodeClass()\" has been deprecated. Use \"Light.registerNode()\" to assign light node classes instead."});
    return orNull(arg(args, 0).get("prototype").get("_lightNode"));
}
JSValue addLight(const JSValue&, const Args& args, const Args&) {
    ThreeUtils::warnOnce({"NodeLibrary: \"addLight()\" has been deprecated. Use \"Light.registerNode()\" instead."});
    call(arg(args, 1), "registerNode", {arg(args, 0)});
    return {};
}
} // namespace

JSValue nativeNodeLibraryConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto ctor = cached.lock(); ctor && ctor->isConstructible()) return *ctor;
    auto ctor = JSValue::constructor([](const JSValue& receiver, const Args&, const Args&) -> JSValue {
        auto self = receiver;
        self.set("materialNodes", createNativeMap());
        self.set("toneMappingNodes", createNativeMap());
        return {};
    }, {}, "NodeLibrary", 0);
    auto proto = ctor.get("prototype");
    auto method = [&](const char* name, unsigned length, JSValue::NativeFunction body, Args captures = {}) {
        JSPropertyDescriptor p;
        p.writable = p.configurable = true;
        p.value = JSValue::function(body, captures, name, length);
        proto.defineProperty(name, p);
    };
    method("fromMaterial", 1, fromMaterial);
    method("addToneMapping", 2, addMapping, {"toneMappingNodes"});
    method("getToneMappingFunction", 1, getMapping, {"toneMappingNodes"});
    method("getMaterialNodeClass", 1, getMapping, {"materialNodes"});
    method("addMaterial", 2, addMapping, {"materialNodes"});
    method("getLightNodeClass", 1, getLightNodeClass);
    method("addLight", 2, addLight);
    method("addType", 3, addType);
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(ctor);
    return ctor;
}
