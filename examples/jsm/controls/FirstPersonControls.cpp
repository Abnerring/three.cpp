#include "controls/FirstPersonControls.h"

#include "extras/Controls.h"
#include "extras/ControlsHost.h"
#include "geometries/GeometryRuntime.h"
#include "math/MathUtils.h"
#include "math/Spherical.h"
#include "math/Vector3.h"

#include <iostream>
#include <memory>
#include <string_view>

// Native port of examples/jsm/controls/FirstPersonControls.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
// Pinned FirstPersonControls.js SHA-256: 86c61b4a55824585421989125126e7443359288f99326d5a7eaa4d2ec83cce96
namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;
using GeometryRuntime::setReference;

struct Invocation {
    JSValue receiver;
    JSValue function;

    Invocation(JSValue object, const JSValue& key) : receiver(std::move(object)), function(receiver.get(key)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

JSValue onPointerDown(const JSValue& self, const Args& args, const Args&) {
    const auto event = arg(args, 0);
    if (!self.get("domElement").strictEquals(nativeControlsHostBinding("document"))) {
        Invocation{self.get("domElement"), "focus"}();
    }
    Invocation{self.get("domElement"), "setPointerCapture"}({event.get("pointerId")});
    setReference(self, "_pointerCount", self.get("_pointerCount").toNumber() + 1);

    if (event.get("pointerType").strictEquals("touch")) {
        setReference(self, "_pointerForward", self.get("_pointerCount").strictEquals(1));
        setReference(self, "_pointerBackward", binary(">=", self.get("_pointerCount"), 2));
    } else {
        const auto button = event.get("button");
        if (button.strictEquals(0) && !self.get("_keyForward").toBoolean() && !self.get("_keyBackward").toBoolean()) {
            setReference(self, "_pointerForward", true);
        } else if (button.strictEquals(2) && !self.get("_keyForward").toBoolean() && !self.get("_keyBackward").toBoolean()) {
            setReference(self, "_pointerBackward", true);
        }
    }

    setReference(self, "_pointerDownX", event.get("pageX"));
    setReference(self, "_pointerDownY", event.get("pageY"));
    setReference(self, "_pointerX", 0);
    setReference(self, "_pointerY", 0);
    setReference(self, "mouseDragOn", true);
    return {};
}

JSValue onPointerUp(const JSValue& self, const Args& args, const Args&) {
    if (self.get("mouseDragOn").strictEquals(false)) return {};

    const auto event = arg(args, 0);
    Invocation{self.get("domElement"), "releasePointerCapture"}({event.get("pointerId")});
    setReference(self, "_pointerCount", self.get("_pointerCount").toNumber() - 1);

    if (event.get("pointerType").strictEquals("touch")) {
        setReference(self, "_pointerForward", self.get("_pointerCount").strictEquals(1));
        setReference(self, "_pointerBackward", false);
    } else {
        const auto button = event.get("button");
        if (button.strictEquals(0)) setReference(self, "_pointerForward", false);
        else if (button.strictEquals(2)) setReference(self, "_pointerBackward", false);
    }

    setReference(self, "_pointerX", 0);
    setReference(self, "_pointerY", 0);
    if (self.get("_pointerCount").strictEquals(0)) setReference(self, "mouseDragOn", false);
    return {};
}

JSValue onPointerMove(const JSValue& self, const Args& args, const Args&) {
    if (self.get("mouseDragOn").strictEquals(false)) return {};

    const auto event = arg(args, 0);
    const auto x = event.get("pageX");
    setReference(self, "_pointerX", binary("-", x, self.get("_pointerDownX")));
    const auto y = event.get("pageY");
    setReference(self, "_pointerY", binary("-", y, self.get("_pointerDownY")));
    return {};
}

JSValue keyboardEvent(const JSValue& self, const JSValue& event, bool pressed) {
    const auto code = event.get("code");
    if (code.strictEquals("ArrowUp") || code.strictEquals("KeyW")) setReference(self, "_keyForward", pressed);
    else if (code.strictEquals("ArrowLeft") || code.strictEquals("KeyA")) setReference(self, "_moveLeft", pressed);
    else if (code.strictEquals("ArrowDown") || code.strictEquals("KeyS")) setReference(self, "_keyBackward", pressed);
    else if (code.strictEquals("ArrowRight") || code.strictEquals("KeyD")) setReference(self, "_moveRight", pressed);
    else if (code.strictEquals("KeyR")) setReference(self, "_moveUp", pressed);
    else if (code.strictEquals("KeyF")) setReference(self, "_moveDown", pressed);
    return {};
}

JSValue onKeyDown(const JSValue& self, const Args& args, const Args&) {
    return keyboardEvent(self, arg(args, 0), true);
}

JSValue onKeyUp(const JSValue& self, const Args& args, const Args&) {
    return keyboardEvent(self, arg(args, 0), false);
}

JSValue onContextMenu(const JSValue& self, const Args& args, const Args&) {
    if (!self.get("enabled").strictEquals(false)) Invocation{arg(args, 0), "preventDefault"}();
    return {};
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto object = arg(args, 0);
    const auto argument = arg(args, 1);
    const auto element = argument.isUndefined() ? JSValue(nullptr) : argument;
    const auto parent = module.get("FirstPersonControls").getPrototype();
    const auto self = parent.construct({object, element}, newTarget);

    const std::pair<const char*, JSValue> options[] = {
        {"movementSpeed", 1}, {"lookSpeed", 0.005}, {"dampingFactor", 0.1},
        {"lookVertical", true}, {"autoForward", false}, {"heightSpeed", false},
        {"heightCoef", 1}, {"heightMin", 0}, {"heightMax", 1}, {"constrainVertical", false},
        {"verticalMin", 0}, {"verticalMax", nativeGlobalBinding("Math").get("PI")}, {"mouseDragOn", false}
    };
    for (const auto& [key, value] : options) setReference(self, key, value);
    setReference(self, "_velocity", module.get("Vector3").construct());
    for (const auto* key : {"_pointerX", "_pointerY", "_pointerDownX", "_pointerDownY", "_pointerCount"}) {
        setReference(self, key, 0);
    }
    for (const auto* key : {"_keyForward", "_keyBackward", "_pointerForward", "_pointerBackward", "_moveLeft", "_moveRight", "_moveUp", "_moveDown"}) {
        setReference(self, key, false);
    }
    for (const auto* key : {"_lat", "_lon", "_lonVelocity", "_latVelocity"}) setReference(self, key, 0);

    for (const auto* name : {"onPointerMove", "onPointerDown", "onPointerUp", "onContextMenu", "onKeyDown", "onKeyUp"}) {
        const auto listener = module.get(name);
        setReference(self, std::string("_") + name, Invocation{listener, "bind"}({self}));
    }
    if (!element.isNull()) Invocation{self, "connect"}({element});
    Invocation{self, "_setOrientation"}();
    return self;
}

void updateListeners(const JSValue& self, const char* method) {
    Invocation{nativeControlsHostBinding("window"), method}({"keydown", self.get("_onKeyDown")});
    Invocation{nativeControlsHostBinding("window"), method}({"keyup", self.get("_onKeyUp")});
    Invocation{self.get("domElement"), method}({"pointerdown", self.get("_onPointerDown")});
    Invocation{self.get("domElement"), method}({"contextmenu", self.get("_onContextMenu")});

    const auto document = self.get("domElement").get("ownerDocument");
    Invocation{document, method}({"pointermove", self.get("_onPointerMove")});
    Invocation{document, method}({"pointerup", self.get("_onPointerUp")});
    Invocation{document, method}({"pointercancel", self.get("_onPointerUp")});
}

JSValue connect(const JSValue& self, const Args& args, const Args& captures) {
    const auto parent = captures[0].get("FirstPersonControls").get("prototype").getPrototype();
    parent.get("connect", self).call(self, {arg(args, 0)});
    updateListeners(self, "addEventListener");
    setReference(self.get("domElement").get("style"), "touchAction", "none");
    return {};
}

JSValue disconnect(const JSValue& self, const Args&, const Args&) {
    updateListeners(self, "removeEventListener");
    setReference(self.get("domElement").get("style"), "touchAction", "");
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    Invocation{self, "disconnect"}();
    return {};
}

JSValue lookAt(const JSValue& self, const Args& args, const Args& captures) {
    const auto target = captures[0].get("_target");
    const auto x = arg(args, 0);
    if (x.get("isVector3").toBoolean()) Invocation{target, "copy"}({x});
    else Invocation{target, "set"}({x, arg(args, 1), arg(args, 2)});

    Invocation{self.get("object"), "lookAt"}({target});
    Invocation{self, "_setOrientation"}();
    return self;
}

JSValue update(const JSValue& self, const Args& args, const Args& captures) {
    if (self.get("enabled").strictEquals(false)) return {};

    const auto& module = captures[0];
    const auto delta = arg(args, 0);
    const auto math = nativeGlobalBinding("Math");
    const auto mathUtils = module.get("MathUtils");
    const auto axis = [&](const char* positive, const char* negative) {
        const int forward = self.get(positive).toBoolean() ? 1 : 0;
        return forward - (self.get(negative).toBoolean() ? 1 : 0);
    };
    double drive = axis("_keyForward", "_keyBackward");
    int lookMove = axis("_pointerForward", "_pointerBackward");
    if (self.get("autoForward").toBoolean() && drive == 0 && lookMove == 0) lookMove = 1;

    auto forwardSpeed = self.get("movementSpeed");
    if (self.get("heightSpeed").toBoolean()) {
        const auto y = Invocation{mathUtils, "clamp"}({self.get("object").get("position").get("y"), self.get("heightMin"), self.get("heightMax")});
        const auto height = binary("-", y, self.get("heightMin")).toNumber();
        forwardSpeed = binary("+", forwardSpeed, height * self.get("heightCoef").toNumber());
    }

    // Keys use world height and the heading alone. Pointer and touch use the camera quaternion.
    const auto yaw = Invocation{mathUtils, "degToRad"}({self.get("_lon")});
    const auto sinYaw = Invocation{math, "sin"}({yaw}).toNumber();
    const auto cosYaw = Invocation{math, "cos"}({yaw}).toNumber();
    double strafe = axis("_moveRight", "_moveLeft");
    double climb = axis("_moveUp", "_moveDown");
    const auto length = Invocation{math, "sqrt"}({strafe * strafe + climb * climb + drive * drive});
    const auto keyScale = 1 / Invocation{math, "max"}({1, length}).toNumber();
    strafe *= self.get("movementSpeed").toNumber() * keyScale;
    climb *= self.get("movementSpeed").toNumber() * keyScale;
    drive *= (drive > 0 ? forwardSpeed : self.get("movementSpeed")).toNumber() * keyScale;

    const auto targetVelocity = module.get("_targetVelocity");
    Invocation{targetVelocity, "set"}({sinYaw * drive - cosYaw * strafe, climb, cosYaw * drive + sinYaw * strafe});
    if (lookMove != 0) {
        const auto direction = module.get("_lookDirection");
        const auto resetDirection = Invocation{direction, "set"}({0, 0, -1});
        Invocation{resetDirection, "applyQuaternion"}({self.get("object").get("quaternion")});
        Invocation{targetVelocity, "addScaledVector"}({direction, lookMove * (lookMove > 0 ? forwardSpeed : self.get("movementSpeed")).toNumber()});
    }

    Invocation{self.get("_velocity"), "lerp"}({targetVelocity, self.get("dampingFactor")});
    Invocation{self.get("object").get("position"), "addScaledVector"}({self.get("_velocity"), delta});

    double verticalLookRatio = 1;
    if (self.get("constrainVertical").toBoolean()) {
        const auto pi = math.get("PI").toNumber();
        const auto max = self.get("verticalMax");
        verticalLookRatio = pi / binary("-", max, self.get("verticalMin")).toNumber();
    }

    const auto lookVelocity = [&](const char* coordinate) {
        const auto pointer = -self.get(coordinate).toNumber();
        return pointer * self.get("lookSpeed").toNumber();
    };
    const auto targetLon = self.get("mouseDragOn").toBoolean() ? lookVelocity("_pointerX") : 0;
    const auto targetLat = self.get("mouseDragOn").toBoolean() && self.get("lookVertical").toBoolean()
                               ? lookVelocity("_pointerY") * verticalLookRatio : 0;
    setReference(self, "_lonVelocity", Invocation{mathUtils, "lerp"}({self.get("_lonVelocity"), targetLon, self.get("dampingFactor")}));
    setReference(self, "_latVelocity", Invocation{mathUtils, "lerp"}({self.get("_latVelocity"), targetLat, self.get("dampingFactor")}));

    const auto lon = self.get("_lon");
    setReference(self, "_lon", binary("+", lon, binary("*", self.get("_lonVelocity"), delta)));
    const auto lat = self.get("_lat");
    setReference(self, "_lat", binary("+", lat, binary("*", self.get("_latVelocity"), delta)));
    setReference(self, "_lat", Invocation{math, "max"}({-85, Invocation{math, "min"}({85, self.get("_lat")})}));

    auto phi = Invocation{mathUtils, "degToRad"}({binary("-", 90, self.get("_lat"))});
    const auto theta = Invocation{mathUtils, "degToRad"}({self.get("_lon")});
    if (self.get("constrainVertical").toBoolean()) {
        phi = Invocation{mathUtils, "mapLinear"}({phi, 0, math.get("PI"), self.get("verticalMin"), self.get("verticalMax")});
    }

    const auto position = self.get("object").get("position");
    const auto targetPosition = Invocation{module.get("_targetPosition"), "setFromSphericalCoords"}({1, phi, theta});
    Invocation{targetPosition, "add"}({position});
    Invocation{self.get("object"), "lookAt"}({module.get("_targetPosition")});
    return {};
}

JSValue setOrientation(const JSValue& self, const Args&, const Args& captures) {
    const auto& module = captures[0];
    const auto quaternion = self.get("object").get("quaternion");
    const auto direction = module.get("_lookDirection");
    const auto resetDirection = Invocation{direction, "set"}({0, 0, -1});
    Invocation{resetDirection, "applyQuaternion"}({quaternion});

    const auto spherical = std::static_pointer_cast<Spherical>(module.get("_spherical").hostPayload("FirstPersonControls.Spherical"));
    const auto x = direction.get("x");
    const auto y = direction.get("y");
    const auto z = direction.get("z");
    spherical->setFromCartesianCoords(x.toNumber(), y.toNumber(), z.toNumber());
    const auto mathUtils = module.get("MathUtils");
    setReference(self, "_lat", binary("-", 90, Invocation{mathUtils, "radToDeg"}({spherical->phi})));
    setReference(self, "_lon", Invocation{mathUtils, "radToDeg"}({spherical->theta}));
    return {};
}

JSValue handleResize(const JSValue&, const Args&, const Args&) {
    constexpr const char* warning = "THREE.FirstPersonControls: handleResize() has been removed.";
    const auto global = nativeGlobalObject();
    if (global.has("console")) Invocation{global.get("console"), "warn"}({warning});
    else std::clog << warning << '\n';
    return {};
}

std::string_view firstPersonSource();

void defineMethod(JSValue prototype, const char* name, JSValue::NativeFunction callback,
                  unsigned length, const JSValue& module) {
    auto method = JSValue::function(callback, {module}, name, length);
    const auto source = firstPersonSource();
    const auto start = source.find(std::string("\r\n\t") + name + "(") + 3;
    const auto end = source.find("\r\n\t}", start) + 4;
    method.setFunctionSourceText(std::string(source.substr(start, end - start)));
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeFirstPersonControlsModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "FirstPersonControls");

    const auto parent = nativeControlsConstructor();
    auto module = JSValue::object(nullptr);
    const auto vector = nativeVector3Constructor();
    own(module, "Vector3", vector);
    own(module, "MathUtils", nativeMathUtilsBinding("MathUtils"));
    for (const auto* key : {"_lookDirection", "_target", "_targetPosition", "_targetVelocity"}) own(module, key, vector.construct());
    const auto spherical = std::make_shared<Spherical>();
    own(module, "_spherical", JSValue::hostObject(spherical, spherical.get(), "FirstPersonControls.Spherical"));
    own(module, "onPointerMove", JSValue::function(onPointerMove, {}, "onPointerMove", 1));
    own(module, "onPointerDown", JSValue::function(onPointerDown, {}, "onPointerDown", 1));
    own(module, "onPointerUp", JSValue::function(onPointerUp, {}, "onPointerUp", 1));
    own(module, "onContextMenu", JSValue::function(onContextMenu, {}, "onContextMenu", 1));
    own(module, "onKeyDown", JSValue::function(onKeyDown, {}, "onKeyDown", 1));
    own(module, "onKeyUp", JSValue::function(onKeyUp, {}, "onKeyUp", 1));

    auto constructor = JSValue::builtinConstructor(construct, {module}, "FirstPersonControls", 1);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(std::string(firstPersonSource()));
    own(module, "FirstPersonControls", constructor);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    defineMethod(prototype, "connect", connect, 1, module);
    defineMethod(prototype, "disconnect", disconnect, 0, module);
    defineMethod(prototype, "dispose", dispose, 0, module);
    defineMethod(prototype, "lookAt", lookAt, 3, module);
    defineMethod(prototype, "update", update, 1, module);
    defineMethod(prototype, "_setOrientation", setOrientation, 0, module);
    defineMethod(prototype, "handleResize", handleResize, 0, module);

    auto facade = JSValue::object();
    own(facade, "FirstPersonControls", constructor);
    facade.retainForHeapLifetime();
    cache = JSWeakValue(facade);
    return facade;
}

JSValue nativeFirstPersonControlsBinding(const std::string& name) {
    return nativeFirstPersonControlsModule().get(name);
}

JSValue nativeFirstPersonControlsConstructor() {
    return nativeFirstPersonControlsBinding("FirstPersonControls");
}

namespace {
// Source text is retained for Function.prototype.toString().
std::string_view firstPersonSource() {
    return
        "class FirstPersonControls extends Controls {\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Constructs a new controls instance.\r\n"
        "\t *\r\n"
        "\t * @param {Object3D} object - The object that is managed by the controls.\r\n"
        "\t * @param {?HTMLElement} domElement - The HTML element used for event listeners.\r\n"
        "\t */\r\n"
        "\tconstructor( object, domElement = null ) {\r\n"
        "\r\n"
        "\t\tsuper( object, domElement );\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * The movement speed.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 1\r\n"
        "\t\t */\r\n"
        "\t\tthis.movementSpeed = 1.0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * The look around speed.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0.005\r\n"
        "\t\t */\r\n"
        "\t\tthis.lookSpeed = 0.005;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * How quickly the movement and look velocity catches up to the input. Lower\r\n"
        "\t\t * values feel heavier (more inertia), `1` disables damping.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0.1\r\n"
        "\t\t */\r\n"
        "\t\tthis.dampingFactor = 0.1;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether it's possible to vertically look around or not.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @default true\r\n"
        "\t\t */\r\n"
        "\t\tthis.lookVertical = true;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether the camera is automatically moved forward or not.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @default false\r\n"
        "\t\t */\r\n"
        "\t\tthis.autoForward = false;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether or not the camera's height influences the forward movement speed.\r\n"
        "\t\t * Use the properties `heightCoef`, `heightMin` and `heightMax` for configuration.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @default false\r\n"
        "\t\t */\r\n"
        "\t\tthis.heightSpeed = false;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Determines how much faster the camera moves when it's y-component is near `heightMax`.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 1\r\n"
        "\t\t */\r\n"
        "\t\tthis.heightCoef = 1.0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Lower camera height limit used for movement speed adjustment.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0\r\n"
        "\t\t */\r\n"
        "\t\tthis.heightMin = 0.0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Upper camera height limit used for movement speed adjustment.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 1\r\n"
        "\t\t */\r\n"
        "\t\tthis.heightMax = 1.0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether or not looking around is vertically constrained by `verticalMin` and `verticalMax`.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @default false\r\n"
        "\t\t */\r\n"
        "\t\tthis.constrainVertical = false;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * How far you can vertically look around, lower limit. Range is `0` to `Math.PI` in radians.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0\r\n"
        "\t\t */\r\n"
        "\t\tthis.verticalMin = 0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * How far you can vertically look around, upper limit. Range is `0` to `Math.PI` in radians.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0\r\n"
        "\t\t */\r\n"
        "\t\tthis.verticalMax = Math.PI;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether the mouse is pressed down or not.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @readonly\r\n"
        "\t\t * @default false\r\n"
        "\t\t */\r\n"
        "\t\tthis.mouseDragOn = false;\r\n"
        "\r\n"
        "\t\t// internals\r\n"
        "\r\n"
        "\t\tthis._velocity = new Vector3();\r\n"
        "\r\n"
        "\t\tthis._pointerX = 0;\r\n"
        "\t\tthis._pointerY = 0;\r\n"
        "\r\n"
        "\t\tthis._pointerDownX = 0;\r\n"
        "\t\tthis._pointerDownY = 0;\r\n"
        "\r\n"
        "\t\tthis._pointerCount = 0;\r\n"
        "\r\n"
        "\t\t// forward / backward come from keys and the pointer, tracked per source so they don't\r\n"
        "\t\t// clobber: while a forward / backward key is held, a click only looks\r\n"
        "\t\tthis._keyForward = false;\r\n"
        "\t\tthis._keyBackward = false;\r\n"
        "\t\tthis._pointerForward = false;\r\n"
        "\t\tthis._pointerBackward = false;\r\n"
        "\t\tthis._moveLeft = false;\r\n"
        "\t\tthis._moveRight = false;\r\n"
        "\t\tthis._moveUp = false;\r\n"
        "\t\tthis._moveDown = false;\r\n"
        "\r\n"
        "\t\tthis._lat = 0;\r\n"
        "\t\tthis._lon = 0;\r\n"
        "\r\n"
        "\t\tthis._lonVelocity = 0;\r\n"
        "\t\tthis._latVelocity = 0;\r\n"
        "\r\n"
        "\t\t// event listeners\r\n"
        "\r\n"
        "\t\tthis._onPointerMove = onPointerMove.bind( this );\r\n"
        "\t\tthis._onPointerDown = onPointerDown.bind( this );\r\n"
        "\t\tthis._onPointerUp = onPointerUp.bind( this );\r\n"
        "\t\tthis._onContextMenu = onContextMenu.bind( this );\r\n"
        "\t\tthis._onKeyDown = onKeyDown.bind( this );\r\n"
        "\t\tthis._onKeyUp = onKeyUp.bind( this );\r\n"
        "\r\n"
        "\t\t//\r\n"
        "\r\n"
        "\t\tif ( domElement !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis.connect( domElement );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tthis._setOrientation();\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tconnect( element ) {\r\n"
        "\r\n"
        "\t\tsuper.connect( element );\r\n"
        "\r\n"
        "\t\twindow.addEventListener( 'keydown', this._onKeyDown );\r\n"
        "\t\twindow.addEventListener( 'keyup', this._onKeyUp );\r\n"
        "\r\n"
        "\t\tthis.domElement.addEventListener( 'pointerdown', this._onPointerDown );\r\n"
        "\t\tthis.domElement.addEventListener( 'contextmenu', this._onContextMenu );\r\n"
        "\r\n"
        "\t\tconst { ownerDocument } = this.domElement;\r\n"
        "\r\n"
        "\t\townerDocument.addEventListener( 'pointermove', this._onPointerMove );\r\n"
        "\t\townerDocument.addEventListener( 'pointerup', this._onPointerUp );\r\n"
        "\t\townerDocument.addEventListener( 'pointercancel', this._onPointerUp );\r\n"
        "\r\n"
        "\t\tthis.domElement.style.touchAction = 'none'; // Disable touch scroll\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tdisconnect() {\r\n"
        "\r\n"
        "\t\twindow.removeEventListener( 'keydown', this._onKeyDown );\r\n"
        "\t\twindow.removeEventListener( 'keyup', this._onKeyUp );\r\n"
        "\r\n"
        "\t\tthis.domElement.removeEventListener( 'pointerdown', this._onPointerDown );\r\n"
        "\t\tthis.domElement.removeEventListener( 'contextmenu', this._onContextMenu );\r\n"
        "\r\n"
        "\t\tconst { ownerDocument } = this.domElement;\r\n"
        "\r\n"
        "\t\townerDocument.removeEventListener( 'pointermove', this._onPointerMove );\r\n"
        "\t\townerDocument.removeEventListener( 'pointerup', this._onPointerUp );\r\n"
        "\t\townerDocument.removeEventListener( 'pointercancel', this._onPointerUp );\r\n"
        "\r\n"
        "\t\tthis.domElement.style.touchAction = ''; // Restore touch scroll\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tdispose() {\r\n"
        "\r\n"
        "\t\tthis.disconnect();\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Rotates the camera towards the defined target position.\r\n"
        "\t *\r\n"
        "\t * @param {number|Vector3} x - The x coordinate of the target position or alternatively a vector representing the target position.\r\n"
        "\t * @param {number} y - The y coordinate of the target position.\r\n"
        "\t * @param {number} z - The z coordinate of the target position.\r\n"
        "\t * @return {FirstPersonControls} A reference to this controls.\r\n"
        "\t */\r\n"
        "\tlookAt( x, y, z ) {\r\n"
        "\r\n"
        "\t\tif ( x.isVector3 ) {\r\n"
        "\r\n"
        "\t\t\t_target.copy( x );\r\n"
        "\r\n"
        "\t\t} else {\r\n"
        "\r\n"
        "\t\t\t_target.set( x, y, z );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tthis.object.lookAt( _target );\r\n"
        "\r\n"
        "\t\tthis._setOrientation();\r\n"
        "\r\n"
        "\t\treturn this;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tupdate( delta ) {\r\n"
        "\r\n"
        "\t\tif ( this.enabled === false ) return;\r\n"
        "\r\n"
        "\t\tlet drive = ( this._keyForward ? 1 : 0 ) - ( this._keyBackward ? 1 : 0 );\r\n"
        "\t\tlet lookMove = ( this._pointerForward ? 1 : 0 ) - ( this._pointerBackward ? 1 : 0 );\r\n"
        "\r\n"
        "\t\tif ( this.autoForward && drive === 0 && lookMove === 0 ) lookMove = 1;\r\n"
        "\r\n"
        "\t\t// faster forward movement the higher the camera is\r\n"
        "\r\n"
        "\t\tlet forwardSpeed = this.movementSpeed;\r\n"
        "\r\n"
        "\t\tif ( this.heightSpeed ) {\r\n"
        "\r\n"
        "\t\t\tconst y = MathUtils.clamp( this.object.position.y, this.heightMin, this.heightMax );\r\n"
        "\t\t\tforwardSpeed += ( y - this.heightMin ) * this.heightCoef;\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\t// target velocity in world space: keys are world axis aligned, moving in the\r\n"
        "\t\t// XZ plane from the camera's yaw only (R / F along world Y), while pointer\r\n"
        "\t\t// and touch input moves along the look direction\r\n"
        "\r\n"
        "\t\tconst yaw = MathUtils.degToRad( this._lon );\r\n"
        "\t\tconst sinYaw = Math.sin( yaw );\r\n"
        "\t\tconst cosYaw = Math.cos( yaw );\r\n"
        "\r\n"
        "\t\tlet strafe = ( this._moveRight ? 1 : 0 ) - ( this._moveLeft ? 1 : 0 );\r\n"
        "\t\tlet climb = ( this._moveUp ? 1 : 0 ) - ( this._moveDown ? 1 : 0 );\r\n"
        "\r\n"
        "\t\t// normalize combined key input so diagonal movement isn't faster\r\n"
        "\r\n"
        "\t\tconst keyScale = 1 / Math.max( 1, Math.sqrt( strafe * strafe + climb * climb + drive * drive ) );\r\n"
        "\r\n"
        "\t\tstrafe *= this.movementSpeed * keyScale;\r\n"
        "\t\tclimb *= this.movementSpeed * keyScale;\r\n"
        "\t\tdrive *= ( drive > 0 ? forwardSpeed : this.movementSpeed ) * keyScale;\r\n"
        "\r\n"
        "\t\t_targetVelocity.set(\r\n"
        "\t\t\tsinYaw * drive - cosYaw * strafe,\r\n"
        "\t\t\tclimb,\r\n"
        "\t\t\tcosYaw * drive + sinYaw * strafe\r\n"
        "\t\t);\r\n"
        "\r\n"
        "\t\tif ( lookMove !== 0 ) {\r\n"
        "\r\n"
        "\t\t\t_lookDirection.set( 0, 0, - 1 ).applyQuaternion( this.object.quaternion );\r\n"
        "\t\t\t_targetVelocity.addScaledVector( _lookDirection, lookMove * ( lookMove > 0 ? forwardSpeed : this.movementSpeed ) );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\t// ease toward the target velocity for smooth acceleration and deceleration\r\n"
        "\r\n"
        "\t\tthis._velocity.lerp( _targetVelocity, this.dampingFactor );\r\n"
        "\r\n"
        "\t\tthis.object.position.addScaledVector( this._velocity, delta );\r\n"
        "\r\n"
        "\t\tlet verticalLookRatio = 1;\r\n"
        "\r\n"
        "\t\tif ( this.constrainVertical ) {\r\n"
        "\r\n"
        "\t\t\tverticalLookRatio = Math.PI / ( this.verticalMax - this.verticalMin );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\t// target look velocity, zero when not dragging so the view eases to a stop\r\n"
        "\r\n"
        "\t\tconst targetLon = this.mouseDragOn ? - this._pointerX * this.lookSpeed : 0;\r\n"
        "\t\tconst targetLat = ( this.mouseDragOn && this.lookVertical ) ? - this._pointerY * this.lookSpeed * verticalLookRatio : 0;\r\n"
        "\r\n"
        "\t\tthis._lonVelocity = MathUtils.lerp( this._lonVelocity, targetLon, this.dampingFactor );\r\n"
        "\t\tthis._latVelocity = MathUtils.lerp( this._latVelocity, targetLat, this.dampingFactor );\r\n"
        "\r\n"
        "\t\tthis._lon += this._lonVelocity * delta;\r\n"
        "\t\tthis._lat += this._latVelocity * delta;\r\n"
        "\r\n"
        "\t\tthis._lat = Math.max( - 85, Math.min( 85, this._lat ) );\r\n"
        "\r\n"
        "\t\tlet phi = MathUtils.degToRad( 90 - this._lat );\r\n"
        "\t\tconst theta = MathUtils.degToRad( this._lon );\r\n"
        "\r\n"
        "\t\tif ( this.constrainVertical ) {\r\n"
        "\r\n"
        "\t\t\tphi = MathUtils.mapLinear( phi, 0, Math.PI, this.verticalMin, this.verticalMax );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tconst position = this.object.position;\r\n"
        "\r\n"
        "\t\t_targetPosition.setFromSphericalCoords( 1, phi, theta ).add( position );\r\n"
        "\r\n"
        "\t\tthis.object.lookAt( _targetPosition );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t_setOrientation() {\r\n"
        "\r\n"
        "\t\tconst quaternion = this.object.quaternion;\r\n"
        "\r\n"
        "\t\t_lookDirection.set( 0, 0, - 1 ).applyQuaternion( quaternion );\r\n"
        "\t\t_spherical.setFromVector3( _lookDirection );\r\n"
        "\r\n"
        "\t\tthis._lat = 90 - MathUtils.radToDeg( _spherical.phi );\r\n"
        "\t\tthis._lon = MathUtils.radToDeg( _spherical.theta );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * @deprecated, r184. This method is no longer needed.\r\n"
        "\t */\r\n"
        "\thandleResize() {\r\n"
        "\r\n"
        "\t\tconsole.warn( 'THREE.FirstPersonControls: handleResize() has been removed.' );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "}"
        ;
}
} // namespace
