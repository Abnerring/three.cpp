#include "objects/ClippingGroup.h"

ClippingGroup::ClippingGroup() { isClippingGroup = true; }
std::shared_ptr<Object3D> ClippingGroup::clone(bool recursive) const {
    auto result = std::make_shared<ClippingGroup>();
    result->copy(*this, recursive);
    return result;
}
std::optional<JsonValue> ClippingGroup::propertyValue(const std::string& property) const {
    if (property == "isClippingGroup") return isClippingGroup;
    if (property == "enabled") return enabled.toJSON();
    if (property == "clipIntersection") return clipIntersection.toJSON();
    if (property == "clipShadows") return clipShadows.toJSON();
    return Group::propertyValue(property);
}

namespace {
using Args = std::vector<JSValue>;
constexpr char classSource[] =
    "class ClippingGroup extends Group {\r\n\r\n"
    "\t/**\r\n\t * Constructs a new clipping group.\r\n\t */\r\n\tconstructor() {\r\n\r\n"
    "\t\tsuper();\r\n\r\n"
    "\t\t/**\r\n\t\t * This flag can be used for type testing.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @readonly\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.isClippingGroup = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * An array with clipping planes.\r\n\t\t *\r\n\t\t * @type {Array<Plane>}\r\n\t\t */\r\n\t\tthis.clippingPlanes = [];\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether clipping should be enabled or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n\t\tthis.enabled = true;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the intersection of the clipping planes is used to clip objects, rather than their union.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.clipIntersection = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether shadows should be clipped or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.clipShadows = false;\r\n\r\n"
    "\t}\r\n\r\n"
    "}";

JSValue constructClippingGroup(const JSValue& newTarget, const Args&, const Args& captures) {
    const auto super = captures[0].get("constructor").getPrototype();
    auto group = super.construct({}, newTarget);
    group.set("isClippingGroup", true);
    group.set("clippingPlanes", JSValue::array());
    group.set("enabled", true);
    group.set("clipIntersection", false);
    group.set("clipShadows", false);
    return group;
}
} // namespace

JSValue nativeClippingGroupConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;

    const auto base = nativeGroupConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(constructClippingGroup, {home}, "ClippingGroup", 0);
    home.set("constructor", constructor);
    constructor.setPrototype(base);
    constructor.get("prototype").setPrototype(base.get("prototype"));
    constructor.setFunctionSourceText(classSource);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
