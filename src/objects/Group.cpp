#include "objects/Group.h"

namespace {
using Args = std::vector<JSValue>;
constexpr char classSource[] =
    "class Group extends Object3D {\r\n\r\n"
    "\tconstructor() {\r\n\r\n"
    "\t\tsuper();\r\n\r\n"
    "\t\t/**\r\n\t\t * This flag can be used for type testing.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @readonly\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.isGroup = true;\r\n\r\n"
    "\t\tthis.type = 'Group';\r\n\r\n"
    "\t}\r\n\r\n"
    "}";

JSValue constructGroup(const JSValue& newTarget, const Args&, const Args& captures) {
    const auto super = captures[0].get("constructor").getPrototype();
    auto group = super.construct({}, newTarget);
    group.set("isGroup", true);
    group.set("type", "Group");
    return group;
}
} // namespace

JSValue nativeGroupConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;

    const auto base = nativeObject3DConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(constructGroup, {home}, "Group", 0);
    home.set("constructor", constructor);
    constructor.setPrototype(base);
    constructor.get("prototype").setPrototype(base.get("prototype"));
    constructor.setFunctionSourceText(classSource);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
