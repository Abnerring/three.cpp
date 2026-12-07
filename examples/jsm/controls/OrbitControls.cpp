#include "controls/OrbitControls.h"

#include "constants.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "extras/Controls.h"
#include "geometries/GeometryRuntime.h"
#include "math/MathUtils.h"
#include "math/Plane.h"
#include "math/Quaternion.h"
#include "math/Ray.h"
#include "math/Vector2.h"
#include "math/Vector3.h"

#include <initializer_list>
#include <iostream>
#include <string_view>
#include <utility>

// Native port of examples/jsm/controls/OrbitControls.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
// Pinned OrbitControls.js SHA-256: 4b0c7d8a77d9f72e63380faea24c1031fc1e4ec01492e1bc59bbf8ab2a69d4a9
// Pinned Spherical.js SHA-256: 139b616aec77b3c60595de31b69e352d83e71da7f05e76f532dccd47b7e86b44
namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::deleteReference;
using GeometryRuntime::own;
using GeometryRuntime::setReference;

JSValue makeObject(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto result = JSValue::object();
    for (const auto& [key, value] : fields) own(result, key, value);
    return result;
}

bool abstractEqual(const JSValue& left, const JSValue& right) {
    const auto a = left.type(), b = right.type();
    if (a == b) return left.strictEquals(right);
    if (left.isNull() || left.isUndefined()) return right.isNull() || right.isUndefined();
    if (right.isNull() || right.isUndefined()) return false;
    if (a == JSValue::Type::Boolean) return abstractEqual(left.toNumber(), right);
    if (b == JSValue::Type::Boolean) return abstractEqual(left, right.toNumber());
    if (a == JSValue::Type::Number && b == JSValue::Type::String)
        return left.strictEquals(right.toNumber());
    if (a == JSValue::Type::String && b == JSValue::Type::Number)
        return right.strictEquals(left.toNumber());
    if (left.isObject() && !right.isObject()) return abstractEqual(left.toPrimitive(), right);
    if (!left.isObject() && right.isObject()) return abstractEqual(left, right.toPrimitive());
    return false;
}

// Braced operands and staged property access preserve source evaluation order
// when a getter, conversion, or function call has side effects.
struct Operands {
    JSValue left, right;
    JSValue evaluate(std::string_view op) const { return binary(op, left, right); }
    bool equal() const { return abstractEqual(left, right); }
};

struct Invocation {
    JSValue receiver, function;
    Invocation(JSValue object, const JSValue& key)
        : receiver(std::move(object)), function(receiver.get(key)) {}
    Invocation(const JSValue& base, const JSValue& key, JSValue self)
        : receiver(std::move(self)), function(base.get(key, receiver)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

struct Reference {
    JSValue base, key;
    Reference(JSValue object, const JSValue& property)
        : base(std::move(object)), key(property.toPropertyKey()) {}
    void set(const JSValue& value) const { setReference(base, key, value); }
    void remove() const { deleteReference(base, key); }
    struct Read {
        JSValue base, key, old;
        void update(std::string_view op, const JSValue& rhs) const {
            setReference(base, key, binary(op, old, rhs));
        }
    };
    Read read() const { return {base, key, base.get(key)}; }
};

JSValue consoleObject() {
    const auto global = nativeGlobalObject();
    if (global.has("console")) return global.get("console");
    auto console = JSValue::object();
    own(console, "warn", JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
        std::clog << arg(args, 0).toString() << '\n';
        return {};
    }, {}, "warn", 0));
    return console;
}

// Source strings are function metadata for native function reflection and diagnostics.
// The pinned three.js license is in THREEJS-LICENSE.
constexpr char sphericalSource[] =
    "class Spherical {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new spherical.\r\n"
    "\t *\r\n"
    "\t * @param {number} [radius=1] - The radius, or the Euclidean distance (straight-line distance) from the point to the origin.\r\n"
    "\t * @param {number} [phi=0] - The polar angle in radians from the y (up) axis.\r\n"
    "\t * @param {number} [theta=0] - The equator/azimuthal angle in radians around the y (up) axis.\r\n"
    "\t */\r\n"
    "\tconstructor( radius = 1, phi = 0, theta = 0 ) {\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The radius, or the Euclidean distance (straight-line distance) from the point to the origin.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.radius = radius;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The polar angle in radians from the y (up) axis.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.phi = phi;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The equator/azimuthal angle in radians around the y (up) axis.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.theta = theta;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the spherical components by copying the given values.\r\n"
    "\t *\r\n"
    "\t * @param {number} radius - The radius.\r\n"
    "\t * @param {number} phi - The polar angle.\r\n"
    "\t * @param {number} theta - The azimuthal angle.\r\n"
    "\t * @return {Spherical} A reference to this spherical.\r\n"
    "\t */\r\n"
    "\tset( radius, phi, theta ) {\r\n"
    "\r\n"
    "\t\tthis.radius = radius;\r\n"
    "\t\tthis.phi = phi;\r\n"
    "\t\tthis.theta = theta;\r\n"
    "\r\n"
    "\t\treturn this;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Copies the values of the given spherical to this instance.\r\n"
    "\t *\r\n"
    "\t * @param {Spherical} other - The spherical to copy.\r\n"
    "\t * @return {Spherical} A reference to this spherical.\r\n"
    "\t */\r\n"
    "\tcopy( other ) {\r\n"
    "\r\n"
    "\t\tthis.radius = other.radius;\r\n"
    "\t\tthis.phi = other.phi;\r\n"
    "\t\tthis.theta = other.theta;\r\n"
    "\r\n"
    "\t\treturn this;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Restricts the polar angle [page:.phi phi] to be between `0.000001` and pi -\r\n"
    "\t * `0.000001`.\r\n"
    "\t *\r\n"
    "\t * @return {Spherical} A reference to this spherical.\r\n"
    "\t */\r\n"
    "\tmakeSafe() {\r\n"
    "\r\n"
    "\t\tconst EPS = 0.000001;\r\n"
    "\t\tthis.phi = clamp( this.phi, EPS, Math.PI - EPS );\r\n"
    "\r\n"
    "\t\treturn this;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the spherical components from the given vector which is assumed to hold\r\n"
    "\t * Cartesian coordinates.\r\n"
    "\t *\r\n"
    "\t * @param {Vector3} v - The vector to set.\r\n"
    "\t * @return {Spherical} A reference to this spherical.\r\n"
    "\t */\r\n"
    "\tsetFromVector3( v ) {\r\n"
    "\r\n"
    "\t\treturn this.setFromCartesianCoords( v.x, v.y, v.z );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the spherical components from the given Cartesian coordinates.\r\n"
    "\t *\r\n"
    "\t * @param {number} x - The x value.\r\n"
    "\t * @param {number} y - The y value.\r\n"
    "\t * @param {number} z - The z value.\r\n"
    "\t * @return {Spherical} A reference to this spherical.\r\n"
    "\t */\r\n"
    "\tsetFromCartesianCoords( x, y, z ) {\r\n"
    "\r\n"
    "\t\tthis.radius = Math.sqrt( x * x + y * y + z * z );\r\n"
    "\r\n"
    "\t\tif ( this.radius === 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis.theta = 0;\r\n"
    "\t\t\tthis.phi = 0;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.theta = Math.atan2( x, z );\r\n"
    "\t\t\tthis.phi = Math.acos( clamp( y / this.radius, - 1, 1 ) );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn this;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Returns a new spherical with copied values from this instance.\r\n"
    "\t *\r\n"
    "\t * @return {Spherical} A clone of this instance.\r\n"
    "\t */\r\n"
    "\tclone() {\r\n"
    "\r\n"
    "\t\treturn new this.constructor().copy( this );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbitSource[] =
    "class OrbitControls extends Controls {\r\n"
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
    "\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The focus point of the controls, the `object` orbits around this.\r\n"
    "\t\t * It can be updated manually at any point to change the focus of the controls.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector3}\r\n"
    "\t\t */\r\n"
    "\t\tthis.target = new Vector3();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The focus point of the `minTargetRadius` and `maxTargetRadius` limits.\r\n"
    "\t\t * It can be updated manually at any point to change the center of interest\r\n"
    "\t\t * for the `target`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector3}\r\n"
    "\t\t */\r\n"
    "\t\tthis.cursor = new Vector3();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can dolly in (perspective camera only).\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.minDistance = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can dolly out (perspective camera only).\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default Infinity\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxDistance = Infinity;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can zoom in (orthographic camera only).\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.minZoom = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can zoom out (orthographic camera only).\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default Infinity\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxZoom = Infinity;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How close you can get the target to the 3D `cursor`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.minTargetRadius = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can move the target from the 3D `cursor`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default Infinity\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxTargetRadius = Infinity;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can orbit vertically, lower limit. Range is `[0, Math.PI]` radians.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.minPolarAngle = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can orbit vertically, upper limit. Range is `[0, Math.PI]` radians.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default Math.PI\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxPolarAngle = Math.PI;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can orbit horizontally, lower limit. If set, the interval `[ min, max ]`\r\n"
    "\t\t * must be a sub-interval of `[ - 2 PI, 2 PI ]`, with `( max - min < 2 PI )`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default -Infinity\r\n"
    "\t\t */\r\n"
    "\t\tthis.minAzimuthAngle = - Infinity;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How far you can orbit horizontally, upper limit. If set, the interval `[ min, max ]`\r\n"
    "\t\t * must be a sub-interval of `[ - 2 PI, 2 PI ]`, with `( max - min < 2 PI )`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default -Infinity\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxAzimuthAngle = Infinity;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Set to `true` to enable damping (inertia), which can be used to give a sense of weight\r\n"
    "\t\t * to the controls. Note that if this is enabled, you must call `update()` in your animation\r\n"
    "\t\t * loop.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.enableDamping = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The damping inertia used if `enableDamping` is set to `true`.\r\n"
    "\t\t *\r\n"
    "\t\t * Note that for this to work, you must call `update()` in your animation loop.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0.05\r\n"
    "\t\t */\r\n"
    "\t\tthis.dampingFactor = 0.05;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Enable or disable zooming (dollying) of the camera.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.enableZoom = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Speed of zooming / dollying.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.zoomSpeed = 1.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Enable or disable horizontal and vertical rotation of the camera.\r\n"
    "\t\t *\r\n"
    "\t\t * Note that it is possible to disable a single axis by setting the min and max of the\r\n"
    "\t\t * `minPolarAngle` or `minAzimuthAngle` to the same value, which will cause the vertical\r\n"
    "\t\t * or horizontal rotation to be fixed at that value.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.enableRotate = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Speed of rotation.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.rotateSpeed = 1.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How fast to rotate the camera when the keyboard is used.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.keyRotateSpeed = 1.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Enable or disable camera panning.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.enablePan = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Speed of panning.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.panSpeed = 1.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Defines how the camera's position is translated when panning. If `true`, the camera pans\r\n"
    "\t\t * in screen space. Otherwise, the camera pans in the plane orthogonal to the camera's up\r\n"
    "\t\t * direction.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.screenSpacePanning = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How fast to pan the camera when the keyboard is used in\r\n"
    "\t\t * pixels per keypress.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 7\r\n"
    "\t\t */\r\n"
    "\t\tthis.keyPanSpeed = 7.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Setting this property to `true` allows to zoom to the cursor's position.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.zoomToCursor = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Set to true to automatically rotate around the target\r\n"
    "\t\t *\r\n"
    "\t\t * Note that if this is enabled, you must call `update()` in your animation loop.\r\n"
    "\t\t * If you want the auto-rotate speed to be independent of the frame rate (the refresh\r\n"
    "\t\t * rate of the display), you must pass the time `deltaTime`, in seconds, to `update()`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.autoRotate = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * How fast to rotate around the target if `autoRotate` is `true`. The default  equates to 30 seconds\r\n"
    "\t\t * per orbit at 60fps.\r\n"
    "\t\t *\r\n"
    "\t\t * Note that if `autoRotate` is enabled, you must call `update()` in your animation loop.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 2\r\n"
    "\t\t */\r\n"
    "\t\tthis.autoRotateSpeed = 2.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This object contains references to the keycodes for controlling camera panning.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * controls.keys = {\r\n"
    "\t\t * \tLEFT: 'ArrowLeft', //left arrow\r\n"
    "\t\t * \tUP: 'ArrowUp', // up arrow\r\n"
    "\t\t * \tRIGHT: 'ArrowRight', // right arrow\r\n"
    "\t\t * \tBOTTOM: 'ArrowDown' // down arrow\r\n"
    "\t\t * }\r\n"
    "\t\t * ```\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.keys = { LEFT: 'ArrowLeft', UP: 'ArrowUp', RIGHT: 'ArrowRight', BOTTOM: 'ArrowDown' };\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This object contains references to the mouse actions used by the controls.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * controls.mouseButtons = {\r\n"
    "\t\t * \tLEFT: THREE.MOUSE.ROTATE,\r\n"
    "\t\t * \tMIDDLE: THREE.MOUSE.DOLLY,\r\n"
    "\t\t * \tRIGHT: THREE.MOUSE.PAN\r\n"
    "\t\t * }\r\n"
    "\t\t * ```\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.mouseButtons = { LEFT: MOUSE.ROTATE, MIDDLE: MOUSE.DOLLY, RIGHT: MOUSE.PAN };\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This object contains references to the touch actions used by the controls.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * controls.mouseButtons = {\r\n"
    "\t\t * \tONE: THREE.TOUCH.ROTATE,\r\n"
    "\t\t * \tTWO: THREE.TOUCH.DOLLY_PAN\r\n"
    "\t\t * }\r\n"
    "\t\t * ```\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.touches = { ONE: TOUCH.ROTATE, TWO: TOUCH.DOLLY_PAN };\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Used internally by `saveState()` and `reset()`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector3}\r\n"
    "\t\t */\r\n"
    "\t\tthis.target0 = this.target.clone();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Used internally by `saveState()` and `reset()`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector3}\r\n"
    "\t\t */\r\n"
    "\t\tthis.position0 = this.object.position.clone();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Used internally by `saveState()` and `reset()`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t */\r\n"
    "\t\tthis.zoom0 = this.object.zoom;\r\n"
    "\r\n"
    "\t\tthis._cursorStyle = 'auto';\r\n"
    "\r\n"
    "\t\t// the target DOM element for key events\r\n"
    "\t\tthis._domElementKeyEvents = null;\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._lastPosition = new Vector3();\r\n"
    "\t\tthis._lastQuaternion = new Quaternion();\r\n"
    "\t\tthis._lastTargetPosition = new Vector3();\r\n"
    "\r\n"
    "\t\t// so camera.up is the orbit axis\r\n"
    "\t\tthis._quat = new Quaternion().setFromUnitVectors( object.up, new Vector3( 0, 1, 0 ) );\r\n"
    "\t\tthis._quatInverse = this._quat.clone().invert();\r\n"
    "\r\n"
    "\t\t// current position in spherical coordinates\r\n"
    "\t\tthis._spherical = new Spherical();\r\n"
    "\t\tthis._sphericalDelta = new Spherical();\r\n"
    "\r\n"
    "\t\tthis._scale = 1;\r\n"
    "\t\tthis._panOffset = new Vector3();\r\n"
    "\r\n"
    "\t\tthis._rotateStart = new Vector2();\r\n"
    "\t\tthis._rotateEnd = new Vector2();\r\n"
    "\t\tthis._rotateDelta = new Vector2();\r\n"
    "\r\n"
    "\t\tthis._panStart = new Vector2();\r\n"
    "\t\tthis._panEnd = new Vector2();\r\n"
    "\t\tthis._panDelta = new Vector2();\r\n"
    "\r\n"
    "\t\tthis._dollyStart = new Vector2();\r\n"
    "\t\tthis._dollyEnd = new Vector2();\r\n"
    "\t\tthis._dollyDelta = new Vector2();\r\n"
    "\r\n"
    "\t\tthis._dollyDirection = new Vector3();\r\n"
    "\t\tthis._mouse = new Vector2();\r\n"
    "\t\tthis._performCursorZoom = false;\r\n"
    "\r\n"
    "\t\tthis._pointers = [];\r\n"
    "\t\tthis._pointerPositions = {};\r\n"
    "\r\n"
    "\t\tthis._controlActive = false;\r\n"
    "\r\n"
    "\t\t// event listeners\r\n"
    "\r\n"
    "\t\tthis._onPointerMove = onPointerMove.bind( this );\r\n"
    "\t\tthis._onPointerDown = onPointerDown.bind( this );\r\n"
    "\t\tthis._onPointerUp = onPointerUp.bind( this );\r\n"
    "\t\tthis._onContextMenu = onContextMenu.bind( this );\r\n"
    "\t\tthis._onMouseWheel = onMouseWheel.bind( this );\r\n"
    "\t\tthis._onKeyDown = onKeyDown.bind( this );\r\n"
    "\r\n"
    "\t\tthis._onTouchStart = onTouchStart.bind( this );\r\n"
    "\t\tthis._onTouchMove = onTouchMove.bind( this );\r\n"
    "\r\n"
    "\t\tthis._onMouseDown = onMouseDown.bind( this );\r\n"
    "\t\tthis._onMouseMove = onMouseMove.bind( this );\r\n"
    "\r\n"
    "\t\tthis._interceptControlDown = interceptControlDown.bind( this );\r\n"
    "\t\tthis._interceptControlUp = interceptControlUp.bind( this );\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tif ( this.domElement !== null ) {\r\n"
    "\r\n"
    "\t\t\tthis.connect( this.domElement );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Defines the visual representation of the cursor.\r\n"
    "\t *\r\n"
    "\t * @type {('auto'|'grab')}\r\n"
    "\t * @default 'auto'\r\n"
    "\t */\r\n"
    "\tset cursorStyle( type ) {\r\n"
    "\r\n"
    "\t\tthis._cursorStyle = type;\r\n"
    "\r\n"
    "\t\tif ( type === 'grab' ) {\r\n"
    "\r\n"
    "\t\t\tthis.domElement.style.cursor = 'grab';\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.domElement.style.cursor = 'auto';\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tget cursorStyle() {\r\n"
    "\r\n"
    "\t\treturn this._cursorStyle;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tconnect( element ) {\r\n"
    "\r\n"
    "\t\tsuper.connect( element );\r\n"
    "\r\n"
    "\t\tthis.domElement.addEventListener( 'pointerdown', this._onPointerDown );\r\n"
    "\t\tthis.domElement.addEventListener( 'pointercancel', this._onPointerUp );\r\n"
    "\r\n"
    "\t\tthis.domElement.addEventListener( 'contextmenu', this._onContextMenu );\r\n"
    "\t\tthis.domElement.addEventListener( 'wheel', this._onMouseWheel, { passive: false } );\r\n"
    "\r\n"
    "\t\tconst document = this.domElement.getRootNode(); // offscreen canvas compatibility\r\n"
    "\t\tdocument.addEventListener( 'keydown', this._interceptControlDown, { passive: true, capture: true } );\r\n"
    "\r\n"
    "\t\tthis.domElement.style.touchAction = 'none'; // Disable touch scroll\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tdisconnect() {\r\n"
    "\r\n"
    "\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t\tthis.domElement.removeEventListener( 'pointerdown', this._onPointerDown );\r\n"
    "\t\tthis.domElement.ownerDocument.removeEventListener( 'pointermove', this._onPointerMove );\r\n"
    "\t\tthis.domElement.ownerDocument.removeEventListener( 'pointerup', this._onPointerUp );\r\n"
    "\t\tthis.domElement.removeEventListener( 'pointercancel', this._onPointerUp );\r\n"
    "\r\n"
    "\t\tthis.domElement.removeEventListener( 'wheel', this._onMouseWheel );\r\n"
    "\t\tthis.domElement.removeEventListener( 'contextmenu', this._onContextMenu );\r\n"
    "\r\n"
    "\t\tthis.stopListenToKeyEvents();\r\n"
    "\r\n"
    "\t\tconst document = this.domElement.getRootNode(); // offscreen canvas compatibility\r\n"
    "\t\tdocument.removeEventListener( 'keydown', this._interceptControlDown, { capture: true } );\r\n"
    "\t\tdocument.removeEventListener( 'keyup', this._interceptControlUp, { capture: true } );\r\n"
    "\r\n"
    "\t\tthis._controlActive = false;\r\n"
    "\r\n"
    "\t\tthis._pointers.length = 0;\r\n"
    "\t\tthis._pointerPositions = {};\r\n"
    "\r\n"
    "\t\tthis.domElement.style.touchAction = ''; // Restore touch scroll\r\n"
    "\t\tthis.domElement.style.cursor = 'auto';\r\n"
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
    "\t * Get the current vertical rotation, in radians.\r\n"
    "\t *\r\n"
    "\t * @return {number} The current vertical rotation, in radians.\r\n"
    "\t */\r\n"
    "\tgetPolarAngle() {\r\n"
    "\r\n"
    "\t\treturn this._spherical.phi;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Get the current horizontal rotation, in radians.\r\n"
    "\t *\r\n"
    "\t * @return {number} The current horizontal rotation, in radians.\r\n"
    "\t */\r\n"
    "\tgetAzimuthalAngle() {\r\n"
    "\r\n"
    "\t\treturn this._spherical.theta;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Returns the distance from the camera to the target.\r\n"
    "\t *\r\n"
    "\t * @return {number} The distance from the camera to the target.\r\n"
    "\t */\r\n"
    "\tgetDistance() {\r\n"
    "\r\n"
    "\t\treturn this.object.position.distanceTo( this.target );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Adds key event listeners to the given DOM element.\r\n"
    "\t * `window` is a recommended argument for using this method.\r\n"
    "\t *\r\n"
    "\t * @param {HTMLElement} domElement - The DOM element\r\n"
    "\t */\r\n"
    "\tlistenToKeyEvents( domElement ) {\r\n"
    "\r\n"
    "\t\tdomElement.addEventListener( 'keydown', this._onKeyDown );\r\n"
    "\t\tthis._domElementKeyEvents = domElement;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Removes the key event listener previously defined with `listenToKeyEvents()`.\r\n"
    "\t */\r\n"
    "\tstopListenToKeyEvents() {\r\n"
    "\r\n"
    "\t\tif ( this._domElementKeyEvents !== null ) {\r\n"
    "\r\n"
    "\t\t\tthis._domElementKeyEvents.removeEventListener( 'keydown', this._onKeyDown );\r\n"
    "\t\t\tthis._domElementKeyEvents = null;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Save the current state of the controls. This can later be recovered with `reset()`.\r\n"
    "\t */\r\n"
    "\tsaveState() {\r\n"
    "\r\n"
    "\t\tthis.target0.copy( this.target );\r\n"
    "\t\tthis.position0.copy( this.object.position );\r\n"
    "\t\tthis.zoom0 = this.object.zoom;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Reset the controls to their state from either the last time the `saveState()`\r\n"
    "\t * was called, or the initial state.\r\n"
    "\t */\r\n"
    "\treset() {\r\n"
    "\r\n"
    "\t\tthis.target.copy( this.target0 );\r\n"
    "\t\tthis.object.position.copy( this.position0 );\r\n"
    "\t\tthis.object.zoom = this.zoom0;\r\n"
    "\r\n"
    "\t\tthis.object.updateProjectionMatrix();\r\n"
    "\t\tthis.dispatchEvent( _changeEvent );\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Programmatically pan the camera.\r\n"
    "\t *\r\n"
    "\t * @param {number} deltaX - The horizontal pan amount in pixels.\r\n"
    "\t * @param {number} deltaY - The vertical pan amount in pixels.\r\n"
    "\t */\r\n"
    "\tpan( deltaX, deltaY ) {\r\n"
    "\r\n"
    "\t\tthis._pan( deltaX, deltaY );\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Programmatically dolly in (zoom in for perspective camera).\r\n"
    "\t *\r\n"
    "\t * @param {number} dollyScale - The dolly scale factor.\r\n"
    "\t */\r\n"
    "\tdollyIn( dollyScale ) {\r\n"
    "\r\n"
    "\t\tthis._dollyIn( dollyScale );\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Programmatically dolly out (zoom out for perspective camera).\r\n"
    "\t *\r\n"
    "\t * @param {number} dollyScale - The dolly scale factor.\r\n"
    "\t */\r\n"
    "\tdollyOut( dollyScale ) {\r\n"
    "\r\n"
    "\t\tthis._dollyOut( dollyScale );\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Programmatically rotate the camera left (around the vertical axis).\r\n"
    "\t *\r\n"
    "\t * @param {number} angle - The rotation angle in radians.\r\n"
    "\t */\r\n"
    "\trotateLeft( angle ) {\r\n"
    "\r\n"
    "\t\tthis._rotateLeft( angle );\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Programmatically rotate the camera up (around the horizontal axis).\r\n"
    "\t *\r\n"
    "\t * @param {number} angle - The rotation angle in radians.\r\n"
    "\t */\r\n"
    "\trotateUp( angle ) {\r\n"
    "\r\n"
    "\t\tthis._rotateUp( angle );\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tupdate( deltaTime = null ) {\r\n"
    "\r\n"
    "\t\tconst position = this.object.position;\r\n"
    "\r\n"
    "\t\t_v.copy( position ).sub( this.target );\r\n"
    "\r\n"
    "\t\t// rotate offset to \"y-axis-is-up\" space\r\n"
    "\t\t_v.applyQuaternion( this._quat );\r\n"
    "\r\n"
    "\t\t// angle from z-axis around y-axis\r\n"
    "\t\tthis._spherical.setFromVector3( _v );\r\n"
    "\r\n"
    "\t\tif ( this.autoRotate && this.state === _STATE.NONE ) {\r\n"
    "\r\n"
    "\t\t\tthis._rotateLeft( this._getAutoRotationAngle( deltaTime ) );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this.enableDamping ) {\r\n"
    "\r\n"
    "\t\t\tthis._spherical.theta += this._sphericalDelta.theta * this.dampingFactor;\r\n"
    "\t\t\tthis._spherical.phi += this._sphericalDelta.phi * this.dampingFactor;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis._spherical.theta += this._sphericalDelta.theta;\r\n"
    "\t\t\tthis._spherical.phi += this._sphericalDelta.phi;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// restrict theta to be between desired limits\r\n"
    "\r\n"
    "\t\tlet min = this.minAzimuthAngle;\r\n"
    "\t\tlet max = this.maxAzimuthAngle;\r\n"
    "\r\n"
    "\t\tif ( isFinite( min ) && isFinite( max ) ) {\r\n"
    "\r\n"
    "\t\t\tif ( min < - Math.PI ) min += _twoPI; else if ( min > Math.PI ) min -= _twoPI;\r\n"
    "\r\n"
    "\t\t\tif ( max < - Math.PI ) max += _twoPI; else if ( max > Math.PI ) max -= _twoPI;\r\n"
    "\r\n"
    "\t\t\tif ( min <= max ) {\r\n"
    "\r\n"
    "\t\t\t\tthis._spherical.theta = Math.max( min, Math.min( max, this._spherical.theta ) );\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tthis._spherical.theta = ( this._spherical.theta > ( min + max ) / 2 ) ?\r\n"
    "\t\t\t\t\tMath.max( min, this._spherical.theta ) :\r\n"
    "\t\t\t\t\tMath.min( max, this._spherical.theta );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// restrict phi to be between desired limits\r\n"
    "\t\tthis._spherical.phi = Math.max( this.minPolarAngle, Math.min( this.maxPolarAngle, this._spherical.phi ) );\r\n"
    "\r\n"
    "\t\tthis._spherical.makeSafe();\r\n"
    "\r\n"
    "\r\n"
    "\t\t// move target to panned location\r\n"
    "\r\n"
    "\t\tif ( this.enableDamping === true ) {\r\n"
    "\r\n"
    "\t\t\tthis.target.addScaledVector( this._panOffset, this.dampingFactor );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis.target.add( this._panOffset );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// Limit the target distance from the cursor to create a sphere around the center of interest\r\n"
    "\t\tthis.target.sub( this.cursor );\r\n"
    "\t\tthis.target.clampLength( this.minTargetRadius, this.maxTargetRadius );\r\n"
    "\t\tthis.target.add( this.cursor );\r\n"
    "\r\n"
    "\t\tlet zoomChanged = false;\r\n"
    "\t\t// adjust the camera position based on zoom only if we're not zooming to the cursor or if it's an ortho camera\r\n"
    "\t\t// we adjust zoom later in these cases\r\n"
    "\t\tif ( this.zoomToCursor && this._performCursorZoom || this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\tthis._spherical.radius = this._clampDistance( this._spherical.radius );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconst prevRadius = this._spherical.radius;\r\n"
    "\t\t\tthis._spherical.radius = this._clampDistance( this._spherical.radius * this._scale );\r\n"
    "\t\t\tzoomChanged = prevRadius != this._spherical.radius;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t_v.setFromSpherical( this._spherical );\r\n"
    "\r\n"
    "\t\t// rotate offset back to \"camera-up-vector-is-up\" space\r\n"
    "\t\t_v.applyQuaternion( this._quatInverse );\r\n"
    "\r\n"
    "\t\tposition.copy( this.target ).add( _v );\r\n"
    "\r\n"
    "\t\tthis.object.lookAt( this.target );\r\n"
    "\r\n"
    "\t\tif ( this.enableDamping === true ) {\r\n"
    "\r\n"
    "\t\t\tthis._sphericalDelta.theta *= ( 1 - this.dampingFactor );\r\n"
    "\t\t\tthis._sphericalDelta.phi *= ( 1 - this.dampingFactor );\r\n"
    "\r\n"
    "\t\t\tthis._panOffset.multiplyScalar( 1 - this.dampingFactor );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tthis._sphericalDelta.set( 0, 0, 0 );\r\n"
    "\r\n"
    "\t\t\tthis._panOffset.set( 0, 0, 0 );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// adjust camera position\r\n"
    "\t\tif ( this.zoomToCursor && this._performCursorZoom ) {\r\n"
    "\r\n"
    "\t\t\tlet newRadius = null;\r\n"
    "\t\t\tif ( this.object.isPerspectiveCamera ) {\r\n"
    "\r\n"
    "\t\t\t\t// move the camera down the pointer ray\r\n"
    "\t\t\t\t// this method avoids floating point error\r\n"
    "\t\t\t\tconst prevRadius = _v.length();\r\n"
    "\t\t\t\tnewRadius = this._clampDistance( prevRadius * this._scale );\r\n"
    "\r\n"
    "\t\t\t\tconst radiusDelta = prevRadius - newRadius;\r\n"
    "\t\t\t\tthis.object.position.addScaledVector( this._dollyDirection, radiusDelta );\r\n"
    "\t\t\t\tthis.object.updateMatrixWorld();\r\n"
    "\r\n"
    "\t\t\t\tzoomChanged = !! radiusDelta;\r\n"
    "\r\n"
    "\t\t\t} else if ( this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\t\t// adjust the ortho camera position based on zoom changes\r\n"
    "\t\t\t\tconst mouseBefore = new Vector3( this._mouse.x, this._mouse.y, 0 );\r\n"
    "\t\t\t\tmouseBefore.unproject( this.object );\r\n"
    "\r\n"
    "\t\t\t\tconst prevZoom = this.object.zoom;\r\n"
    "\t\t\t\tthis.object.zoom = Math.max( this.minZoom, Math.min( this.maxZoom, this.object.zoom / this._scale ) );\r\n"
    "\t\t\t\tthis.object.updateProjectionMatrix();\r\n"
    "\r\n"
    "\t\t\t\tzoomChanged = prevZoom !== this.object.zoom;\r\n"
    "\r\n"
    "\t\t\t\tconst mouseAfter = new Vector3( this._mouse.x, this._mouse.y, 0 );\r\n"
    "\t\t\t\tmouseAfter.unproject( this.object );\r\n"
    "\r\n"
    "\t\t\t\tthis.object.position.sub( mouseAfter ).add( mouseBefore );\r\n"
    "\t\t\t\tthis.object.updateMatrixWorld();\r\n"
    "\r\n"
    "\t\t\t\tnewRadius = _v.length();\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tconsole.warn( 'WARNING: OrbitControls.js encountered an unknown camera type - zoom to cursor disabled.' );\r\n"
    "\t\t\t\tthis.zoomToCursor = false;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\t// handle the placement of the target\r\n"
    "\t\t\tif ( newRadius !== null ) {\r\n"
    "\r\n"
    "\t\t\t\tif ( this.screenSpacePanning ) {\r\n"
    "\r\n"
    "\t\t\t\t\t// position the orbit target in front of the new camera position\r\n"
    "\t\t\t\t\tthis.target.set( 0, 0, - 1 )\r\n"
    "\t\t\t\t\t\t.transformDirection( this.object.matrix )\r\n"
    "\t\t\t\t\t\t.multiplyScalar( newRadius )\r\n"
    "\t\t\t\t\t\t.add( this.object.position );\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\t// get the ray and translation plane to compute target\r\n"
    "\t\t\t\t\t_ray.origin.copy( this.object.position );\r\n"
    "\t\t\t\t\t_ray.direction.set( 0, 0, - 1 ).transformDirection( this.object.matrix );\r\n"
    "\r\n"
    "\t\t\t\t\t// if the camera is 20 degrees above the horizon then don't adjust the focus target to avoid\r\n"
    "\t\t\t\t\t// extremely large values\r\n"
    "\t\t\t\t\tif ( Math.abs( this.object.up.dot( _ray.direction ) ) < _TILT_LIMIT ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis.object.lookAt( this.target );\r\n"
    "\r\n"
    "\t\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\t\t_plane.setFromNormalAndCoplanarPoint( this.object.up, this.target );\r\n"
    "\t\t\t\t\t\t_ray.intersectPlane( _plane, this.target );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t} else if ( this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\tconst prevZoom = this.object.zoom;\r\n"
    "\t\t\tthis.object.zoom = Math.max( this.minZoom, Math.min( this.maxZoom, this.object.zoom / this._scale ) );\r\n"
    "\r\n"
    "\t\t\tif ( prevZoom !== this.object.zoom ) {\r\n"
    "\r\n"
    "\t\t\t\tthis.object.updateProjectionMatrix();\r\n"
    "\t\t\t\tzoomChanged = true;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._scale = 1;\r\n"
    "\t\tthis._performCursorZoom = false;\r\n"
    "\r\n"
    "\t\t// update condition is:\r\n"
    "\t\t// min(camera displacement, camera rotation in radians)^2 > EPS\r\n"
    "\t\t// using small-angle approximation cos(x/2) = 1 - x^2 / 8\r\n"
    "\r\n"
    "\t\tif ( zoomChanged ||\r\n"
    "\t\t\tthis._lastPosition.distanceToSquared( this.object.position ) > _EPS ||\r\n"
    "\t\t\t8 * ( 1 - this._lastQuaternion.dot( this.object.quaternion ) ) > _EPS ||\r\n"
    "\t\t\tthis._lastTargetPosition.distanceToSquared( this.target ) > _EPS ) {\r\n"
    "\r\n"
    "\t\t\tthis.dispatchEvent( _changeEvent );\r\n"
    "\r\n"
    "\t\t\tthis._lastPosition.copy( this.object.position );\r\n"
    "\t\t\tthis._lastQuaternion.copy( this.object.quaternion );\r\n"
    "\t\t\tthis._lastTargetPosition.copy( this.target );\r\n"
    "\r\n"
    "\t\t\treturn true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn false;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getAutoRotationAngle( deltaTime ) {\r\n"
    "\r\n"
    "\t\tif ( deltaTime !== null ) {\r\n"
    "\r\n"
    "\t\t\treturn ( _twoPI / 60 * this.autoRotateSpeed ) * deltaTime;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\treturn _twoPI / 60 / 60 * this.autoRotateSpeed;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getZoomScale( delta ) {\r\n"
    "\r\n"
    "\t\tconst normalizedDelta = Math.abs( delta * 0.01 );\r\n"
    "\t\treturn Math.pow( 0.95, this.zoomSpeed * normalizedDelta );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_rotateLeft( angle ) {\r\n"
    "\r\n"
    "\t\tthis._sphericalDelta.theta -= angle;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_rotateUp( angle ) {\r\n"
    "\r\n"
    "\t\tthis._sphericalDelta.phi -= angle;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_panLeft( distance, objectMatrix ) {\r\n"
    "\r\n"
    "\t\t_v.setFromMatrixColumn( objectMatrix, 0 ); // get X column of objectMatrix\r\n"
    "\t\t_v.multiplyScalar( - distance );\r\n"
    "\r\n"
    "\t\tthis._panOffset.add( _v );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_panUp( distance, objectMatrix ) {\r\n"
    "\r\n"
    "\t\tif ( this.screenSpacePanning === true ) {\r\n"
    "\r\n"
    "\t\t\t_v.setFromMatrixColumn( objectMatrix, 1 );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\t_v.setFromMatrixColumn( objectMatrix, 0 );\r\n"
    "\t\t\t_v.crossVectors( this.object.up, _v );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t_v.multiplyScalar( distance );\r\n"
    "\r\n"
    "\t\tthis._panOffset.add( _v );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// deltaX and deltaY are in pixels; right and down are positive\r\n"
    "\t_pan( deltaX, deltaY ) {\r\n"
    "\r\n"
    "\t\tconst element = this.domElement;\r\n"
    "\r\n"
    "\t\tif ( this.object.isPerspectiveCamera ) {\r\n"
    "\r\n"
    "\t\t\t// perspective\r\n"
    "\t\t\tconst position = this.object.position;\r\n"
    "\t\t\t_v.copy( position ).sub( this.target );\r\n"
    "\t\t\tlet targetDistance = _v.length();\r\n"
    "\r\n"
    "\t\t\t// half of the fov is center to top of screen\r\n"
    "\t\t\ttargetDistance *= Math.tan( ( this.object.fov / 2 ) * Math.PI / 180.0 );\r\n"
    "\r\n"
    "\t\t\t// we use only clientHeight here so aspect ratio does not distort speed\r\n"
    "\t\t\tthis._panLeft( 2 * deltaX * targetDistance / element.clientHeight, this.object.matrix );\r\n"
    "\t\t\tthis._panUp( 2 * deltaY * targetDistance / element.clientHeight, this.object.matrix );\r\n"
    "\r\n"
    "\t\t} else if ( this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\t// orthographic\r\n"
    "\t\t\tthis._panLeft( deltaX * ( this.object.right - this.object.left ) / this.object.zoom / element.clientWidth, this.object.matrix );\r\n"
    "\t\t\tthis._panUp( deltaY * ( this.object.top - this.object.bottom ) / this.object.zoom / element.clientHeight, this.object.matrix );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\t// camera neither orthographic nor perspective\r\n"
    "\t\t\tconsole.warn( 'WARNING: OrbitControls.js encountered an unknown camera type - pan disabled.' );\r\n"
    "\t\t\tthis.enablePan = false;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_dollyOut( dollyScale ) {\r\n"
    "\r\n"
    "\t\tif ( this.object.isPerspectiveCamera || this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\tthis._scale /= dollyScale;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconsole.warn( 'WARNING: OrbitControls.js encountered an unknown camera type - dolly/zoom disabled.' );\r\n"
    "\t\t\tthis.enableZoom = false;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_dollyIn( dollyScale ) {\r\n"
    "\r\n"
    "\t\tif ( this.object.isPerspectiveCamera || this.object.isOrthographicCamera ) {\r\n"
    "\r\n"
    "\t\t\tthis._scale *= dollyScale;\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconsole.warn( 'WARNING: OrbitControls.js encountered an unknown camera type - dolly/zoom disabled.' );\r\n"
    "\t\t\tthis.enableZoom = false;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_updateZoomParameters( x, y ) {\r\n"
    "\r\n"
    "\t\tif ( ! this.zoomToCursor ) {\r\n"
    "\r\n"
    "\t\t\treturn;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._performCursorZoom = true;\r\n"
    "\r\n"
    "\t\tconst rect = this.domElement.getBoundingClientRect();\r\n"
    "\t\tconst dx = x - rect.left;\r\n"
    "\t\tconst dy = y - rect.top;\r\n"
    "\t\tconst w = rect.width;\r\n"
    "\t\tconst h = rect.height;\r\n"
    "\r\n"
    "\t\tthis._mouse.x = ( dx / w ) * 2 - 1;\r\n"
    "\t\tthis._mouse.y = - ( dy / h ) * 2 + 1;\r\n"
    "\r\n"
    "\t\tthis._dollyDirection.set( this._mouse.x, this._mouse.y, 1 ).unproject( this.object ).sub( this.object.position ).normalize();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_clampDistance( dist ) {\r\n"
    "\r\n"
    "\t\treturn Math.max( this.minDistance, Math.min( this.maxDistance, dist ) );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t//\r\n"
    "\t// event callbacks - update the object state\r\n"
    "\t//\r\n"
    "\r\n"
    "\t_handleMouseDownRotate( event ) {\r\n"
    "\r\n"
    "\t\tthis._rotateStart.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseDownDolly( event ) {\r\n"
    "\r\n"
    "\t\tthis._updateZoomParameters( event.clientX, event.clientY );\r\n"
    "\t\tthis._dollyStart.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseDownPan( event ) {\r\n"
    "\r\n"
    "\t\tthis._panStart.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseMoveRotate( event ) {\r\n"
    "\r\n"
    "\t\tthis._rotateEnd.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t\tthis._rotateDelta.subVectors( this._rotateEnd, this._rotateStart ).multiplyScalar( this.rotateSpeed );\r\n"
    "\r\n"
    "\t\tconst element = this.domElement;\r\n"
    "\r\n"
    "\t\tthis._rotateLeft( _twoPI * this._rotateDelta.x / element.clientHeight ); // yes, height\r\n"
    "\r\n"
    "\t\tthis._rotateUp( _twoPI * this._rotateDelta.y / element.clientHeight );\r\n"
    "\r\n"
    "\t\tthis._rotateStart.copy( this._rotateEnd );\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseMoveDolly( event ) {\r\n"
    "\r\n"
    "\t\tthis._dollyEnd.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t\tthis._dollyDelta.subVectors( this._dollyEnd, this._dollyStart );\r\n"
    "\r\n"
    "\t\tif ( this._dollyDelta.y > 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._dollyOut( this._getZoomScale( this._dollyDelta.y ) );\r\n"
    "\r\n"
    "\t\t} else if ( this._dollyDelta.y < 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._dollyIn( this._getZoomScale( this._dollyDelta.y ) );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._dollyStart.copy( this._dollyEnd );\r\n"
    "\r\n"
    "\t\tif ( this.zoomToCursor ) {\r\n"
    "\r\n"
    "\t\t\t// update() resets the cursor zoom, so keep zooming towards the position where the drag started\r\n"
    "\r\n"
    "\t\t\tthis._performCursorZoom = true;\r\n"
    "\t\t\tthis._dollyDirection.set( this._mouse.x, this._mouse.y, 1 ).unproject( this.object ).sub( this.object.position ).normalize();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseMovePan( event ) {\r\n"
    "\r\n"
    "\t\tthis._panEnd.set( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t\tthis._panDelta.subVectors( this._panEnd, this._panStart ).multiplyScalar( this.panSpeed );\r\n"
    "\r\n"
    "\t\tthis._pan( this._panDelta.x, this._panDelta.y );\r\n"
    "\r\n"
    "\t\tthis._panStart.copy( this._panEnd );\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseWheel( event ) {\r\n"
    "\r\n"
    "\t\tthis._updateZoomParameters( event.clientX, event.clientY );\r\n"
    "\r\n"
    "\t\tif ( event.deltaY < 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._dollyIn( this._getZoomScale( event.deltaY ) );\r\n"
    "\r\n"
    "\t\t} else if ( event.deltaY > 0 ) {\r\n"
    "\r\n"
    "\t\t\tthis._dollyOut( this._getZoomScale( event.deltaY ) );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.update();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleKeyDown( event ) {\r\n"
    "\r\n"
    "\t\tlet needsUpdate = false;\r\n"
    "\r\n"
    "\t\tswitch ( event.code ) {\r\n"
    "\r\n"
    "\t\t\tcase this.keys.UP:\r\n"
    "\r\n"
    "\t\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableRotate ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._rotateUp( _twoPI * this.keyRotateSpeed / this.domElement.clientHeight );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enablePan ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._pan( 0, this.keyPanSpeed );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tneedsUpdate = true;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase this.keys.BOTTOM:\r\n"
    "\r\n"
    "\t\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableRotate ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._rotateUp( - _twoPI * this.keyRotateSpeed / this.domElement.clientHeight );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enablePan ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._pan( 0, - this.keyPanSpeed );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tneedsUpdate = true;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase this.keys.LEFT:\r\n"
    "\r\n"
    "\t\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableRotate ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._rotateLeft( _twoPI * this.keyRotateSpeed / this.domElement.clientHeight );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enablePan ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._pan( this.keyPanSpeed, 0 );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tneedsUpdate = true;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase this.keys.RIGHT:\r\n"
    "\r\n"
    "\t\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableRotate ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._rotateLeft( - _twoPI * this.keyRotateSpeed / this.domElement.clientHeight );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enablePan ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis._pan( - this.keyPanSpeed, 0 );\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tneedsUpdate = true;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( needsUpdate ) {\r\n"
    "\r\n"
    "\t\t\t// prevent the browser from scrolling on cursor keys\r\n"
    "\t\t\tevent.preventDefault();\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchStartRotate( event ) {\r\n"
    "\r\n"
    "\t\tif ( this._pointers.length === 1 ) {\r\n"
    "\r\n"
    "\t\t\tthis._rotateStart.set( event.pageX, event.pageY );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\t\tconst x = 0.5 * ( event.pageX + position.x );\r\n"
    "\t\t\tconst y = 0.5 * ( event.pageY + position.y );\r\n"
    "\r\n"
    "\t\t\tthis._rotateStart.set( x, y );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchStartPan( event ) {\r\n"
    "\r\n"
    "\t\tif ( this._pointers.length === 1 ) {\r\n"
    "\r\n"
    "\t\t\tthis._panStart.set( event.pageX, event.pageY );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\t\tconst x = 0.5 * ( event.pageX + position.x );\r\n"
    "\t\t\tconst y = 0.5 * ( event.pageY + position.y );\r\n"
    "\r\n"
    "\t\t\tthis._panStart.set( x, y );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchStartDolly( event ) {\r\n"
    "\r\n"
    "\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\tconst dx = event.pageX - position.x;\r\n"
    "\t\tconst dy = event.pageY - position.y;\r\n"
    "\r\n"
    "\t\tconst distance = Math.sqrt( dx * dx + dy * dy );\r\n"
    "\r\n"
    "\t\tthis._dollyStart.set( 0, distance );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchStartDollyPan( event ) {\r\n"
    "\r\n"
    "\t\tif ( this.enableZoom ) this._handleTouchStartDolly( event );\r\n"
    "\r\n"
    "\t\tif ( this.enablePan ) this._handleTouchStartPan( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchStartDollyRotate( event ) {\r\n"
    "\r\n"
    "\t\tif ( this.enableZoom ) this._handleTouchStartDolly( event );\r\n"
    "\r\n"
    "\t\tif ( this.enableRotate ) this._handleTouchStartRotate( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchMoveRotate( event ) {\r\n"
    "\r\n"
    "\t\tif ( this._pointers.length == 1 ) {\r\n"
    "\r\n"
    "\t\t\tthis._rotateEnd.set( event.pageX, event.pageY );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\t\tconst x = 0.5 * ( event.pageX + position.x );\r\n"
    "\t\t\tconst y = 0.5 * ( event.pageY + position.y );\r\n"
    "\r\n"
    "\t\t\tthis._rotateEnd.set( x, y );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._rotateDelta.subVectors( this._rotateEnd, this._rotateStart ).multiplyScalar( this.rotateSpeed );\r\n"
    "\r\n"
    "\t\tconst element = this.domElement;\r\n"
    "\r\n"
    "\t\tthis._rotateLeft( _twoPI * this._rotateDelta.x / element.clientHeight ); // yes, height\r\n"
    "\r\n"
    "\t\tthis._rotateUp( _twoPI * this._rotateDelta.y / element.clientHeight );\r\n"
    "\r\n"
    "\t\tthis._rotateStart.copy( this._rotateEnd );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchMovePan( event ) {\r\n"
    "\r\n"
    "\t\tif ( this._pointers.length === 1 ) {\r\n"
    "\r\n"
    "\t\t\tthis._panEnd.set( event.pageX, event.pageY );\r\n"
    "\r\n"
    "\t\t} else {\r\n"
    "\r\n"
    "\t\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\t\tconst x = 0.5 * ( event.pageX + position.x );\r\n"
    "\t\t\tconst y = 0.5 * ( event.pageY + position.y );\r\n"
    "\r\n"
    "\t\t\tthis._panEnd.set( x, y );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._panDelta.subVectors( this._panEnd, this._panStart ).multiplyScalar( this.panSpeed );\r\n"
    "\r\n"
    "\t\tthis._pan( this._panDelta.x, this._panDelta.y );\r\n"
    "\r\n"
    "\t\tthis._panStart.copy( this._panEnd );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchMoveDolly( event ) {\r\n"
    "\r\n"
    "\t\tconst position = this._getSecondPointerPosition( event );\r\n"
    "\r\n"
    "\t\tconst dx = event.pageX - position.x;\r\n"
    "\t\tconst dy = event.pageY - position.y;\r\n"
    "\r\n"
    "\t\tconst distance = Math.sqrt( dx * dx + dy * dy );\r\n"
    "\r\n"
    "\t\tthis._dollyEnd.set( 0, distance );\r\n"
    "\r\n"
    "\t\tthis._dollyDelta.set( 0, Math.pow( this._dollyEnd.y / this._dollyStart.y, this.zoomSpeed ) );\r\n"
    "\r\n"
    "\t\tthis._dollyOut( this._dollyDelta.y );\r\n"
    "\r\n"
    "\t\tthis._dollyStart.copy( this._dollyEnd );\r\n"
    "\r\n"
    "\t\tconst centerX = ( event.pageX + position.x ) * 0.5;\r\n"
    "\t\tconst centerY = ( event.pageY + position.y ) * 0.5;\r\n"
    "\r\n"
    "\t\tthis._updateZoomParameters( centerX, centerY );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchMoveDollyPan( event ) {\r\n"
    "\r\n"
    "\t\tif ( this.enableZoom ) this._handleTouchMoveDolly( event );\r\n"
    "\r\n"
    "\t\tif ( this.enablePan ) this._handleTouchMovePan( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleTouchMoveDollyRotate( event ) {\r\n"
    "\r\n"
    "\t\tif ( this.enableZoom ) this._handleTouchMoveDolly( event );\r\n"
    "\r\n"
    "\t\tif ( this.enableRotate ) this._handleTouchMoveRotate( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// pointers\r\n"
    "\r\n"
    "\t_addPointer( event ) {\r\n"
    "\r\n"
    "\t\tthis._pointers.push( event.pointerId );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_removePointer( event ) {\r\n"
    "\r\n"
    "\t\tdelete this._pointerPositions[ event.pointerId ];\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this._pointers.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tif ( this._pointers[ i ] == event.pointerId ) {\r\n"
    "\r\n"
    "\t\t\t\tthis._pointers.splice( i, 1 );\r\n"
    "\t\t\t\treturn;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_isTrackingPointer( event ) {\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this._pointers.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tif ( this._pointers[ i ] == event.pointerId ) return true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn false;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_trackPointer( event ) {\r\n"
    "\r\n"
    "\t\tlet position = this._pointerPositions[ event.pointerId ];\r\n"
    "\r\n"
    "\t\tif ( position === undefined ) {\r\n"
    "\r\n"
    "\t\t\tposition = new Vector2();\r\n"
    "\t\t\tthis._pointerPositions[ event.pointerId ] = position;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tposition.set( event.pageX, event.pageY );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getSecondPointerPosition( event ) {\r\n"
    "\r\n"
    "\t\tconst pointerId = ( event.pointerId === this._pointers[ 0 ] ) ? this._pointers[ 1 ] : this._pointers[ 0 ];\r\n"
    "\r\n"
    "\t\treturn this._pointerPositions[ pointerId ];\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t//\r\n"
    "\r\n"
    "\t_customWheelEvent( event ) {\r\n"
    "\r\n"
    "\t\tconst mode = event.deltaMode;\r\n"
    "\r\n"
    "\t\t// minimal wheel event altered to meet delta-zoom demand\r\n"
    "\t\tconst newEvent = {\r\n"
    "\t\t\tclientX: event.clientX,\r\n"
    "\t\t\tclientY: event.clientY,\r\n"
    "\t\t\tdeltaY: event.deltaY,\r\n"
    "\t\t};\r\n"
    "\r\n"
    "\t\tswitch ( mode ) {\r\n"
    "\r\n"
    "\t\t\tcase 1: // LINE_MODE\r\n"
    "\t\t\t\tnewEvent.deltaY *= 16;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase 2: // PAGE_MODE\r\n"
    "\t\t\t\tnewEvent.deltaY *= 100;\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\t// detect if event was triggered by pinching\r\n"
    "\t\tif ( event.ctrlKey && ! this._controlActive ) {\r\n"
    "\r\n"
    "\t\t\tnewEvent.deltaY *= 10;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\treturn newEvent;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onPointerDownSource[] =
    "function onPointerDown( event ) {\r\n"
    "\r\n"
    "\tif ( this.enabled === false ) return;\r\n"
    "\r\n"
    "\tif ( this._pointers.length === 0 ) {\r\n"
    "\r\n"
    "\t\tthis.domElement.setPointerCapture( event.pointerId );\r\n"
    "\r\n"
    "\t\tthis.domElement.ownerDocument.addEventListener( 'pointermove', this._onPointerMove );\r\n"
    "\t\tthis.domElement.ownerDocument.addEventListener( 'pointerup', this._onPointerUp );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t//\r\n"
    "\r\n"
    "\tif ( this._isTrackingPointer( event ) ) return;\r\n"
    "\r\n"
    "\t//\r\n"
    "\r\n"
    "\tthis._addPointer( event );\r\n"
    "\r\n"
    "\tif ( event.pointerType === 'touch' ) {\r\n"
    "\r\n"
    "\t\tthis._onTouchStart( event );\r\n"
    "\r\n"
    "\t} else {\r\n"
    "\r\n"
    "\t\tthis._onMouseDown( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tif ( this._cursorStyle === 'grab' ) {\r\n"
    "\r\n"
    "\t\tthis.domElement.style.cursor = 'grabbing';\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onPointerMoveSource[] =
    "function onPointerMove( event ) {\r\n"
    "\r\n"
    "\tif ( this.enabled === false ) return;\r\n"
    "\r\n"
    "\tif ( event.pointerType === 'touch' ) {\r\n"
    "\r\n"
    "\t\tthis._onTouchMove( event );\r\n"
    "\r\n"
    "\t} else {\r\n"
    "\r\n"
    "\t\tthis._onMouseMove( event );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onPointerUpSource[] =
    "function onPointerUp( event ) {\r\n"
    "\r\n"
    "\tthis._removePointer( event );\r\n"
    "\r\n"
    "\tswitch ( this._pointers.length ) {\r\n"
    "\r\n"
    "\t\tcase 0:\r\n"
    "\r\n"
    "\t\t\tthis.domElement.releasePointerCapture( event.pointerId );\r\n"
    "\r\n"
    "\t\t\tthis.domElement.ownerDocument.removeEventListener( 'pointermove', this._onPointerMove );\r\n"
    "\t\t\tthis.domElement.ownerDocument.removeEventListener( 'pointerup', this._onPointerUp );\r\n"
    "\r\n"
    "\t\t\tthis.dispatchEvent( _endEvent );\r\n"
    "\r\n"
    "\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t\t\tif ( this._cursorStyle === 'grab' ) {\r\n"
    "\r\n"
    "\t\t\t\tthis.domElement.style.cursor = 'grab';\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase 1:\r\n"
    "\r\n"
    "\t\t\tconst pointerId = this._pointers[ 0 ];\r\n"
    "\t\t\tconst position = this._pointerPositions[ pointerId ];\r\n"
    "\r\n"
    "\t\t\t// minimal placeholder event - allows state correction on pointer-up\r\n"
    "\t\t\tthis._onTouchStart( { pointerId: pointerId, pageX: position.x, pageY: position.y } );\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onMouseDownSource[] =
    "function onMouseDown( event ) {\r\n"
    "\r\n"
    "\tlet mouseAction;\r\n"
    "\r\n"
    "\tswitch ( event.button ) {\r\n"
    "\r\n"
    "\t\tcase 0:\r\n"
    "\r\n"
    "\t\t\tmouseAction = this.mouseButtons.LEFT;\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase 1:\r\n"
    "\r\n"
    "\t\t\tmouseAction = this.mouseButtons.MIDDLE;\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase 2:\r\n"
    "\r\n"
    "\t\t\tmouseAction = this.mouseButtons.RIGHT;\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tdefault:\r\n"
    "\r\n"
    "\t\t\tmouseAction = - 1;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tswitch ( mouseAction ) {\r\n"
    "\r\n"
    "\t\tcase MOUSE.DOLLY:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableZoom === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleMouseDownDolly( event );\r\n"
    "\r\n"
    "\t\t\tthis.state = _STATE.DOLLY;\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase MOUSE.ROTATE:\r\n"
    "\r\n"
    "\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\tif ( this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\t\tthis._handleMouseDownPan( event );\r\n"
    "\r\n"
    "\t\t\t\tthis.state = _STATE.PAN;\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tif ( this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\t\tthis._handleMouseDownRotate( event );\r\n"
    "\r\n"
    "\t\t\t\tthis.state = _STATE.ROTATE;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase MOUSE.PAN:\r\n"
    "\r\n"
    "\t\t\tif ( event.ctrlKey || event.metaKey || event.shiftKey ) {\r\n"
    "\r\n"
    "\t\t\t\tif ( this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\t\tthis._handleMouseDownRotate( event );\r\n"
    "\r\n"
    "\t\t\t\tthis.state = _STATE.ROTATE;\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tif ( this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\t\tthis._handleMouseDownPan( event );\r\n"
    "\r\n"
    "\t\t\t\tthis.state = _STATE.PAN;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tdefault:\r\n"
    "\r\n"
    "\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tif ( this.state !== _STATE.NONE ) {\r\n"
    "\r\n"
    "\t\tthis.dispatchEvent( _startEvent );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onMouseMoveSource[] =
    "function onMouseMove( event ) {\r\n"
    "\r\n"
    "\tswitch ( this.state ) {\r\n"
    "\r\n"
    "\t\tcase _STATE.ROTATE:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleMouseMoveRotate( event );\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase _STATE.DOLLY:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableZoom === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleMouseMoveDolly( event );\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase _STATE.PAN:\r\n"
    "\r\n"
    "\t\t\tif ( this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleMouseMovePan( event );\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onMouseWheelSource[] =
    "function onMouseWheel( event ) {\r\n"
    "\r\n"
    "\tif ( this.enabled === false || this.enableZoom === false || this.state !== _STATE.NONE ) return;\r\n"
    "\r\n"
    "\tevent.preventDefault();\r\n"
    "\r\n"
    "\tthis.dispatchEvent( _startEvent );\r\n"
    "\r\n"
    "\tthis._handleMouseWheel( this._customWheelEvent( event ) );\r\n"
    "\r\n"
    "\tthis.dispatchEvent( _endEvent );\r\n"
    "\r\n"
    "}";

constexpr char orbit_onKeyDownSource[] =
    "function onKeyDown( event ) {\r\n"
    "\r\n"
    "\tif ( this.enabled === false ) return;\r\n"
    "\r\n"
    "\tthis._handleKeyDown( event );\r\n"
    "\r\n"
    "}";

constexpr char orbit_onTouchStartSource[] =
    "function onTouchStart( event ) {\r\n"
    "\r\n"
    "\tthis._trackPointer( event );\r\n"
    "\r\n"
    "\tswitch ( this._pointers.length ) {\r\n"
    "\r\n"
    "\t\tcase 1:\r\n"
    "\r\n"
    "\t\t\tswitch ( this.touches.ONE ) {\r\n"
    "\r\n"
    "\t\t\t\tcase TOUCH.ROTATE:\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableRotate === false ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis.state = _STATE.NONE;\r\n"
    "\t\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tthis._handleTouchStartRotate( event );\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.TOUCH_ROTATE;\r\n"
    "\r\n"
    "\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\tcase TOUCH.PAN:\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enablePan === false ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tthis.state = _STATE.NONE;\r\n"
    "\t\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tthis._handleTouchStartPan( event );\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.TOUCH_PAN;\r\n"
    "\r\n"
    "\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\tdefault:\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase 2:\r\n"
    "\r\n"
    "\t\t\tswitch ( this.touches.TWO ) {\r\n"
    "\r\n"
    "\t\t\t\tcase TOUCH.DOLLY_PAN:\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableZoom === false && this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\t\t\tthis._handleTouchStartDollyPan( event );\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.TOUCH_DOLLY_PAN;\r\n"
    "\r\n"
    "\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\tcase TOUCH.DOLLY_ROTATE:\r\n"
    "\r\n"
    "\t\t\t\t\tif ( this.enableZoom === false && this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\t\t\tthis._handleTouchStartDollyRotate( event );\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.TOUCH_DOLLY_ROTATE;\r\n"
    "\r\n"
    "\t\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\t\tdefault:\r\n"
    "\r\n"
    "\t\t\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tdefault:\r\n"
    "\r\n"
    "\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tif ( this.state !== _STATE.NONE ) {\r\n"
    "\r\n"
    "\t\tthis.dispatchEvent( _startEvent );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onTouchMoveSource[] =
    "function onTouchMove( event ) {\r\n"
    "\r\n"
    "\tthis._trackPointer( event );\r\n"
    "\r\n"
    "\tswitch ( this.state ) {\r\n"
    "\r\n"
    "\t\tcase _STATE.TOUCH_ROTATE:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleTouchMoveRotate( event );\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase _STATE.TOUCH_PAN:\r\n"
    "\r\n"
    "\t\t\tif ( this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleTouchMovePan( event );\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase _STATE.TOUCH_DOLLY_PAN:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableZoom === false && this.enablePan === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleTouchMoveDollyPan( event );\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tcase _STATE.TOUCH_DOLLY_ROTATE:\r\n"
    "\r\n"
    "\t\t\tif ( this.enableZoom === false && this.enableRotate === false ) return;\r\n"
    "\r\n"
    "\t\t\tthis._handleTouchMoveDollyRotate( event );\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t\tbreak;\r\n"
    "\r\n"
    "\t\tdefault:\r\n"
    "\r\n"
    "\t\t\tthis.state = _STATE.NONE;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_onContextMenuSource[] =
    "function onContextMenu( event ) {\r\n"
    "\r\n"
    "\tif ( this.enabled === false ) return;\r\n"
    "\r\n"
    "\tevent.preventDefault();\r\n"
    "\r\n"
    "}";

constexpr char orbit_interceptControlDownSource[] =
    "function interceptControlDown( event ) {\r\n"
    "\r\n"
    "\tif ( event.key === 'Control' ) {\r\n"
    "\r\n"
    "\t\tthis._controlActive = true;\r\n"
    "\r\n"
    "\t\tconst document = this.domElement.getRootNode(); // offscreen canvas compatibility\r\n"
    "\r\n"
    "\t\tdocument.addEventListener( 'keyup', this._interceptControlUp, { passive: true, capture: true } );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr char orbit_interceptControlUpSource[] =
    "function interceptControlUp( event ) {\r\n"
    "\r\n"
    "\tif ( event.key === 'Control' ) {\r\n"
    "\r\n"
    "\t\tthis._controlActive = false;\r\n"
    "\r\n"
    "\t\tconst document = this.domElement.getRootNode(); // offscreen canvas compatibility\r\n"
    "\r\n"
    "\t\tdocument.removeEventListener( 'keyup', this._interceptControlUp, { passive: true, capture: true } );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";


std::string sourceSlice(const char* source, std::size_t start, std::size_t length) {
    return std::string(source + start, length);
}

void method(JSValue prototype, const char* name, JSValue::NativeFunction callback,
            unsigned arity, const Args& captures, const std::string& source) {
    JSPropertyDescriptor descriptor;
    descriptor.value = JSValue::function(callback, captures, name, arity);
    descriptor.value->setFunctionSourceText(source);
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

void accessor(JSValue prototype, const char* name, JSValue::NativeFunction callback,
              bool setter, const Args& captures, const std::string& source) {
    auto fn = JSValue::function(callback, captures, std::string(setter ? "set " : "get ") + name,
                                setter ? 1u : 0u);
    fn.setFunctionSourceText(source);
    auto descriptor = prototype.getOwnPropertyDescriptor(name).value_or(JSPropertyDescriptor{});
    if (setter) descriptor.setter = fn;
    else descriptor.getter = fn;
    descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

void helper(JSValue module, const char* name, JSValue::NativeFunction callback,
            unsigned arity, const char* source) {
    auto fn = JSValue::constructor(callback, {module}, name, arity, JSValue::ConstructorKind::Callable);
    fn.setFunctionSourceText(source);
    own(module, name, fn);
}

JSValue spherical_constructor(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    JSValue radius = arg(args, 0);
    if (radius.isUndefined()) radius = JSValue(1);
    JSValue phi = arg(args, 1);
    if (phi.isUndefined()) phi = JSValue(0);
    JSValue theta = arg(args, 2);
    if (theta.isUndefined()) theta = JSValue(0);
    Reference{self, "radius"}.set(radius);
    Reference{self, "phi"}.set(phi);
    Reference{self, "theta"}.set(theta);
    return {};
}

JSValue spherical_set(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue radius = arg(args, 0);
    const JSValue phi = arg(args, 1);
    const JSValue theta = arg(args, 2);
    Reference{self, "radius"}.set(radius);
    Reference{self, "phi"}.set(phi);
    Reference{self, "theta"}.set(theta);
    return self;
}

JSValue spherical_copy(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue other = arg(args, 0);
    Reference{self, "radius"}.set(other.get("radius"));
    Reference{self, "phi"}.set(other.get("phi"));
    Reference{self, "theta"}.set(other.get("theta"));
    return self;
}

JSValue spherical_makeSafe(const JSValue& receiver, const Args&, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue EPS = JSValue(0.000001);
    Reference{self, "phi"}.set(module.get("clamp").call(JSValue{}, {self.get("phi"), EPS, Operands{nativeGlobalBinding("Math").get("PI"), EPS}.evaluate("-")}));
    return self;
}

JSValue spherical_setFromVector3(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue v = arg(args, 0);
    return Invocation{self, "setFromCartesianCoords"}({v.get("x"), v.get("y"), v.get("z")});
}

JSValue spherical_setFromCartesianCoords(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    JSValue x = arg(args, 0);
    JSValue y = arg(args, 1);
    JSValue z = arg(args, 2);
    Reference{self, "radius"}.set(Invocation{nativeGlobalBinding("Math"), "sqrt"}({Operands{Operands{Operands{x, x}.evaluate("*"), Operands{y, y}.evaluate("*")}.evaluate("+"), Operands{z, z}.evaluate("*")}.evaluate("+")}));
    if (self.get("radius").strictEquals(JSValue(0))) {
        Reference{self, "theta"}.set(JSValue(0));
        Reference{self, "phi"}.set(JSValue(0));
    } else {
        Reference{self, "theta"}.set(Invocation{nativeGlobalBinding("Math"), "atan2"}({x, z}));
        Reference{self, "phi"}.set(Invocation{nativeGlobalBinding("Math"), "acos"}({module.get("clamp").call(JSValue{}, {Operands{y, self.get("radius")}.evaluate("/"), JSValue(-JSValue(1).toNumber()), JSValue(1)})}));
    }
    return self;
}

JSValue spherical_clone(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    return Invocation{self.get("constructor").construct({}), "copy"}({self});
}

JSValue makeSphericalConstructor() {
    auto module = JSValue::object(nullptr);
    own(module, "clamp", nativeMathUtilsClamp());
    auto constructor = JSValue::constructor(spherical_constructor, {}, "Spherical", 0);
    constructor.setFunctionSourceText(sphericalSource);
    own(module, "Spherical", constructor);
    auto prototype = constructor.get("prototype");
    method(prototype, "set", spherical_set, 3, {}, sourceSlice(sphericalSource, 1176, 120));
    method(prototype, "copy", spherical_copy, 1, {}, sourceSlice(sphericalSource, 1493, 126));
    method(prototype, "makeSafe", spherical_makeSafe, 0, {module}, sourceSlice(sphericalSource, 1795, 116));
    method(prototype, "setFromVector3", spherical_setFromVector3, 1, {}, sourceSlice(sphericalSource, 2144, 85));
    method(prototype, "setFromCartesianCoords", spherical_setFromCartesianCoords, 3, {module}, sourceSlice(sphericalSource, 2494, 308));
    method(prototype, "clone", spherical_clone, 0, {}, sourceSlice(sphericalSource, 2943, 64));
    return constructor;
}

JSValue orbit_constructor(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    const JSValue object = arg(args, 0);
    JSValue domElement = arg(args, 1);
    if (domElement.isUndefined()) domElement = JSValue(nullptr);
    JSValue self = module.get("OrbitControls").getPrototype().construct({object, domElement}, receiver);
    Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
    Reference{self, "target"}.set(module.get("Vector3").construct({}));
    Reference{self, "cursor"}.set(module.get("Vector3").construct({}));
    Reference{self, "minDistance"}.set(JSValue(0));
    Reference{self, "maxDistance"}.set(nativeGlobalBinding("Infinity"));
    Reference{self, "minZoom"}.set(JSValue(0));
    Reference{self, "maxZoom"}.set(nativeGlobalBinding("Infinity"));
    Reference{self, "minTargetRadius"}.set(JSValue(0));
    Reference{self, "maxTargetRadius"}.set(nativeGlobalBinding("Infinity"));
    Reference{self, "minPolarAngle"}.set(JSValue(0));
    Reference{self, "maxPolarAngle"}.set(nativeGlobalBinding("Math").get("PI"));
    Reference{self, "minAzimuthAngle"}.set(JSValue(-nativeGlobalBinding("Infinity").toNumber()));
    Reference{self, "maxAzimuthAngle"}.set(nativeGlobalBinding("Infinity"));
    Reference{self, "enableDamping"}.set(JSValue(false));
    Reference{self, "dampingFactor"}.set(JSValue(0.05));
    Reference{self, "enableZoom"}.set(JSValue(true));
    Reference{self, "zoomSpeed"}.set(JSValue(1));
    Reference{self, "enableRotate"}.set(JSValue(true));
    Reference{self, "rotateSpeed"}.set(JSValue(1));
    Reference{self, "keyRotateSpeed"}.set(JSValue(1));
    Reference{self, "enablePan"}.set(JSValue(true));
    Reference{self, "panSpeed"}.set(JSValue(1));
    Reference{self, "screenSpacePanning"}.set(JSValue(true));
    Reference{self, "keyPanSpeed"}.set(JSValue(7));
    Reference{self, "zoomToCursor"}.set(JSValue(false));
    Reference{self, "autoRotate"}.set(JSValue(false));
    Reference{self, "autoRotateSpeed"}.set(JSValue(2));
    Reference{self, "keys"}.set(makeObject({{"LEFT", JSValue("ArrowLeft")}, {"UP", JSValue("ArrowUp")}, {"RIGHT", JSValue("ArrowRight")}, {"BOTTOM", JSValue("ArrowDown")}}));
    Reference{self, "mouseButtons"}.set(makeObject({{"LEFT", module.get("MOUSE").get("ROTATE")}, {"MIDDLE", module.get("MOUSE").get("DOLLY")}, {"RIGHT", module.get("MOUSE").get("PAN")}}));
    Reference{self, "touches"}.set(makeObject({{"ONE", module.get("TOUCH").get("ROTATE")}, {"TWO", module.get("TOUCH").get("DOLLY_PAN")}}));
    Reference{self, "target0"}.set(Invocation{self.get("target"), "clone"}());
    Reference{self, "position0"}.set(Invocation{self.get("object").get("position"), "clone"}());
    Reference{self, "zoom0"}.set(self.get("object").get("zoom"));
    Reference{self, "_cursorStyle"}.set(JSValue("auto"));
    Reference{self, "_domElementKeyEvents"}.set(JSValue(nullptr));
    Reference{self, "_lastPosition"}.set(module.get("Vector3").construct({}));
    Reference{self, "_lastQuaternion"}.set(module.get("Quaternion").construct({}));
    Reference{self, "_lastTargetPosition"}.set(module.get("Vector3").construct({}));
    Reference{self, "_quat"}.set(Invocation{module.get("Quaternion").construct({}), "setFromUnitVectors"}({object.get("up"), module.get("Vector3").construct({JSValue(0), JSValue(1), JSValue(0)})}));
    Reference{self, "_quatInverse"}.set(Invocation{Invocation{self.get("_quat"), "clone"}(), "invert"}());
    Reference{self, "_spherical"}.set(module.get("Spherical").construct({}));
    Reference{self, "_sphericalDelta"}.set(module.get("Spherical").construct({}));
    Reference{self, "_scale"}.set(JSValue(1));
    Reference{self, "_panOffset"}.set(module.get("Vector3").construct({}));
    Reference{self, "_rotateStart"}.set(module.get("Vector2").construct({}));
    Reference{self, "_rotateEnd"}.set(module.get("Vector2").construct({}));
    Reference{self, "_rotateDelta"}.set(module.get("Vector2").construct({}));
    Reference{self, "_panStart"}.set(module.get("Vector2").construct({}));
    Reference{self, "_panEnd"}.set(module.get("Vector2").construct({}));
    Reference{self, "_panDelta"}.set(module.get("Vector2").construct({}));
    Reference{self, "_dollyStart"}.set(module.get("Vector2").construct({}));
    Reference{self, "_dollyEnd"}.set(module.get("Vector2").construct({}));
    Reference{self, "_dollyDelta"}.set(module.get("Vector2").construct({}));
    Reference{self, "_dollyDirection"}.set(module.get("Vector3").construct({}));
    Reference{self, "_mouse"}.set(module.get("Vector2").construct({}));
    Reference{self, "_performCursorZoom"}.set(JSValue(false));
    Reference{self, "_pointers"}.set(JSValue::array());
    Reference{self, "_pointerPositions"}.set(makeObject({}));
    Reference{self, "_controlActive"}.set(JSValue(false));
    Reference{self, "_onPointerMove"}.set(Invocation{module.get("onPointerMove"), "bind"}({self}));
    Reference{self, "_onPointerDown"}.set(Invocation{module.get("onPointerDown"), "bind"}({self}));
    Reference{self, "_onPointerUp"}.set(Invocation{module.get("onPointerUp"), "bind"}({self}));
    Reference{self, "_onContextMenu"}.set(Invocation{module.get("onContextMenu"), "bind"}({self}));
    Reference{self, "_onMouseWheel"}.set(Invocation{module.get("onMouseWheel"), "bind"}({self}));
    Reference{self, "_onKeyDown"}.set(Invocation{module.get("onKeyDown"), "bind"}({self}));
    Reference{self, "_onTouchStart"}.set(Invocation{module.get("onTouchStart"), "bind"}({self}));
    Reference{self, "_onTouchMove"}.set(Invocation{module.get("onTouchMove"), "bind"}({self}));
    Reference{self, "_onMouseDown"}.set(Invocation{module.get("onMouseDown"), "bind"}({self}));
    Reference{self, "_onMouseMove"}.set(Invocation{module.get("onMouseMove"), "bind"}({self}));
    Reference{self, "_interceptControlDown"}.set(Invocation{module.get("interceptControlDown"), "bind"}({self}));
    Reference{self, "_interceptControlUp"}.set(Invocation{module.get("interceptControlUp"), "bind"}({self}));
    if (!self.get("domElement").strictEquals(JSValue(nullptr))) {
        Invocation{self, "connect"}({self.get("domElement")});
    }
    Invocation{self, "update"}();
    return self;
}

JSValue orbit_set_cursorStyle(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue type = arg(args, 0);
    Reference{self, "_cursorStyle"}.set(type);
    if (type.strictEquals(JSValue("grab"))) {
        Reference{self.get("domElement").get("style"), "cursor"}.set(JSValue("grab"));
    } else {
        Reference{self.get("domElement").get("style"), "cursor"}.set(JSValue("auto"));
    }
    return {};
}

JSValue orbit_get_cursorStyle(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    return self.get("_cursorStyle");
}

JSValue orbit_connect(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue element = arg(args, 0);
    Invocation{module.get("OrbitControls").get("prototype").getPrototype(), "connect", self}({element});
    Invocation{self.get("domElement"), "addEventListener"}({JSValue("pointerdown"), self.get("_onPointerDown")});
    Invocation{self.get("domElement"), "addEventListener"}({JSValue("pointercancel"), self.get("_onPointerUp")});
    Invocation{self.get("domElement"), "addEventListener"}({JSValue("contextmenu"), self.get("_onContextMenu")});
    Invocation{self.get("domElement"), "addEventListener"}({JSValue("wheel"), self.get("_onMouseWheel"), makeObject({{"passive", JSValue(false)}})});
    const JSValue document = Invocation{self.get("domElement"), "getRootNode"}();
    Invocation{document, "addEventListener"}({JSValue("keydown"), self.get("_interceptControlDown"), makeObject({{"passive", JSValue(true)}, {"capture", JSValue(true)}})});
    Reference{self.get("domElement").get("style"), "touchAction"}.set(JSValue("none"));
    return {};
}

JSValue orbit_disconnect(const JSValue& receiver, const Args&, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
    Invocation{self.get("domElement"), "removeEventListener"}({JSValue("pointerdown"), self.get("_onPointerDown")});
    Invocation{self.get("domElement").get("ownerDocument"), "removeEventListener"}({JSValue("pointermove"), self.get("_onPointerMove")});
    Invocation{self.get("domElement").get("ownerDocument"), "removeEventListener"}({JSValue("pointerup"), self.get("_onPointerUp")});
    Invocation{self.get("domElement"), "removeEventListener"}({JSValue("pointercancel"), self.get("_onPointerUp")});
    Invocation{self.get("domElement"), "removeEventListener"}({JSValue("wheel"), self.get("_onMouseWheel")});
    Invocation{self.get("domElement"), "removeEventListener"}({JSValue("contextmenu"), self.get("_onContextMenu")});
    Invocation{self, "stopListenToKeyEvents"}();
    const JSValue document = Invocation{self.get("domElement"), "getRootNode"}();
    Invocation{document, "removeEventListener"}({JSValue("keydown"), self.get("_interceptControlDown"), makeObject({{"capture", JSValue(true)}})});
    Invocation{document, "removeEventListener"}({JSValue("keyup"), self.get("_interceptControlUp"), makeObject({{"capture", JSValue(true)}})});
    Reference{self, "_controlActive"}.set(JSValue(false));
    Reference{self.get("_pointers"), "length"}.set(JSValue(0));
    Reference{self, "_pointerPositions"}.set(makeObject({}));
    Reference{self.get("domElement").get("style"), "touchAction"}.set(JSValue(""));
    Reference{self.get("domElement").get("style"), "cursor"}.set(JSValue("auto"));
    return {};
}

JSValue orbit_dispose(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    Invocation{self, "disconnect"}();
    return {};
}

JSValue orbit_getPolarAngle(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    return self.get("_spherical").get("phi");
}

JSValue orbit_getAzimuthalAngle(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    return self.get("_spherical").get("theta");
}

JSValue orbit_getDistance(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    return Invocation{self.get("object").get("position"), "distanceTo"}({self.get("target")});
}

JSValue orbit_listenToKeyEvents(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue domElement = arg(args, 0);
    Invocation{domElement, "addEventListener"}({JSValue("keydown"), self.get("_onKeyDown")});
    Reference{self, "_domElementKeyEvents"}.set(domElement);
    return {};
}

JSValue orbit_stopListenToKeyEvents(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    if (!self.get("_domElementKeyEvents").strictEquals(JSValue(nullptr))) {
        Invocation{self.get("_domElementKeyEvents"), "removeEventListener"}({JSValue("keydown"), self.get("_onKeyDown")});
        Reference{self, "_domElementKeyEvents"}.set(JSValue(nullptr));
    }
    return {};
}

JSValue orbit_saveState(const JSValue& receiver, const Args&, const Args&) {
    JSValue self = receiver;
    Invocation{self.get("target0"), "copy"}({self.get("target")});
    Invocation{self.get("position0"), "copy"}({self.get("object").get("position")});
    Reference{self, "zoom0"}.set(self.get("object").get("zoom"));
    return {};
}

JSValue orbit_reset(const JSValue& receiver, const Args&, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    Invocation{self.get("target"), "copy"}({self.get("target0")});
    Invocation{self.get("object").get("position"), "copy"}({self.get("position0")});
    Reference{self.get("object"), "zoom"}.set(self.get("zoom0"));
    Invocation{self.get("object"), "updateProjectionMatrix"}();
    Invocation{self, "dispatchEvent"}({module.get("_changeEvent")});
    Invocation{self, "update"}();
    Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
    return {};
}

JSValue orbit_pan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue deltaX = arg(args, 0);
    const JSValue deltaY = arg(args, 1);
    Invocation{self, "_pan"}({deltaX, deltaY});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit_dollyIn(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue dollyScale = arg(args, 0);
    Invocation{self, "_dollyIn"}({dollyScale});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit_dollyOut(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue dollyScale = arg(args, 0);
    Invocation{self, "_dollyOut"}({dollyScale});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit_rotateLeft(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue angle = arg(args, 0);
    Invocation{self, "_rotateLeft"}({angle});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit_rotateUp(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue angle = arg(args, 0);
    Invocation{self, "_rotateUp"}({angle});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit_update(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    JSValue deltaTime = arg(args, 0);
    if (deltaTime.isUndefined()) deltaTime = JSValue(nullptr);
    const JSValue position = self.get("object").get("position");
    Invocation{Invocation{module.get("_v"), "copy"}({position}), "sub"}({self.get("target")});
    Invocation{module.get("_v"), "applyQuaternion"}({self.get("_quat")});
    Invocation{self.get("_spherical"), "setFromVector3"}({module.get("_v")});
    if ((self.get("autoRotate").toBoolean() && self.get("state").strictEquals(module.get("_STATE").get("NONE")))) {
        Invocation{self, "_rotateLeft"}({Invocation{self, "_getAutoRotationAngle"}({deltaTime})});
    }
    if (self.get("enableDamping").toBoolean()) {
        Reference{self.get("_spherical"), "theta"}.read().update("+", Operands{self.get("_sphericalDelta").get("theta"), self.get("dampingFactor")}.evaluate("*"));
        Reference{self.get("_spherical"), "phi"}.read().update("+", Operands{self.get("_sphericalDelta").get("phi"), self.get("dampingFactor")}.evaluate("*"));
    } else {
        Reference{self.get("_spherical"), "theta"}.read().update("+", self.get("_sphericalDelta").get("theta"));
        Reference{self.get("_spherical"), "phi"}.read().update("+", self.get("_sphericalDelta").get("phi"));
    }
    JSValue min = self.get("minAzimuthAngle");
    JSValue max = self.get("maxAzimuthAngle");
    if ((nativeGlobalBinding("isFinite").call(JSValue{}, {min}).toBoolean() && nativeGlobalBinding("isFinite").call(JSValue{}, {max}).toBoolean())) {
        if (Operands{min, JSValue(-nativeGlobalBinding("Math").get("PI").toNumber())}.evaluate("<").toBoolean()) {
            min = Operands{min, module.get("_twoPI")}.evaluate("+");
        } else {
            if (Operands{min, nativeGlobalBinding("Math").get("PI")}.evaluate(">").toBoolean()) {
                min = Operands{min, module.get("_twoPI")}.evaluate("-");
            }
        }
        if (Operands{max, JSValue(-nativeGlobalBinding("Math").get("PI").toNumber())}.evaluate("<").toBoolean()) {
            max = Operands{max, module.get("_twoPI")}.evaluate("+");
        } else {
            if (Operands{max, nativeGlobalBinding("Math").get("PI")}.evaluate(">").toBoolean()) {
                max = Operands{max, module.get("_twoPI")}.evaluate("-");
            }
        }
        if (Operands{min, max}.evaluate("<=").toBoolean()) {
            Reference{self.get("_spherical"), "theta"}.set(Invocation{nativeGlobalBinding("Math"), "max"}({min, Invocation{nativeGlobalBinding("Math"), "min"}({max, self.get("_spherical").get("theta")})}));
        } else {
            Reference{self.get("_spherical"), "theta"}.set((Operands{self.get("_spherical").get("theta"), Operands{Operands{min, max}.evaluate("+"), JSValue(2)}.evaluate("/")}.evaluate(">").toBoolean() ? Invocation{nativeGlobalBinding("Math"), "max"}({min, self.get("_spherical").get("theta")}) : Invocation{nativeGlobalBinding("Math"), "min"}({max, self.get("_spherical").get("theta")})));
        }
    }
    Reference{self.get("_spherical"), "phi"}.set(Invocation{nativeGlobalBinding("Math"), "max"}({self.get("minPolarAngle"), Invocation{nativeGlobalBinding("Math"), "min"}({self.get("maxPolarAngle"), self.get("_spherical").get("phi")})}));
    Invocation{self.get("_spherical"), "makeSafe"}();
    if (self.get("enableDamping").strictEquals(JSValue(true))) {
        Invocation{self.get("target"), "addScaledVector"}({self.get("_panOffset"), self.get("dampingFactor")});
    } else {
        Invocation{self.get("target"), "add"}({self.get("_panOffset")});
    }
    Invocation{self.get("target"), "sub"}({self.get("cursor")});
    Invocation{self.get("target"), "clampLength"}({self.get("minTargetRadius"), self.get("maxTargetRadius")});
    Invocation{self.get("target"), "add"}({self.get("cursor")});
    JSValue zoomChanged = JSValue(false);
    if (((self.get("zoomToCursor").toBoolean() && self.get("_performCursorZoom").toBoolean()) || self.get("object").get("isOrthographicCamera").toBoolean())) {
        Reference{self.get("_spherical"), "radius"}.set(Invocation{self, "_clampDistance"}({self.get("_spherical").get("radius")}));
    } else {
        const JSValue prevRadius = self.get("_spherical").get("radius");
        Reference{self.get("_spherical"), "radius"}.set(Invocation{self, "_clampDistance"}({Operands{self.get("_spherical").get("radius"), self.get("_scale")}.evaluate("*")}));
        zoomChanged = JSValue(!Operands{prevRadius, self.get("_spherical").get("radius")}.equal());
    }
    Invocation{module.get("_v"), "setFromSpherical"}({self.get("_spherical")});
    Invocation{module.get("_v"), "applyQuaternion"}({self.get("_quatInverse")});
    Invocation{Invocation{position, "copy"}({self.get("target")}), "add"}({module.get("_v")});
    Invocation{self.get("object"), "lookAt"}({self.get("target")});
    if (self.get("enableDamping").strictEquals(JSValue(true))) {
        Reference{self.get("_sphericalDelta"), "theta"}.read().update("*", Operands{JSValue(1), self.get("dampingFactor")}.evaluate("-"));
        Reference{self.get("_sphericalDelta"), "phi"}.read().update("*", Operands{JSValue(1), self.get("dampingFactor")}.evaluate("-"));
        Invocation{self.get("_panOffset"), "multiplyScalar"}({Operands{JSValue(1), self.get("dampingFactor")}.evaluate("-")});
    } else {
        Invocation{self.get("_sphericalDelta"), "set"}({JSValue(0), JSValue(0), JSValue(0)});
        Invocation{self.get("_panOffset"), "set"}({JSValue(0), JSValue(0), JSValue(0)});
    }
    if ((self.get("zoomToCursor").toBoolean() && self.get("_performCursorZoom").toBoolean())) {
        JSValue newRadius = JSValue(nullptr);
        if (self.get("object").get("isPerspectiveCamera").toBoolean()) {
            const JSValue prevRadius = Invocation{module.get("_v"), "length"}();
            newRadius = Invocation{self, "_clampDistance"}({Operands{prevRadius, self.get("_scale")}.evaluate("*")});
            const JSValue radiusDelta = Operands{prevRadius, newRadius}.evaluate("-");
            Invocation{self.get("object").get("position"), "addScaledVector"}({self.get("_dollyDirection"), radiusDelta});
            Invocation{self.get("object"), "updateMatrixWorld"}();
            zoomChanged = JSValue(!(!(radiusDelta.toBoolean())));
        } else {
            if (self.get("object").get("isOrthographicCamera").toBoolean()) {
                const JSValue mouseBefore = module.get("Vector3").construct({self.get("_mouse").get("x"), self.get("_mouse").get("y"), JSValue(0)});
                Invocation{mouseBefore, "unproject"}({self.get("object")});
                const JSValue prevZoom = self.get("object").get("zoom");
                Reference{self.get("object"), "zoom"}.set(Invocation{nativeGlobalBinding("Math"), "max"}({self.get("minZoom"), Invocation{nativeGlobalBinding("Math"), "min"}({self.get("maxZoom"), Operands{self.get("object").get("zoom"), self.get("_scale")}.evaluate("/")})}));
                Invocation{self.get("object"), "updateProjectionMatrix"}();
                zoomChanged = JSValue(!prevZoom.strictEquals(self.get("object").get("zoom")));
                const JSValue mouseAfter = module.get("Vector3").construct({self.get("_mouse").get("x"), self.get("_mouse").get("y"), JSValue(0)});
                Invocation{mouseAfter, "unproject"}({self.get("object")});
                Invocation{Invocation{self.get("object").get("position"), "sub"}({mouseAfter}), "add"}({mouseBefore});
                Invocation{self.get("object"), "updateMatrixWorld"}();
                newRadius = Invocation{module.get("_v"), "length"}();
            } else {
                Invocation{consoleObject(), "warn"}({JSValue("WARNING: OrbitControls.js encountered an unknown camera type - zoom to cursor disabled.")});
                Reference{self, "zoomToCursor"}.set(JSValue(false));
            }
        }
        if (!newRadius.strictEquals(JSValue(nullptr))) {
            if (self.get("screenSpacePanning").toBoolean()) {
                Invocation{Invocation{Invocation{Invocation{self.get("target"), "set"}({JSValue(0), JSValue(0), JSValue(-JSValue(1).toNumber())}), "transformDirection"}({self.get("object").get("matrix")}), "multiplyScalar"}({newRadius}), "add"}({self.get("object").get("position")});
            } else {
                Invocation{module.get("_ray").get("origin"), "copy"}({self.get("object").get("position")});
                Invocation{Invocation{module.get("_ray").get("direction"), "set"}({JSValue(0), JSValue(0), JSValue(-JSValue(1).toNumber())}), "transformDirection"}({self.get("object").get("matrix")});
                if (Operands{Invocation{nativeGlobalBinding("Math"), "abs"}({Invocation{self.get("object").get("up"), "dot"}({module.get("_ray").get("direction")})}), module.get("_TILT_LIMIT")}.evaluate("<").toBoolean()) {
                    Invocation{self.get("object"), "lookAt"}({self.get("target")});
                } else {
                    Invocation{module.get("_plane"), "setFromNormalAndCoplanarPoint"}({self.get("object").get("up"), self.get("target")});
                    Invocation{module.get("_ray"), "intersectPlane"}({module.get("_plane"), self.get("target")});
                }
            }
        }
    } else {
        if (self.get("object").get("isOrthographicCamera").toBoolean()) {
            const JSValue prevZoom = self.get("object").get("zoom");
            Reference{self.get("object"), "zoom"}.set(Invocation{nativeGlobalBinding("Math"), "max"}({self.get("minZoom"), Invocation{nativeGlobalBinding("Math"), "min"}({self.get("maxZoom"), Operands{self.get("object").get("zoom"), self.get("_scale")}.evaluate("/")})}));
            if (!prevZoom.strictEquals(self.get("object").get("zoom"))) {
                Invocation{self.get("object"), "updateProjectionMatrix"}();
                zoomChanged = JSValue(true);
            }
        }
    }
    Reference{self, "_scale"}.set(JSValue(1));
    Reference{self, "_performCursorZoom"}.set(JSValue(false));
    if ((((zoomChanged.toBoolean() || Operands{Invocation{self.get("_lastPosition"), "distanceToSquared"}({self.get("object").get("position")}), module.get("_EPS")}.evaluate(">").toBoolean()) || Operands{Operands{JSValue(8), Operands{JSValue(1), Invocation{self.get("_lastQuaternion"), "dot"}({self.get("object").get("quaternion")})}.evaluate("-")}.evaluate("*"), module.get("_EPS")}.evaluate(">").toBoolean()) || Operands{Invocation{self.get("_lastTargetPosition"), "distanceToSquared"}({self.get("target")}), module.get("_EPS")}.evaluate(">").toBoolean())) {
        Invocation{self, "dispatchEvent"}({module.get("_changeEvent")});
        Invocation{self.get("_lastPosition"), "copy"}({self.get("object").get("position")});
        Invocation{self.get("_lastQuaternion"), "copy"}({self.get("object").get("quaternion")});
        Invocation{self.get("_lastTargetPosition"), "copy"}({self.get("target")});
        return JSValue(true);
    }
    return JSValue(false);
}

JSValue orbit__getAutoRotationAngle(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue deltaTime = arg(args, 0);
    if (!deltaTime.strictEquals(JSValue(nullptr))) {
        return Operands{Operands{Operands{module.get("_twoPI"), JSValue(60)}.evaluate("/"), self.get("autoRotateSpeed")}.evaluate("*"), deltaTime}.evaluate("*");
    } else {
        return Operands{Operands{Operands{module.get("_twoPI"), JSValue(60)}.evaluate("/"), JSValue(60)}.evaluate("/"), self.get("autoRotateSpeed")}.evaluate("*");
    }
    return {};
}

JSValue orbit__getZoomScale(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue delta = arg(args, 0);
    const JSValue normalizedDelta = Invocation{nativeGlobalBinding("Math"), "abs"}({Operands{delta, JSValue(0.01)}.evaluate("*")});
    return Invocation{nativeGlobalBinding("Math"), "pow"}({JSValue(0.95), Operands{self.get("zoomSpeed"), normalizedDelta}.evaluate("*")});
}

JSValue orbit__rotateLeft(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue angle = arg(args, 0);
    Reference{self.get("_sphericalDelta"), "theta"}.read().update("-", angle);
    return {};
}

JSValue orbit__rotateUp(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue angle = arg(args, 0);
    Reference{self.get("_sphericalDelta"), "phi"}.read().update("-", angle);
    return {};
}

JSValue orbit__panLeft(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue distance = arg(args, 0);
    const JSValue objectMatrix = arg(args, 1);
    Invocation{module.get("_v"), "setFromMatrixColumn"}({objectMatrix, JSValue(0)});
    Invocation{module.get("_v"), "multiplyScalar"}({JSValue(-distance.toNumber())});
    Invocation{self.get("_panOffset"), "add"}({module.get("_v")});
    return {};
}

JSValue orbit__panUp(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue distance = arg(args, 0);
    const JSValue objectMatrix = arg(args, 1);
    if (self.get("screenSpacePanning").strictEquals(JSValue(true))) {
        Invocation{module.get("_v"), "setFromMatrixColumn"}({objectMatrix, JSValue(1)});
    } else {
        Invocation{module.get("_v"), "setFromMatrixColumn"}({objectMatrix, JSValue(0)});
        Invocation{module.get("_v"), "crossVectors"}({self.get("object").get("up"), module.get("_v")});
    }
    Invocation{module.get("_v"), "multiplyScalar"}({distance});
    Invocation{self.get("_panOffset"), "add"}({module.get("_v")});
    return {};
}

JSValue orbit__pan(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue deltaX = arg(args, 0);
    const JSValue deltaY = arg(args, 1);
    const JSValue element = self.get("domElement");
    if (self.get("object").get("isPerspectiveCamera").toBoolean()) {
        const JSValue position = self.get("object").get("position");
        Invocation{Invocation{module.get("_v"), "copy"}({position}), "sub"}({self.get("target")});
        JSValue targetDistance = Invocation{module.get("_v"), "length"}();
        targetDistance = Operands{targetDistance, Invocation{nativeGlobalBinding("Math"), "tan"}({Operands{Operands{Operands{self.get("object").get("fov"), JSValue(2)}.evaluate("/"), nativeGlobalBinding("Math").get("PI")}.evaluate("*"), JSValue(180)}.evaluate("/")})}.evaluate("*");
        Invocation{self, "_panLeft"}({Operands{Operands{Operands{JSValue(2), deltaX}.evaluate("*"), targetDistance}.evaluate("*"), element.get("clientHeight")}.evaluate("/"), self.get("object").get("matrix")});
        Invocation{self, "_panUp"}({Operands{Operands{Operands{JSValue(2), deltaY}.evaluate("*"), targetDistance}.evaluate("*"), element.get("clientHeight")}.evaluate("/"), self.get("object").get("matrix")});
    } else {
        if (self.get("object").get("isOrthographicCamera").toBoolean()) {
            Invocation{self, "_panLeft"}({Operands{Operands{Operands{deltaX, Operands{self.get("object").get("right"), self.get("object").get("left")}.evaluate("-")}.evaluate("*"), self.get("object").get("zoom")}.evaluate("/"), element.get("clientWidth")}.evaluate("/"), self.get("object").get("matrix")});
            Invocation{self, "_panUp"}({Operands{Operands{Operands{deltaY, Operands{self.get("object").get("top"), self.get("object").get("bottom")}.evaluate("-")}.evaluate("*"), self.get("object").get("zoom")}.evaluate("/"), element.get("clientHeight")}.evaluate("/"), self.get("object").get("matrix")});
        } else {
            Invocation{consoleObject(), "warn"}({JSValue("WARNING: OrbitControls.js encountered an unknown camera type - pan disabled.")});
            Reference{self, "enablePan"}.set(JSValue(false));
        }
    }
    return {};
}

JSValue orbit__dollyOut(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue dollyScale = arg(args, 0);
    if ((self.get("object").get("isPerspectiveCamera").toBoolean() || self.get("object").get("isOrthographicCamera").toBoolean())) {
        Reference{self, "_scale"}.read().update("/", dollyScale);
    } else {
        Invocation{consoleObject(), "warn"}({JSValue("WARNING: OrbitControls.js encountered an unknown camera type - dolly/zoom disabled.")});
        Reference{self, "enableZoom"}.set(JSValue(false));
    }
    return {};
}

JSValue orbit__dollyIn(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue dollyScale = arg(args, 0);
    if ((self.get("object").get("isPerspectiveCamera").toBoolean() || self.get("object").get("isOrthographicCamera").toBoolean())) {
        Reference{self, "_scale"}.read().update("*", dollyScale);
    } else {
        Invocation{consoleObject(), "warn"}({JSValue("WARNING: OrbitControls.js encountered an unknown camera type - dolly/zoom disabled.")});
        Reference{self, "enableZoom"}.set(JSValue(false));
    }
    return {};
}

JSValue orbit__updateZoomParameters(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    JSValue x = arg(args, 0);
    JSValue y = arg(args, 1);
    if (!(self.get("zoomToCursor").toBoolean())) {
        return {};
    }
    Reference{self, "_performCursorZoom"}.set(JSValue(true));
    const JSValue rect = Invocation{self.get("domElement"), "getBoundingClientRect"}();
    const JSValue dx = Operands{x, rect.get("left")}.evaluate("-");
    const JSValue dy = Operands{y, rect.get("top")}.evaluate("-");
    const JSValue w = rect.get("width");
    const JSValue h = rect.get("height");
    Reference{self.get("_mouse"), "x"}.set(Operands{Operands{Operands{dx, w}.evaluate("/"), JSValue(2)}.evaluate("*"), JSValue(1)}.evaluate("-"));
    Reference{self.get("_mouse"), "y"}.set(Operands{Operands{JSValue(-Operands{dy, h}.evaluate("/").toNumber()), JSValue(2)}.evaluate("*"), JSValue(1)}.evaluate("+"));
    Invocation{Invocation{Invocation{Invocation{self.get("_dollyDirection"), "set"}({self.get("_mouse").get("x"), self.get("_mouse").get("y"), JSValue(1)}), "unproject"}({self.get("object")}), "sub"}({self.get("object").get("position")}), "normalize"}();
    return {};
}

JSValue orbit__clampDistance(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue dist = arg(args, 0);
    return Invocation{nativeGlobalBinding("Math"), "max"}({self.get("minDistance"), Invocation{nativeGlobalBinding("Math"), "min"}({self.get("maxDistance"), dist})});
}

JSValue orbit__handleMouseDownRotate(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_rotateStart"), "set"}({event.get("clientX"), event.get("clientY")});
    return {};
}

JSValue orbit__handleMouseDownDolly(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self, "_updateZoomParameters"}({event.get("clientX"), event.get("clientY")});
    Invocation{self.get("_dollyStart"), "set"}({event.get("clientX"), event.get("clientY")});
    return {};
}

JSValue orbit__handleMouseDownPan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_panStart"), "set"}({event.get("clientX"), event.get("clientY")});
    return {};
}

JSValue orbit__handleMouseMoveRotate(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_rotateEnd"), "set"}({event.get("clientX"), event.get("clientY")});
    Invocation{Invocation{self.get("_rotateDelta"), "subVectors"}({self.get("_rotateEnd"), self.get("_rotateStart")}), "multiplyScalar"}({self.get("rotateSpeed")});
    const JSValue element = self.get("domElement");
    Invocation{self, "_rotateLeft"}({Operands{Operands{module.get("_twoPI"), self.get("_rotateDelta").get("x")}.evaluate("*"), element.get("clientHeight")}.evaluate("/")});
    Invocation{self, "_rotateUp"}({Operands{Operands{module.get("_twoPI"), self.get("_rotateDelta").get("y")}.evaluate("*"), element.get("clientHeight")}.evaluate("/")});
    Invocation{self.get("_rotateStart"), "copy"}({self.get("_rotateEnd")});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit__handleMouseMoveDolly(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_dollyEnd"), "set"}({event.get("clientX"), event.get("clientY")});
    Invocation{self.get("_dollyDelta"), "subVectors"}({self.get("_dollyEnd"), self.get("_dollyStart")});
    if (Operands{self.get("_dollyDelta").get("y"), JSValue(0)}.evaluate(">").toBoolean()) {
        Invocation{self, "_dollyOut"}({Invocation{self, "_getZoomScale"}({self.get("_dollyDelta").get("y")})});
    } else {
        if (Operands{self.get("_dollyDelta").get("y"), JSValue(0)}.evaluate("<").toBoolean()) {
            Invocation{self, "_dollyIn"}({Invocation{self, "_getZoomScale"}({self.get("_dollyDelta").get("y")})});
        }
    }
    Invocation{self.get("_dollyStart"), "copy"}({self.get("_dollyEnd")});
    if (self.get("zoomToCursor").toBoolean()) {
        Reference{self, "_performCursorZoom"}.set(JSValue(true));
        Invocation{Invocation{Invocation{Invocation{self.get("_dollyDirection"), "set"}({self.get("_mouse").get("x"), self.get("_mouse").get("y"), JSValue(1)}), "unproject"}({self.get("object")}), "sub"}({self.get("object").get("position")}), "normalize"}();
    }
    Invocation{self, "update"}();
    return {};
}

JSValue orbit__handleMouseMovePan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_panEnd"), "set"}({event.get("clientX"), event.get("clientY")});
    Invocation{Invocation{self.get("_panDelta"), "subVectors"}({self.get("_panEnd"), self.get("_panStart")}), "multiplyScalar"}({self.get("panSpeed")});
    Invocation{self, "_pan"}({self.get("_panDelta").get("x"), self.get("_panDelta").get("y")});
    Invocation{self.get("_panStart"), "copy"}({self.get("_panEnd")});
    Invocation{self, "update"}();
    return {};
}

JSValue orbit__handleMouseWheel(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self, "_updateZoomParameters"}({event.get("clientX"), event.get("clientY")});
    if (Operands{event.get("deltaY"), JSValue(0)}.evaluate("<").toBoolean()) {
        Invocation{self, "_dollyIn"}({Invocation{self, "_getZoomScale"}({event.get("deltaY")})});
    } else {
        if (Operands{event.get("deltaY"), JSValue(0)}.evaluate(">").toBoolean()) {
            Invocation{self, "_dollyOut"}({Invocation{self, "_getZoomScale"}({event.get("deltaY")})});
        }
    }
    Invocation{self, "update"}();
    return {};
}

JSValue orbit__handleKeyDown(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    JSValue needsUpdate = JSValue(false);
    {
        const JSValue discriminant1 = event.get("code");
        int branch1 = -1;
        if (discriminant1.strictEquals(self.get("keys").get("UP"))) branch1 = 0;
        else if (discriminant1.strictEquals(self.get("keys").get("BOTTOM"))) branch1 = 1;
        else if (discriminant1.strictEquals(self.get("keys").get("LEFT"))) branch1 = 2;
        else if (discriminant1.strictEquals(self.get("keys").get("RIGHT"))) branch1 = 3;
        switch (branch1) {
        case 0: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enableRotate").toBoolean()) {
                    Invocation{self, "_rotateUp"}({Operands{Operands{module.get("_twoPI"), self.get("keyRotateSpeed")}.evaluate("*"), self.get("domElement").get("clientHeight")}.evaluate("/")});
                }
            } else {
                if (self.get("enablePan").toBoolean()) {
                    Invocation{self, "_pan"}({JSValue(0), self.get("keyPanSpeed")});
                }
            }
            needsUpdate = JSValue(true);
            break;
        }
        case 1: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enableRotate").toBoolean()) {
                    Invocation{self, "_rotateUp"}({Operands{Operands{JSValue(-module.get("_twoPI").toNumber()), self.get("keyRotateSpeed")}.evaluate("*"), self.get("domElement").get("clientHeight")}.evaluate("/")});
                }
            } else {
                if (self.get("enablePan").toBoolean()) {
                    Invocation{self, "_pan"}({JSValue(0), JSValue(-self.get("keyPanSpeed").toNumber())});
                }
            }
            needsUpdate = JSValue(true);
            break;
        }
        case 2: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enableRotate").toBoolean()) {
                    Invocation{self, "_rotateLeft"}({Operands{Operands{module.get("_twoPI"), self.get("keyRotateSpeed")}.evaluate("*"), self.get("domElement").get("clientHeight")}.evaluate("/")});
                }
            } else {
                if (self.get("enablePan").toBoolean()) {
                    Invocation{self, "_pan"}({self.get("keyPanSpeed"), JSValue(0)});
                }
            }
            needsUpdate = JSValue(true);
            break;
        }
        case 3: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enableRotate").toBoolean()) {
                    Invocation{self, "_rotateLeft"}({Operands{Operands{JSValue(-module.get("_twoPI").toNumber()), self.get("keyRotateSpeed")}.evaluate("*"), self.get("domElement").get("clientHeight")}.evaluate("/")});
                }
            } else {
                if (self.get("enablePan").toBoolean()) {
                    Invocation{self, "_pan"}({JSValue(-self.get("keyPanSpeed").toNumber()), JSValue(0)});
                }
            }
            needsUpdate = JSValue(true);
            break;
        }
        }
    }
    if (needsUpdate.toBoolean()) {
        Invocation{event, "preventDefault"}();
        Invocation{self, "update"}();
    }
    return {};
}

JSValue orbit__handleTouchStartRotate(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("_pointers").get("length").strictEquals(JSValue(1))) {
        Invocation{self.get("_rotateStart"), "set"}({event.get("pageX"), event.get("pageY")});
    } else {
        const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
        const JSValue x = Operands{JSValue(0.5), Operands{event.get("pageX"), position.get("x")}.evaluate("+")}.evaluate("*");
        const JSValue y = Operands{JSValue(0.5), Operands{event.get("pageY"), position.get("y")}.evaluate("+")}.evaluate("*");
        Invocation{self.get("_rotateStart"), "set"}({x, y});
    }
    return {};
}

JSValue orbit__handleTouchStartPan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("_pointers").get("length").strictEquals(JSValue(1))) {
        Invocation{self.get("_panStart"), "set"}({event.get("pageX"), event.get("pageY")});
    } else {
        const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
        const JSValue x = Operands{JSValue(0.5), Operands{event.get("pageX"), position.get("x")}.evaluate("+")}.evaluate("*");
        const JSValue y = Operands{JSValue(0.5), Operands{event.get("pageY"), position.get("y")}.evaluate("+")}.evaluate("*");
        Invocation{self.get("_panStart"), "set"}({x, y});
    }
    return {};
}

JSValue orbit__handleTouchStartDolly(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
    const JSValue dx = Operands{event.get("pageX"), position.get("x")}.evaluate("-");
    const JSValue dy = Operands{event.get("pageY"), position.get("y")}.evaluate("-");
    const JSValue distance = Invocation{nativeGlobalBinding("Math"), "sqrt"}({Operands{Operands{dx, dx}.evaluate("*"), Operands{dy, dy}.evaluate("*")}.evaluate("+")});
    Invocation{self.get("_dollyStart"), "set"}({JSValue(0), distance});
    return {};
}

JSValue orbit__handleTouchStartDollyPan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enableZoom").toBoolean()) {
        Invocation{self, "_handleTouchStartDolly"}({event});
    }
    if (self.get("enablePan").toBoolean()) {
        Invocation{self, "_handleTouchStartPan"}({event});
    }
    return {};
}

JSValue orbit__handleTouchStartDollyRotate(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enableZoom").toBoolean()) {
        Invocation{self, "_handleTouchStartDolly"}({event});
    }
    if (self.get("enableRotate").toBoolean()) {
        Invocation{self, "_handleTouchStartRotate"}({event});
    }
    return {};
}

JSValue orbit__handleTouchMoveRotate(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (Operands{self.get("_pointers").get("length"), JSValue(1)}.equal()) {
        Invocation{self.get("_rotateEnd"), "set"}({event.get("pageX"), event.get("pageY")});
    } else {
        const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
        const JSValue x = Operands{JSValue(0.5), Operands{event.get("pageX"), position.get("x")}.evaluate("+")}.evaluate("*");
        const JSValue y = Operands{JSValue(0.5), Operands{event.get("pageY"), position.get("y")}.evaluate("+")}.evaluate("*");
        Invocation{self.get("_rotateEnd"), "set"}({x, y});
    }
    Invocation{Invocation{self.get("_rotateDelta"), "subVectors"}({self.get("_rotateEnd"), self.get("_rotateStart")}), "multiplyScalar"}({self.get("rotateSpeed")});
    const JSValue element = self.get("domElement");
    Invocation{self, "_rotateLeft"}({Operands{Operands{module.get("_twoPI"), self.get("_rotateDelta").get("x")}.evaluate("*"), element.get("clientHeight")}.evaluate("/")});
    Invocation{self, "_rotateUp"}({Operands{Operands{module.get("_twoPI"), self.get("_rotateDelta").get("y")}.evaluate("*"), element.get("clientHeight")}.evaluate("/")});
    Invocation{self.get("_rotateStart"), "copy"}({self.get("_rotateEnd")});
    return {};
}

JSValue orbit__handleTouchMovePan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("_pointers").get("length").strictEquals(JSValue(1))) {
        Invocation{self.get("_panEnd"), "set"}({event.get("pageX"), event.get("pageY")});
    } else {
        const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
        const JSValue x = Operands{JSValue(0.5), Operands{event.get("pageX"), position.get("x")}.evaluate("+")}.evaluate("*");
        const JSValue y = Operands{JSValue(0.5), Operands{event.get("pageY"), position.get("y")}.evaluate("+")}.evaluate("*");
        Invocation{self.get("_panEnd"), "set"}({x, y});
    }
    Invocation{Invocation{self.get("_panDelta"), "subVectors"}({self.get("_panEnd"), self.get("_panStart")}), "multiplyScalar"}({self.get("panSpeed")});
    Invocation{self, "_pan"}({self.get("_panDelta").get("x"), self.get("_panDelta").get("y")});
    Invocation{self.get("_panStart"), "copy"}({self.get("_panEnd")});
    return {};
}

JSValue orbit__handleTouchMoveDolly(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    const JSValue position = Invocation{self, "_getSecondPointerPosition"}({event});
    const JSValue dx = Operands{event.get("pageX"), position.get("x")}.evaluate("-");
    const JSValue dy = Operands{event.get("pageY"), position.get("y")}.evaluate("-");
    const JSValue distance = Invocation{nativeGlobalBinding("Math"), "sqrt"}({Operands{Operands{dx, dx}.evaluate("*"), Operands{dy, dy}.evaluate("*")}.evaluate("+")});
    Invocation{self.get("_dollyEnd"), "set"}({JSValue(0), distance});
    Invocation{self.get("_dollyDelta"), "set"}({JSValue(0), Invocation{nativeGlobalBinding("Math"), "pow"}({Operands{self.get("_dollyEnd").get("y"), self.get("_dollyStart").get("y")}.evaluate("/"), self.get("zoomSpeed")})});
    Invocation{self, "_dollyOut"}({self.get("_dollyDelta").get("y")});
    Invocation{self.get("_dollyStart"), "copy"}({self.get("_dollyEnd")});
    const JSValue centerX = Operands{Operands{event.get("pageX"), position.get("x")}.evaluate("+"), JSValue(0.5)}.evaluate("*");
    const JSValue centerY = Operands{Operands{event.get("pageY"), position.get("y")}.evaluate("+"), JSValue(0.5)}.evaluate("*");
    Invocation{self, "_updateZoomParameters"}({centerX, centerY});
    return {};
}

JSValue orbit__handleTouchMoveDollyPan(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enableZoom").toBoolean()) {
        Invocation{self, "_handleTouchMoveDolly"}({event});
    }
    if (self.get("enablePan").toBoolean()) {
        Invocation{self, "_handleTouchMovePan"}({event});
    }
    return {};
}

JSValue orbit__handleTouchMoveDollyRotate(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enableZoom").toBoolean()) {
        Invocation{self, "_handleTouchMoveDolly"}({event});
    }
    if (self.get("enableRotate").toBoolean()) {
        Invocation{self, "_handleTouchMoveRotate"}({event});
    }
    return {};
}

JSValue orbit__addPointer(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self.get("_pointers"), "push"}({event.get("pointerId")});
    return {};
}

JSValue orbit__removePointer(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Reference{self.get("_pointerPositions"), event.get("pointerId")}.remove();
    for (JSValue i = JSValue(0); Operands{i, self.get("_pointers").get("length")}.evaluate("<").toBoolean(); i = i.toNumber() + 1.0) {
        if (Operands{self.get("_pointers").get(i), event.get("pointerId")}.equal()) {
            Invocation{self.get("_pointers"), "splice"}({i, JSValue(1)});
            return {};
        }
    }
    return {};
}

JSValue orbit__isTrackingPointer(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    for (JSValue i = JSValue(0); Operands{i, self.get("_pointers").get("length")}.evaluate("<").toBoolean(); i = i.toNumber() + 1.0) {
        if (Operands{self.get("_pointers").get(i), event.get("pointerId")}.equal()) {
            return JSValue(true);
        }
    }
    return JSValue(false);
}

JSValue orbit__trackPointer(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    JSValue position = self.get("_pointerPositions").get(event.get("pointerId"));
    if (position.strictEquals(JSValue{})) {
        position = module.get("Vector2").construct({});
        Reference{self.get("_pointerPositions"), event.get("pointerId")}.set(position);
    }
    Invocation{position, "set"}({event.get("pageX"), event.get("pageY")});
    return {};
}

JSValue orbit__getSecondPointerPosition(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    const JSValue pointerId = (event.get("pointerId").strictEquals(self.get("_pointers").get(JSValue(0))) ? self.get("_pointers").get(JSValue(1)) : self.get("_pointers").get(JSValue(0)));
    return self.get("_pointerPositions").get(pointerId);
}

JSValue orbit__customWheelEvent(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    const JSValue mode = event.get("deltaMode");
    const JSValue newEvent = makeObject({{"clientX", event.get("clientX")}, {"clientY", event.get("clientY")}, {"deltaY", event.get("deltaY")}});
    {
        const JSValue discriminant2 = mode;
        int branch2 = -1;
        if (discriminant2.strictEquals(JSValue(1))) branch2 = 0;
        else if (discriminant2.strictEquals(JSValue(2))) branch2 = 1;
        switch (branch2) {
        case 0: {
            Reference{newEvent, "deltaY"}.read().update("*", JSValue(16));
            break;
        }
        case 1: {
            Reference{newEvent, "deltaY"}.read().update("*", JSValue(100));
            break;
        }
        }
    }
    if ((event.get("ctrlKey").toBoolean() && !(self.get("_controlActive").toBoolean()))) {
        Reference{newEvent, "deltaY"}.read().update("*", JSValue(10));
    }
    return newEvent;
}

JSValue orbit_onPointerDown(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enabled").strictEquals(JSValue(false))) {
        return {};
    }
    if (self.get("_pointers").get("length").strictEquals(JSValue(0))) {
        Invocation{self.get("domElement"), "setPointerCapture"}({event.get("pointerId")});
        Invocation{self.get("domElement").get("ownerDocument"), "addEventListener"}({JSValue("pointermove"), self.get("_onPointerMove")});
        Invocation{self.get("domElement").get("ownerDocument"), "addEventListener"}({JSValue("pointerup"), self.get("_onPointerUp")});
    }
    if (Invocation{self, "_isTrackingPointer"}({event}).toBoolean()) {
        return {};
    }
    Invocation{self, "_addPointer"}({event});
    if (event.get("pointerType").strictEquals(JSValue("touch"))) {
        Invocation{self, "_onTouchStart"}({event});
    } else {
        Invocation{self, "_onMouseDown"}({event});
    }
    if (self.get("_cursorStyle").strictEquals(JSValue("grab"))) {
        Reference{self.get("domElement").get("style"), "cursor"}.set(JSValue("grabbing"));
    }
    return {};
}

JSValue orbit_onPointerMove(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enabled").strictEquals(JSValue(false))) {
        return {};
    }
    if (event.get("pointerType").strictEquals(JSValue("touch"))) {
        Invocation{self, "_onTouchMove"}({event});
    } else {
        Invocation{self, "_onMouseMove"}({event});
    }
    return {};
}

JSValue orbit_onPointerUp(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self, "_removePointer"}({event});
    {
        const JSValue discriminant3 = self.get("_pointers").get("length");
        int branch3 = -1;
        if (discriminant3.strictEquals(JSValue(0))) branch3 = 0;
        else if (discriminant3.strictEquals(JSValue(1))) branch3 = 1;
        switch (branch3) {
        case 0: {
            Invocation{self.get("domElement"), "releasePointerCapture"}({event.get("pointerId")});
            Invocation{self.get("domElement").get("ownerDocument"), "removeEventListener"}({JSValue("pointermove"), self.get("_onPointerMove")});
            Invocation{self.get("domElement").get("ownerDocument"), "removeEventListener"}({JSValue("pointerup"), self.get("_onPointerUp")});
            Invocation{self, "dispatchEvent"}({module.get("_endEvent")});
            Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
            if (self.get("_cursorStyle").strictEquals(JSValue("grab"))) {
                Reference{self.get("domElement").get("style"), "cursor"}.set(JSValue("grab"));
            }
            break;
        }
        case 1: {
            const JSValue pointerId = self.get("_pointers").get(JSValue(0));
            const JSValue position = self.get("_pointerPositions").get(pointerId);
            Invocation{self, "_onTouchStart"}({makeObject({{"pointerId", pointerId}, {"pageX", position.get("x")}, {"pageY", position.get("y")}})});
            break;
        }
        }
    }
    return {};
}

JSValue orbit_onMouseDown(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    JSValue mouseAction;
    {
        const JSValue discriminant4 = event.get("button");
        int branch4 = -1;
        if (discriminant4.strictEquals(JSValue(0))) branch4 = 0;
        else if (discriminant4.strictEquals(JSValue(1))) branch4 = 1;
        else if (discriminant4.strictEquals(JSValue(2))) branch4 = 2;
        else branch4 = 3;
        switch (branch4) {
        case 0: {
            mouseAction = self.get("mouseButtons").get("LEFT");
            break;
        }
        case 1: {
            mouseAction = self.get("mouseButtons").get("MIDDLE");
            break;
        }
        case 2: {
            mouseAction = self.get("mouseButtons").get("RIGHT");
            break;
        }
        case 3: {
            mouseAction = JSValue(-JSValue(1).toNumber());
        }
        }
    }
    {
        const JSValue discriminant5 = mouseAction;
        int branch5 = -1;
        if (discriminant5.strictEquals(module.get("MOUSE").get("DOLLY"))) branch5 = 0;
        else if (discriminant5.strictEquals(module.get("MOUSE").get("ROTATE"))) branch5 = 1;
        else if (discriminant5.strictEquals(module.get("MOUSE").get("PAN"))) branch5 = 2;
        else branch5 = 3;
        switch (branch5) {
        case 0: {
            if (self.get("enableZoom").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleMouseDownDolly"}({event});
            Reference{self, "state"}.set(module.get("_STATE").get("DOLLY"));
            break;
        }
        case 1: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enablePan").strictEquals(JSValue(false))) {
                    return {};
                }
                Invocation{self, "_handleMouseDownPan"}({event});
                Reference{self, "state"}.set(module.get("_STATE").get("PAN"));
            } else {
                if (self.get("enableRotate").strictEquals(JSValue(false))) {
                    return {};
                }
                Invocation{self, "_handleMouseDownRotate"}({event});
                Reference{self, "state"}.set(module.get("_STATE").get("ROTATE"));
            }
            break;
        }
        case 2: {
            if (((event.get("ctrlKey").toBoolean() || event.get("metaKey").toBoolean()) || event.get("shiftKey").toBoolean())) {
                if (self.get("enableRotate").strictEquals(JSValue(false))) {
                    return {};
                }
                Invocation{self, "_handleMouseDownRotate"}({event});
                Reference{self, "state"}.set(module.get("_STATE").get("ROTATE"));
            } else {
                if (self.get("enablePan").strictEquals(JSValue(false))) {
                    return {};
                }
                Invocation{self, "_handleMouseDownPan"}({event});
                Reference{self, "state"}.set(module.get("_STATE").get("PAN"));
            }
            break;
        }
        case 3: {
            Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
        }
        }
    }
    if (!self.get("state").strictEquals(module.get("_STATE").get("NONE"))) {
        Invocation{self, "dispatchEvent"}({module.get("_startEvent")});
    }
    return {};
}

JSValue orbit_onMouseMove(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    {
        const JSValue discriminant6 = self.get("state");
        int branch6 = -1;
        if (discriminant6.strictEquals(module.get("_STATE").get("ROTATE"))) branch6 = 0;
        else if (discriminant6.strictEquals(module.get("_STATE").get("DOLLY"))) branch6 = 1;
        else if (discriminant6.strictEquals(module.get("_STATE").get("PAN"))) branch6 = 2;
        switch (branch6) {
        case 0: {
            if (self.get("enableRotate").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleMouseMoveRotate"}({event});
            break;
        }
        case 1: {
            if (self.get("enableZoom").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleMouseMoveDolly"}({event});
            break;
        }
        case 2: {
            if (self.get("enablePan").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleMouseMovePan"}({event});
            break;
        }
        }
    }
    return {};
}

JSValue orbit_onMouseWheel(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (((self.get("enabled").strictEquals(JSValue(false)) || self.get("enableZoom").strictEquals(JSValue(false))) || !self.get("state").strictEquals(module.get("_STATE").get("NONE")))) {
        return {};
    }
    Invocation{event, "preventDefault"}();
    Invocation{self, "dispatchEvent"}({module.get("_startEvent")});
    Invocation{self, "_handleMouseWheel"}({Invocation{self, "_customWheelEvent"}({event})});
    Invocation{self, "dispatchEvent"}({module.get("_endEvent")});
    return {};
}

JSValue orbit_onKeyDown(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enabled").strictEquals(JSValue(false))) {
        return {};
    }
    Invocation{self, "_handleKeyDown"}({event});
    return {};
}

JSValue orbit_onTouchStart(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self, "_trackPointer"}({event});
    {
        const JSValue discriminant7 = self.get("_pointers").get("length");
        int branch7 = -1;
        if (discriminant7.strictEquals(JSValue(1))) branch7 = 0;
        else if (discriminant7.strictEquals(JSValue(2))) branch7 = 1;
        else branch7 = 2;
        switch (branch7) {
        case 0: {
            {
                const JSValue discriminant8 = self.get("touches").get("ONE");
                int branch8 = -1;
                if (discriminant8.strictEquals(module.get("TOUCH").get("ROTATE"))) branch8 = 0;
                else if (discriminant8.strictEquals(module.get("TOUCH").get("PAN"))) branch8 = 1;
                else branch8 = 2;
                switch (branch8) {
                case 0: {
                    if (self.get("enableRotate").strictEquals(JSValue(false))) {
                        Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
                        break;
                    }
                    Invocation{self, "_handleTouchStartRotate"}({event});
                    Reference{self, "state"}.set(module.get("_STATE").get("TOUCH_ROTATE"));
                    break;
                }
                case 1: {
                    if (self.get("enablePan").strictEquals(JSValue(false))) {
                        Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
                        break;
                    }
                    Invocation{self, "_handleTouchStartPan"}({event});
                    Reference{self, "state"}.set(module.get("_STATE").get("TOUCH_PAN"));
                    break;
                }
                case 2: {
                    Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
                }
                }
            }
            break;
        }
        case 1: {
            {
                const JSValue discriminant9 = self.get("touches").get("TWO");
                int branch9 = -1;
                if (discriminant9.strictEquals(module.get("TOUCH").get("DOLLY_PAN"))) branch9 = 0;
                else if (discriminant9.strictEquals(module.get("TOUCH").get("DOLLY_ROTATE"))) branch9 = 1;
                else branch9 = 2;
                switch (branch9) {
                case 0: {
                    if ((self.get("enableZoom").strictEquals(JSValue(false)) && self.get("enablePan").strictEquals(JSValue(false)))) {
                        return {};
                    }
                    Invocation{self, "_handleTouchStartDollyPan"}({event});
                    Reference{self, "state"}.set(module.get("_STATE").get("TOUCH_DOLLY_PAN"));
                    break;
                }
                case 1: {
                    if ((self.get("enableZoom").strictEquals(JSValue(false)) && self.get("enableRotate").strictEquals(JSValue(false)))) {
                        return {};
                    }
                    Invocation{self, "_handleTouchStartDollyRotate"}({event});
                    Reference{self, "state"}.set(module.get("_STATE").get("TOUCH_DOLLY_ROTATE"));
                    break;
                }
                case 2: {
                    Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
                }
                }
            }
            break;
        }
        case 2: {
            Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
        }
        }
    }
    if (!self.get("state").strictEquals(module.get("_STATE").get("NONE"))) {
        Invocation{self, "dispatchEvent"}({module.get("_startEvent")});
    }
    return {};
}

JSValue orbit_onTouchMove(const JSValue& receiver, const Args& args, const Args& captures) {
    const JSValue& module = captures[0];
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    Invocation{self, "_trackPointer"}({event});
    {
        const JSValue discriminant10 = self.get("state");
        int branch10 = -1;
        if (discriminant10.strictEquals(module.get("_STATE").get("TOUCH_ROTATE"))) branch10 = 0;
        else if (discriminant10.strictEquals(module.get("_STATE").get("TOUCH_PAN"))) branch10 = 1;
        else if (discriminant10.strictEquals(module.get("_STATE").get("TOUCH_DOLLY_PAN"))) branch10 = 2;
        else if (discriminant10.strictEquals(module.get("_STATE").get("TOUCH_DOLLY_ROTATE"))) branch10 = 3;
        else branch10 = 4;
        switch (branch10) {
        case 0: {
            if (self.get("enableRotate").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleTouchMoveRotate"}({event});
            Invocation{self, "update"}();
            break;
        }
        case 1: {
            if (self.get("enablePan").strictEquals(JSValue(false))) {
                return {};
            }
            Invocation{self, "_handleTouchMovePan"}({event});
            Invocation{self, "update"}();
            break;
        }
        case 2: {
            if ((self.get("enableZoom").strictEquals(JSValue(false)) && self.get("enablePan").strictEquals(JSValue(false)))) {
                return {};
            }
            Invocation{self, "_handleTouchMoveDollyPan"}({event});
            Invocation{self, "update"}();
            break;
        }
        case 3: {
            if ((self.get("enableZoom").strictEquals(JSValue(false)) && self.get("enableRotate").strictEquals(JSValue(false)))) {
                return {};
            }
            Invocation{self, "_handleTouchMoveDollyRotate"}({event});
            Invocation{self, "update"}();
            break;
        }
        case 4: {
            Reference{self, "state"}.set(module.get("_STATE").get("NONE"));
        }
        }
    }
    return {};
}

JSValue orbit_onContextMenu(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (self.get("enabled").strictEquals(JSValue(false))) {
        return {};
    }
    Invocation{event, "preventDefault"}();
    return {};
}

JSValue orbit_interceptControlDown(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (event.get("key").strictEquals(JSValue("Control"))) {
        Reference{self, "_controlActive"}.set(JSValue(true));
        const JSValue document = Invocation{self.get("domElement"), "getRootNode"}();
        Invocation{document, "addEventListener"}({JSValue("keyup"), self.get("_interceptControlUp"), makeObject({{"passive", JSValue(true)}, {"capture", JSValue(true)}})});
    }
    return {};
}

JSValue orbit_interceptControlUp(const JSValue& receiver, const Args& args, const Args&) {
    JSValue self = receiver;
    const JSValue event = arg(args, 0);
    if (event.get("key").strictEquals(JSValue("Control"))) {
        Reference{self, "_controlActive"}.set(JSValue(false));
        const JSValue document = Invocation{self.get("domElement"), "getRootNode"}();
        Invocation{document, "removeEventListener"}({JSValue("keyup"), self.get("_interceptControlUp"), makeObject({{"passive", JSValue(true)}, {"capture", JSValue(true)}})});
    }
    return {};
}


JSWeakValue& orbitBindings() {
    static thread_local JSWeakValue bindings;
    return bindings;
}
}

JSValue nativeOrbitControlsModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "OrbitControls");
    auto module = JSValue::object(nullptr);
    own(module, "Controls", nativeControlsConstructor());
    own(module, "MOUSE", nativeConstantsBinding("MOUSE"));
    own(module, "Quaternion", nativeQuaternionConstructor());
    own(module, "Spherical", makeSphericalConstructor());
    own(module, "TOUCH", nativeConstantsBinding("TOUCH"));
    own(module, "Vector2", nativeVector2Constructor());
    own(module, "Vector3", nativeVector3Constructor());
    own(module, "Plane", nativePlaneConstructor());
    own(module, "Ray", nativeRayConstructor());
    own(module, "MathUtils", nativeMathUtilsBinding("MathUtils"));
    auto constructor = JSValue::builtinConstructor(orbit_constructor, {module}, "OrbitControls", 1);
    constructor.setPrototype(module.get("Controls"));
    constructor.get("prototype").setPrototype(module.get("Controls").get("prototype"));
    constructor.setFunctionSourceText(orbitSource);
    own(module, "OrbitControls", constructor);
    helper(module, "onPointerDown", orbit_onPointerDown, 1, orbit_onPointerDownSource);
    helper(module, "onPointerMove", orbit_onPointerMove, 1, orbit_onPointerMoveSource);
    helper(module, "onPointerUp", orbit_onPointerUp, 1, orbit_onPointerUpSource);
    helper(module, "onMouseDown", orbit_onMouseDown, 1, orbit_onMouseDownSource);
    helper(module, "onMouseMove", orbit_onMouseMove, 1, orbit_onMouseMoveSource);
    helper(module, "onMouseWheel", orbit_onMouseWheel, 1, orbit_onMouseWheelSource);
    helper(module, "onKeyDown", orbit_onKeyDown, 1, orbit_onKeyDownSource);
    helper(module, "onTouchStart", orbit_onTouchStart, 1, orbit_onTouchStartSource);
    helper(module, "onTouchMove", orbit_onTouchMove, 1, orbit_onTouchMoveSource);
    helper(module, "onContextMenu", orbit_onContextMenu, 1, orbit_onContextMenuSource);
    helper(module, "interceptControlDown", orbit_interceptControlDown, 1, orbit_interceptControlDownSource);
    helper(module, "interceptControlUp", orbit_interceptControlUp, 1, orbit_interceptControlUpSource);
    own(module, "_changeEvent", makeObject({{"type", JSValue("change")}}));
    own(module, "_startEvent", makeObject({{"type", JSValue("start")}}));
    own(module, "_endEvent", makeObject({{"type", JSValue("end")}}));
    own(module, "_ray", module.get("Ray").construct({}));
    own(module, "_plane", module.get("Plane").construct({}));
    own(module, "_TILT_LIMIT", Invocation{nativeGlobalBinding("Math"), "cos"}({Operands{JSValue(70), module.get("MathUtils").get("DEG2RAD")}.evaluate("*")}));
    own(module, "_v", module.get("Vector3").construct({}));
    own(module, "_twoPI", Operands{JSValue(2), nativeGlobalBinding("Math").get("PI")}.evaluate("*"));
    own(module, "_STATE", makeObject({{"NONE", JSValue(-JSValue(1).toNumber())}, {"ROTATE", JSValue(0)}, {"DOLLY", JSValue(1)}, {"PAN", JSValue(2)}, {"TOUCH_ROTATE", JSValue(3)}, {"TOUCH_PAN", JSValue(4)}, {"TOUCH_DOLLY_PAN", JSValue(5)}, {"TOUCH_DOLLY_ROTATE", JSValue(6)}}));
    own(module, "_EPS", JSValue(0.000001));
    auto prototype = constructor.get("prototype");
    accessor(prototype, "cursorStyle", orbit_set_cursorStyle, true, {}, sourceSlice(orbitSource, 9409, 203));
    accessor(prototype, "cursorStyle", orbit_get_cursorStyle, false, {}, sourceSlice(orbitSource, 9617, 56));
    method(prototype, "connect", orbit_connect, 1, {module}, sourceSlice(orbitSource, 9678, 639));
    method(prototype, "disconnect", orbit_disconnect, 0, {module}, sourceSlice(orbitSource, 10322, 1053));
    method(prototype, "dispose", orbit_dispose, 0, {}, sourceSlice(orbitSource, 11380, 41));
    method(prototype, "getPolarAngle", orbit_getPolarAngle, 0, {}, sourceSlice(orbitSource, 11560, 56));
    method(prototype, "getAzimuthalAngle", orbit_getAzimuthalAngle, 0, {}, sourceSlice(orbitSource, 11759, 62));
    method(prototype, "getDistance", orbit_getDistance, 0, {}, sourceSlice(orbitSource, 11966, 81));
    method(prototype, "listenToKeyEvents", orbit_listenToKeyEvents, 1, {}, sourceSlice(orbitSource, 12243, 146));
    method(prototype, "stopListenToKeyEvents", orbit_stopListenToKeyEvents, 0, {}, sourceSlice(orbitSource, 12489, 208));
    method(prototype, "saveState", orbit_saveState, 0, {}, sourceSlice(orbitSource, 12803, 140));
    method(prototype, "reset", orbit_reset, 0, {module}, sourceSlice(orbitSource, 13082, 269));
    method(prototype, "pan", orbit_pan, 2, {}, sourceSlice(orbitSource, 13543, 81));
    method(prototype, "dollyIn", orbit_dollyIn, 1, {}, sourceSlice(orbitSource, 13769, 81));
    method(prototype, "dollyOut", orbit_dollyOut, 1, {}, sourceSlice(orbitSource, 13997, 83));
    method(prototype, "rotateLeft", orbit_rotateLeft, 1, {}, sourceSlice(orbitSource, 14235, 77));
    method(prototype, "rotateUp", orbit_rotateUp, 1, {}, sourceSlice(orbitSource, 14467, 73));
    method(prototype, "update", orbit_update, 0, {module}, sourceSlice(orbitSource, 14545, 6690));
    method(prototype, "_getAutoRotationAngle", orbit__getAutoRotationAngle, 1, {module}, sourceSlice(orbitSource, 21240, 215));
    method(prototype, "_getZoomScale", orbit__getZoomScale, 1, {}, sourceSlice(orbitSource, 21460, 147));
    method(prototype, "_rotateLeft", orbit__rotateLeft, 1, {}, sourceSlice(orbitSource, 21612, 70));
    method(prototype, "_rotateUp", orbit__rotateUp, 1, {}, sourceSlice(orbitSource, 21687, 66));
    method(prototype, "_panLeft", orbit__panLeft, 2, {module}, sourceSlice(orbitSource, 21758, 190));
    method(prototype, "_panUp", orbit__panUp, 2, {module}, sourceSlice(orbitSource, 21953, 317));
    method(prototype, "_pan", orbit__pan, 2, {module}, sourceSlice(orbitSource, 22341, 1194));
    method(prototype, "_dollyOut", orbit__dollyOut, 1, {}, sourceSlice(orbitSource, 23540, 305));
    method(prototype, "_dollyIn", orbit__dollyIn, 1, {}, sourceSlice(orbitSource, 23850, 304));
    method(prototype, "_updateZoomParameters", orbit__updateZoomParameters, 2, {}, sourceSlice(orbitSource, 24159, 509));
    method(prototype, "_clampDistance", orbit__clampDistance, 1, {}, sourceSlice(orbitSource, 24673, 108));
    method(prototype, "_handleMouseDownRotate", orbit__handleMouseDownRotate, 1, {}, sourceSlice(orbitSource, 24845, 99));
    method(prototype, "_handleMouseDownDolly", orbit__handleMouseDownDolly, 1, {}, sourceSlice(orbitSource, 24949, 160));
    method(prototype, "_handleMouseDownPan", orbit__handleMouseDownPan, 1, {}, sourceSlice(orbitSource, 25114, 93));
    method(prototype, "_handleMouseMoveRotate", orbit__handleMouseMoveRotate, 1, {module}, sourceSlice(orbitSource, 25212, 480));
    method(prototype, "_handleMouseMoveDolly", orbit__handleMouseMoveDolly, 1, {}, sourceSlice(orbitSource, 25697, 759));
    method(prototype, "_handleMouseMovePan", orbit__handleMouseMovePan, 1, {}, sourceSlice(orbitSource, 26461, 303));
    method(prototype, "_handleMouseWheel", orbit__handleMouseWheel, 1, {}, sourceSlice(orbitSource, 26769, 314));
    method(prototype, "_handleKeyDown", orbit__handleKeyDown, 1, {module}, sourceSlice(orbitSource, 27088, 1749));
    method(prototype, "_handleTouchStartRotate", orbit__handleTouchStartRotate, 1, {}, sourceSlice(orbitSource, 28842, 363));
    method(prototype, "_handleTouchStartPan", orbit__handleTouchStartPan, 1, {}, sourceSlice(orbitSource, 29210, 354));
    method(prototype, "_handleTouchStartDolly", orbit__handleTouchStartDolly, 1, {}, sourceSlice(orbitSource, 29569, 280));
    method(prototype, "_handleTouchStartDollyPan", orbit__handleTouchStartDollyPan, 1, {}, sourceSlice(orbitSource, 29854, 171));
    method(prototype, "_handleTouchStartDollyRotate", orbit__handleTouchStartDollyRotate, 1, {}, sourceSlice(orbitSource, 30030, 180));
    method(prototype, "_handleTouchMoveRotate", orbit__handleTouchMoveRotate, 1, {module}, sourceSlice(orbitSource, 30215, 720));
    method(prototype, "_handleTouchMovePan", orbit__handleTouchMovePan, 1, {}, sourceSlice(orbitSource, 30940, 541));
    method(prototype, "_handleTouchMoveDolly", orbit__handleTouchMoveDolly, 1, {}, sourceSlice(orbitSource, 31486, 630));
    method(prototype, "_handleTouchMoveDollyPan", orbit__handleTouchMoveDollyPan, 1, {}, sourceSlice(orbitSource, 32121, 168));
    method(prototype, "_handleTouchMoveDollyRotate", orbit__handleTouchMoveDollyRotate, 1, {}, sourceSlice(orbitSource, 32294, 177));
    method(prototype, "_addPointer", orbit__addPointer, 1, {}, sourceSlice(orbitSource, 32492, 73));
    method(prototype, "_removePointer", orbit__removePointer, 1, {}, sourceSlice(orbitSource, 32570, 264));
    method(prototype, "_isTrackingPointer", orbit__isTrackingPointer, 1, {}, sourceSlice(orbitSource, 32839, 184));
    method(prototype, "_trackPointer", orbit__trackPointer, 1, {module}, sourceSlice(orbitSource, 33028, 274));
    method(prototype, "_getSecondPointerPosition", orbit__getSecondPointerPosition, 1, {}, sourceSlice(orbitSource, 33307, 203));
    method(prototype, "_customWheelEvent", orbit__customWheelEvent, 1, {}, sourceSlice(orbitSource, 33522, 565));
    auto facade = JSValue::object();
    own(facade, "OrbitControls", constructor);
    module.retainForHeapLifetime();
    facade.retainForHeapLifetime();
    orbitBindings() = JSWeakValue(module);
    cache = JSWeakValue(facade);
    return facade;
}

JSValue nativeOrbitControlsBinding(const std::string& name) {
    const auto keeper = nativeOrbitControlsModule();
    return orbitBindings().lock()->get(name);
}

JSValue nativeOrbitControlsConstructor() {
    return nativeOrbitControlsBinding("OrbitControls");
}
