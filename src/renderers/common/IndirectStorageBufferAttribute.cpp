// Pinned src/renderers/common/IndirectStorageBufferAttribute.js SHA-256: 13e90d5b70f669b1c0692ddfa5528c96433d657c5ba2cdaab9dd38872c5b7f95
#include "renderers/common/IndirectStorageBufferAttribute.h"

#include "core/JSGlobal.h"
#include "nodes/utils/UtilityNodeRuntime.h"
#include "renderers/common/StorageBufferAttribute.h"

namespace {
using UtilityNodeRuntime::Args;
using UtilityNodeRuntime::arg;
using UtilityNodeRuntime::own;
using UtilityNodeRuntime::superConstruct;

constexpr auto classSource =
    "class IndirectStorageBufferAttribute extends StorageBufferAttribute {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new storage buffer attribute.\r\n"
    "\t *\r\n"
    "\t * @param {number|Uint32Array} count - The item count. It is also valid to pass a `Uint32Array` as an argument.\r\n"
    "\t * The subsequent parameter is then obsolete.\r\n"
    "\t * @param {number} itemSize - The item size.\r\n"
    "\t */\r\n"
    "\tconstructor( count, itemSize ) {\r\n"
    "\r\n"
    "\t\tsuper( count, itemSize, Uint32Array );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This flag can be used for type testing.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @readonly\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.isIndirectStorageBufferAttribute = true;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

JSWeakValue& lexical() {
    static thread_local JSWeakValue weak;
    return weak;
}

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = superConstruct(target, captures, {arg(args, 0), arg(args, 1), nativeGlobalBinding("Uint32Array")});
    self.set("isIndirectStorageBufferAttribute", true);
    return self;
}
} // namespace

JSValue nativeIndirectStorageBufferAttributeModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "IndirectStorageBufferAttribute module");

    const auto base = nativeStorageBufferAttributeConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {holder}, "IndirectStorageBufferAttribute", 2);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    constructor.get("prototype").setPrototype(base.get("prototype"));
    constructor.setFunctionSourceText(classSource);

    const auto bindings = JSValue::object(nullptr);
    own(bindings, "default", constructor);
    bindings.retainForHeapLifetime();
    lexical() = JSWeakValue(bindings);

    const auto module = JSValue::object();
    own(module, "default", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeIndirectStorageBufferAttributeBinding(const std::string& name) {
    const auto keeper = nativeIndirectStorageBufferAttributeModule();
    return lexical().lock()->get(name);
}

JSValue nativeIndirectStorageBufferAttributeConstructor() {
    return nativeIndirectStorageBufferAttributeBinding("default");
}
