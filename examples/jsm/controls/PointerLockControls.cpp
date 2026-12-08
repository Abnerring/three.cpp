#include "controls/PointerLockControls.h"

#include "extras/Controls.h"
#include "geometries/GeometryRuntime.h"
#include "math/Euler.h"
#include "math/Vector3.h"

#include <iostream>
#include <string_view>

// Native port of examples/jsm/controls/PointerLockControls.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
// Pinned PointerLockControls.js SHA-256: d1683aa2ebe198bae5e591e8d75ff16f55738b283ada23afeb915bd703121e22
namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;
using GeometryRuntime::setReference;

struct Invocation {
    JSValue receiver;
    JSValue function;

    Invocation(JSValue object, const char* name) : receiver(std::move(object)), function(receiver.get(name)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

JSValue ownerDocument(const JSValue& control) {
    return control.get("domElement").get("ownerDocument");
}

JSValue onMouseMove(const JSValue& self, const Args& args, const Args& captures) {
    if (self.get("enabled").strictEquals(false) || self.get("isLocked").strictEquals(false)) return {};

    const auto& module = captures[0];
    const auto camera = self.get("object");
    const auto event = arg(args, 0);
    const auto euler = module.get("_euler");
    Invocation{euler, "setFromQuaternion"}({camera.get("quaternion")});
    for (const auto& [axis, movement] : {std::pair{"y", "movementX"}, std::pair{"x", "movementY"}}) {
        const auto angle = euler.get(axis);
        const auto delta = binary("*", event.get(movement), 0.002);
        const auto scaled = binary("*", delta, self.get("pointerSpeed"));
        setReference(euler, axis, binary("-", angle, scaled));
    }

    const auto piOverTwo = module.get("_PI_2");
    const Invocation max{nativeGlobalBinding("Math"), "max"};
    const auto lower = binary("-", piOverTwo, self.get("maxPolarAngle"));
    const Invocation min{nativeGlobalBinding("Math"), "min"};
    const auto upper = binary("-", piOverTwo, self.get("minPolarAngle"));
    setReference(euler, "x", max({lower, min({upper, euler.get("x")})}));
    Invocation{camera.get("quaternion"), "setFromEuler"}({euler});
    Invocation{self, "dispatchEvent"}({module.get("_changeEvent")});
    return {};
}

JSValue onPointerlockChange(const JSValue& self, const Args&, const Args& captures) {
    const auto element = ownerDocument(self).get("pointerLockElement");
    const bool locked = element.strictEquals(self.get("domElement"));
    Invocation{self, "dispatchEvent"}({captures[0].get(locked ? "_lockEvent" : "_unlockEvent")});
    setReference(self, "isLocked", locked);
    return {};
}

JSValue onPointerlockError(const JSValue&, const Args&, const Args&) {
    constexpr const char* error = "THREE.PointerLockControls: Unable to use Pointer Lock API";
    const auto global = nativeGlobalObject();
    if (global.has("console")) Invocation{global.get("console"), "error"}({error});
    else std::cerr << error << '\n';
    return {};
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto camera = arg(args, 0);
    const auto elementArg = arg(args, 1);
    const auto element = elementArg.isUndefined() ? JSValue(nullptr) : elementArg;
    const auto parent = module.get("PointerLockControls").getPrototype();
    const auto self = parent.construct({camera, element}, newTarget);
    setReference(self, "isLocked", false);
    setReference(self, "minPolarAngle", 0);
    setReference(self, "maxPolarAngle", nativeGlobalBinding("Math").get("PI"));
    setReference(self, "pointerSpeed", 1);
    for (const auto* name : {"onMouseMove", "onPointerlockChange", "onPointerlockError"}) {
        setReference(self, std::string("_") + name, Invocation{module.get(name), "bind"}({self}));
    }
    const auto domElement = self.get("domElement");
    if (!domElement.isNull()) Invocation{self, "connect"}({self.get("domElement")});
    return self;
}

void listeners(const JSValue& self, const char* method) {
    Invocation{ownerDocument(self), method}({"mousemove", self.get("_onMouseMove")});
    Invocation{ownerDocument(self), method}({"pointerlockchange", self.get("_onPointerlockChange")});
    Invocation{ownerDocument(self), method}({"pointerlockerror", self.get("_onPointerlockError")});
}

JSValue connect(const JSValue& self, const Args& args, const Args& captures) {
    const auto parent = captures[0].get("PointerLockControls").get("prototype").getPrototype();
    parent.get("connect", self).call(self, {arg(args, 0)});
    listeners(self, "addEventListener");
    return {};
}

JSValue disconnect(const JSValue& self, const Args&, const Args&) {
    listeners(self, "removeEventListener");
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    Invocation{self, "disconnect"}();
    return {};
}

JSValue getDirection(const JSValue& self, const Args& args, const Args&) {
    const auto vector = Invocation{arg(args, 0), "set"}({0, 0, -1});
    return Invocation{vector, "applyQuaternion"}({self.get("object").get("quaternion")});
}

JSValue move(const JSValue& self, const Args& args, const Args& captures, bool forward) {
    if (self.get("enabled").strictEquals(false)) return {};
    const auto camera = self.get("object");
    const auto vector = captures[0].get("_vector");
    Invocation{vector, "setFromMatrixColumn"}({camera.get("matrix"), 0});
    if (forward) Invocation{vector, "crossVectors"}({camera.get("up"), vector});
    Invocation{camera.get("position"), "addScaledVector"}({vector, arg(args, 0)});
    return {};
}

JSValue moveForward(const JSValue& self, const Args& args, const Args& captures) {
    return move(self, args, captures, true);
}

JSValue moveRight(const JSValue& self, const Args& args, const Args& captures) {
    return move(self, args, captures, false);
}

JSValue lock(const JSValue& self, const Args& args, const Args&) {
    const auto movement = arg(args, 0);
    const Invocation request{self.get("domElement"), "requestPointerLock"};
    auto options = JSValue::object();
    own(options, "unadjustedMovement", movement.isUndefined() ? JSValue(false) : movement);
    request({options});
    return {};
}

JSValue unlock(const JSValue& self, const Args&, const Args&) {
    Invocation{ownerDocument(self), "exitPointerLock"}();
    return {};
}

std::string_view pointerLockSource();

void defineMethod(JSValue prototype, const char* name, JSValue::NativeFunction callback,
                  unsigned length, const JSValue& module) {
    auto method = JSValue::function(callback, {module}, name, length);
    const auto source = pointerLockSource();
    const auto start = source.find(std::string("\r\n\t") + name + "(") + 3;
    const auto end = source.find("\r\n\t}", start) + 4;
    method.setFunctionSourceText(std::string(source.substr(start, end - start)));
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativePointerLockControlsModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "PointerLockControls");

    const auto parent = nativeControlsConstructor();
    auto module = JSValue::object(nullptr);
    own(module, "_euler", nativeEulerConstructor().construct({0, 0, 0, "YXZ"}));
    own(module, "_vector", nativeVector3Constructor().construct());
    for (const auto& [key, type] : {std::pair{"_changeEvent", "change"}, std::pair{"_lockEvent", "lock"},
                                   std::pair{"_unlockEvent", "unlock"}}) {
        auto event = JSValue::object();
        own(event, "type", type);
        own(module, key, event);
    }
    own(module, "_PI_2", binary("/", nativeGlobalBinding("Math").get("PI"), 2));
    own(module, "onMouseMove", JSValue::function(onMouseMove, {module}, "onMouseMove", 1));
    own(module, "onPointerlockChange", JSValue::function(onPointerlockChange, {module}, "onPointerlockChange", 0));
    own(module, "onPointerlockError", JSValue::function(onPointerlockError, {}, "onPointerlockError", 0));

    auto constructor = JSValue::builtinConstructor(construct, {module}, "PointerLockControls", 1);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(std::string(pointerLockSource()));
    own(module, "PointerLockControls", constructor);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    defineMethod(prototype, "connect", connect, 1, module);
    defineMethod(prototype, "disconnect", disconnect, 0, module);
    defineMethod(prototype, "dispose", dispose, 0, module);
    defineMethod(prototype, "getDirection", getDirection, 1, module);
    defineMethod(prototype, "moveForward", moveForward, 1, module);
    defineMethod(prototype, "moveRight", moveRight, 1, module);
    defineMethod(prototype, "lock", lock, 0, module);
    defineMethod(prototype, "unlock", unlock, 0, module);

    auto facade = JSValue::object();
    own(facade, "PointerLockControls", constructor);
    facade.retainForHeapLifetime();
    cache = JSWeakValue(facade);
    return facade;
}

JSValue nativePointerLockControlsBinding(const std::string& name) {
    return nativePointerLockControlsModule().get(name);
}

JSValue nativePointerLockControlsConstructor() {
    return nativePointerLockControlsBinding("PointerLockControls");
}

namespace {
// Source text is retained for Function.prototype.toString().
std::string_view pointerLockSource() {
    return
        "class PointerLockControls extends Controls {\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Constructs a new controls instance.\r\n"
        "\t *\r\n"
        "\t * @param {Camera} camera - The camera that is managed by the controls.\r\n"
        "\t * @param {?HTMLElement} domElement - The HTML element used for event listeners.\r\n"
        "\t */\r\n"
        "\tconstructor( camera, domElement = null ) {\r\n"
        "\r\n"
        "\t\tsuper( camera, domElement );\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Whether the controls are locked or not.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {boolean}\r\n"
        "\t\t * @readonly\r\n"
        "\t\t * @default false\r\n"
        "\t\t */\r\n"
        "\t\tthis.isLocked = false;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Camera pitch, lower limit. Range is '[0, Math.PI]' in radians.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 0\r\n"
        "\t\t */\r\n"
        "\t\tthis.minPolarAngle = 0;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Camera pitch, upper limit. Range is '[0, Math.PI]' in radians.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default Math.PI\r\n"
        "\t\t */\r\n"
        "\t\tthis.maxPolarAngle = Math.PI;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * Multiplier for how much the pointer movement influences the camera rotation.\r\n"
        "\t\t *\r\n"
        "\t\t * @type {number}\r\n"
        "\t\t * @default 1\r\n"
        "\t\t */\r\n"
        "\t\tthis.pointerSpeed = 1.0;\r\n"
        "\r\n"
        "\t\t// event listeners\r\n"
        "\r\n"
        "\t\tthis._onMouseMove = onMouseMove.bind( this );\r\n"
        "\t\tthis._onPointerlockChange = onPointerlockChange.bind( this );\r\n"
        "\t\tthis._onPointerlockError = onPointerlockError.bind( this );\r\n"
        "\r\n"
        "\t\tif ( this.domElement !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis.connect( this.domElement );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tconnect( element ) {\r\n"
        "\r\n"
        "\t\tsuper.connect( element );\r\n"
        "\r\n"
        "\t\tthis.domElement.ownerDocument.addEventListener( 'mousemove', this._onMouseMove );\r\n"
        "\t\tthis.domElement.ownerDocument.addEventListener( 'pointerlockchange', this._onPointerlockChange );\r\n"
        "\t\tthis.domElement.ownerDocument.addEventListener( 'pointerlockerror', this._onPointerlockError );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\tdisconnect() {\r\n"
        "\r\n"
        "\t\tthis.domElement.ownerDocument.removeEventListener( 'mousemove', this._onMouseMove );\r\n"
        "\t\tthis.domElement.ownerDocument.removeEventListener( 'pointerlockchange', this._onPointerlockChange );\r\n"
        "\t\tthis.domElement.ownerDocument.removeEventListener( 'pointerlockerror', this._onPointerlockError );\r\n"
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
        "\t * Returns the look direction of the camera.\r\n"
        "\t *\r\n"
        "\t * @param {Vector3} v - The target vector that is used to store the method's result.\r\n"
        "\t * @return {Vector3} The normalized direction vector.\r\n"
        "\t */\r\n"
        "\tgetDirection( v ) {\r\n"
        "\r\n"
        "\t\treturn v.set( 0, 0, - 1 ).applyQuaternion( this.object.quaternion );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Moves the camera forward parallel to the xz-plane. Assumes camera.up is y-up.\r\n"
        "\t *\r\n"
        "\t * @param {number} distance - The signed distance.\r\n"
        "\t */\r\n"
        "\tmoveForward( distance ) {\r\n"
        "\r\n"
        "\t\tif ( this.enabled === false ) return;\r\n"
        "\r\n"
        "\t\t// move forward parallel to the xz-plane\r\n"
        "\t\t// assumes camera.up is y-up\r\n"
        "\r\n"
        "\t\tconst camera = this.object;\r\n"
        "\r\n"
        "\t\t_vector.setFromMatrixColumn( camera.matrix, 0 );\r\n"
        "\r\n"
        "\t\t_vector.crossVectors( camera.up, _vector );\r\n"
        "\r\n"
        "\t\tcamera.position.addScaledVector( _vector, distance );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Moves the camera sidewards parallel to the xz-plane.\r\n"
        "\t *\r\n"
        "\t * @param {number} distance - The signed distance.\r\n"
        "\t */\r\n"
        "\tmoveRight( distance ) {\r\n"
        "\r\n"
        "\t\tif ( this.enabled === false ) return;\r\n"
        "\r\n"
        "\t\tconst camera = this.object;\r\n"
        "\r\n"
        "\t\t_vector.setFromMatrixColumn( camera.matrix, 0 );\r\n"
        "\r\n"
        "\t\tcamera.position.addScaledVector( _vector, distance );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Activates the pointer lock.\r\n"
        "\t *\r\n"
        "\t * @param {boolean} [unadjustedMovement=false] - Disables OS-level adjustment for mouse acceleration, and accesses raw mouse input instead.\r\n"
        "\t * Setting it to true will disable mouse acceleration.\r\n"
        "\t */\r\n"
        "\tlock( unadjustedMovement = false ) {\r\n"
        "\r\n"
        "\t\tthis.domElement.requestPointerLock( {\r\n"
        "\t\t\tunadjustedMovement\r\n"
        "\t\t} );\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Exits the pointer lock.\r\n"
        "\t */\r\n"
        "\tunlock() {\r\n"
        "\r\n"
        "\t\tthis.domElement.ownerDocument.exitPointerLock();\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "}";
}
} // namespace
