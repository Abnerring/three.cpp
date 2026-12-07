#include "controls/MapControls.h"

#include "constants.h"
#include "controls/OrbitControls.h"
#include "geometries/GeometryRuntime.h"
#include "math/Plane.h"
#include "math/Ray.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "utils.h"

#include <string_view>

// Native port of examples/jsm/controls/MapControls.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
// Pinned MapControls.js SHA-256: e617ff4978e3c6ff28fdf94c715e189d55631e2902a8f878c892adf84983a0f4
namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

constexpr std::string_view classSource =
    "class MapControls extends OrbitControls {\r\n"
    "\r\n"
    "\tconstructor( object, domElement ) {\r\n"
    "\r\n"
    "\t\tsuper( object, domElement );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten and set to `false` to pan orthogonal to world-space direction `camera.up`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.screenSpacePanning = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This object contains references to the mouse actions used by the controls.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * controls.mouseButtons = {\r\n"
    "\t\t * \tLEFT: THREE.MOUSE.PAN,\r\n"
    "\t\t * \tMIDDLE: THREE.MOUSE.DOLLY,\r\n"
    "\t\t * \tRIGHT: THREE.MOUSE.ROTATE\r\n"
    "\t\t * }\r\n"
    "\t\t * ```\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.mouseButtons = { LEFT: MOUSE.PAN, MIDDLE: MOUSE.DOLLY, RIGHT: MOUSE.ROTATE };\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * This object contains references to the touch actions used by the controls.\r\n"
    "\t\t *\r\n"
    "\t\t * ```js\r\n"
    "\t\t * controls.mouseButtons = {\r\n"
    "\t\t * \tONE: THREE.TOUCH.PAN,\r\n"
    "\t\t * \tTWO: THREE.TOUCH.DOLLY_ROTATE\r\n"
    "\t\t * }\r\n"
    "\t\t * ```\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.touches = { ONE: TOUCH.PAN, TWO: TOUCH.DOLLY_ROTATE };\r\n"
    "\r\n"
    "\t\tthis._panWorldStart = new Vector3();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseDownPan( event ) {\r\n"
    "\r\n"
    "\t\tsuper._handleMouseDownPan( event );\r\n"
    "\r\n"
    "\t\tthis._panOffset.set( 0, 0, 0 );\r\n"
    "\r\n"
    "\t\tif ( this.screenSpacePanning === true ) return;\r\n"
    "\r\n"
    "\t\t_plane.setFromNormalAndCoplanarPoint( this.object.up, this.target );\r\n"
    "\r\n"
    "\t\tconst element = this.domElement;\r\n"
    "\t\tconst rect = element.getBoundingClientRect();\r\n"
    "\t\t_mouse.x = ( ( event.clientX - rect.left ) / rect.width ) * 2 - 1;\r\n"
    "\t\t_mouse.y = - ( ( event.clientY - rect.top ) / rect.height ) * 2 + 1;\r\n"
    "\r\n"
    "\t\t_raycaster.setFromCamera( _mouse, this.object );\r\n"
    "\t\t_raycaster.ray.intersectPlane( _plane, this._panWorldStart );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_handleMouseMovePan( event ) {\r\n"
    "\r\n"
    "\t\tif ( this.screenSpacePanning === true ) {\r\n"
    "\r\n"
    "\t\t\tsuper._handleMouseMovePan( event );\r\n"
    "\t\t\treturn;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tconst element = this.domElement;\r\n"
    "\t\tconst rect = element.getBoundingClientRect();\r\n"
    "\t\t_mouse.x = ( ( event.clientX - rect.left ) / rect.width ) * 2 - 1;\r\n"
    "\t\t_mouse.y = - ( ( event.clientY - rect.top ) / rect.height ) * 2 + 1;\r\n"
    "\r\n"
    "\t\t_raycaster.setFromCamera( _mouse, this.object );\r\n"
    "\r\n"
    "\t\tif ( _raycaster.ray.intersectPlane( _plane, _panCurrent ) ) {\r\n"
    "\r\n"
    "\t\t\t_panCurrent.sub( this._panWorldStart );\r\n"
    "\t\t\tthis._panOffset.copy( _panCurrent ).negate();\r\n"
    "\r\n"
    "\t\t\tthis.update();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

struct Invocation {
    JSValue receiver, function;
    Invocation(const JSValue& object, const char* name)
        : receiver(object), function(receiver.get(name)) {}
    JSValue operator()(const Args& args = {}) const { return function.call(receiver, args); }
};

// Raycaster has a typed implementation. Use its setFromCamera algorithm with
// the managed Ray and camera protocol, including cached matrices and a stale ray
// on an unsupported camera. The shared state also retains the last camera.
void setRayFromCamera(JSValue module, const JSValue& mouse, const JSValue& camera) {
    const auto ray = module.get("_ray");
    if (camera.get("isPerspectiveCamera").toBoolean()) {
        Invocation{ray.get("origin"), "setFromMatrixPosition"}({camera.get("matrixWorld")});
        const auto point = Invocation{ray.get("direction"), "set"}({mouse.get("x"), mouse.get("y"), 0.5});
        const auto world = Invocation{point, "unproject"}({camera});
        Invocation{Invocation{world, "sub"}({ray.get("origin")}), "normalize"}();
    } else if (camera.get("isOrthographicCamera").toBoolean()) {
        const auto point = Invocation{ray.get("origin"), "set"}({
            mouse.get("x"), mouse.get("y"), camera.get("projectionMatrix").get("elements").get("14")});
        Invocation{point, "unproject"}({camera});
        const auto direction = Invocation{ray.get("direction"), "set"}({0, 0, -1});
        Invocation{direction, "transformDirection"}({camera.get("matrixWorld")});
    } else {
        ThreeUtils::error({binary("+", JSValue("Raycaster: Unsupported camera type: "), camera.get("type"))});
        return;
    }
    module.setInternalSlot("raycasterCamera", camera);
}

void setPanRay(const JSValue& module, const JSValue& self, const JSValue& event) {
    const auto rect = Invocation{self.get("domElement"), "getBoundingClientRect"}();
    auto mouse = module.get("_mouse");
    const auto x = event.get("clientX");
    const auto dx = binary("-", x, rect.get("left"));
    mouse.set("x", binary("/", dx, rect.get("width")).toNumber() * 2 - 1);
    const auto y = event.get("clientY");
    const auto dy = binary("-", y, rect.get("top"));
    mouse.set("y", -binary("/", dy, rect.get("height")).toNumber() * 2 + 1);
    setRayFromCamera(module, mouse, self.get("object"));
}

void callOrbitPan(const JSValue& module, const JSValue& self, const char* name, const JSValue& event) {
    const auto base = module.get("MapControls").get("prototype").getPrototype();
    base.get(name, self).call(self, {event});
}

JSValue constructMapControls(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto base = module.get("MapControls").getPrototype();
    auto self = base.construct({arg(args, 0), arg(args, 1)}, newTarget);
    self.set("screenSpacePanning", false);

    const auto mouse = module.get("MOUSE");
    auto buttons = JSValue::object();
    own(buttons, "LEFT", mouse.get("PAN"));
    own(buttons, "MIDDLE", mouse.get("DOLLY"));
    own(buttons, "RIGHT", mouse.get("ROTATE"));
    self.set("mouseButtons", buttons);

    const auto touch = module.get("TOUCH");
    auto touches = JSValue::object();
    own(touches, "ONE", touch.get("PAN"));
    own(touches, "TWO", touch.get("DOLLY_ROTATE"));
    self.set("touches", touches);
    self.set("_panWorldStart", module.get("Vector3").construct());
    return self;
}

JSValue handleMouseDownPan(const JSValue& self, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto event = arg(args, 0);
    callOrbitPan(module, self, "_handleMouseDownPan", event);
    Invocation{self.get("_panOffset"), "set"}({0, 0, 0});
    if (self.get("screenSpacePanning").strictEquals(true)) return {};

    const auto plane = module.get("_plane");
    Invocation{plane, "setFromNormalAndCoplanarPoint"}({self.get("object").get("up"), self.get("target")});
    setPanRay(module, self, event);
    Invocation{module.get("_ray"), "intersectPlane"}({plane, self.get("_panWorldStart")});
    return {};
}

JSValue handleMouseMovePan(const JSValue& self, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto event = arg(args, 0);
    if (self.get("screenSpacePanning").strictEquals(true)) {
        callOrbitPan(module, self, "_handleMouseMovePan", event);
        return {};
    }

    setPanRay(module, self, event);
    const auto current = module.get("_panCurrent");
    if (Invocation{module.get("_ray"), "intersectPlane"}({module.get("_plane"), current}).toBoolean()) {
        Invocation{current, "sub"}({self.get("_panWorldStart")});
        Invocation{Invocation{self.get("_panOffset"), "copy"}({current}), "negate"}();
        Invocation{self, "update"}();
    }
    return {};
}

void defineMethod(JSValue prototype, const char* name, JSValue::NativeFunction callback, const JSValue& module) {
    auto method = JSValue::function(callback, {module}, name, 1);
    const auto start = classSource.find(name);
    const auto end = classSource.find("\r\n\t}", start) + 4;
    method.setFunctionSourceText(std::string(classSource.substr(start, end - start)));
    JSPropertyDescriptor descriptor;
    descriptor.value = method;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

JSWeakValue& mapBindings() {
    static thread_local JSWeakValue cache;
    return cache;
}
} // namespace

JSValue nativeMapControlsModule() {
    static thread_local JSWeakValue cache;
    if (const auto existing = cache.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "MapControls");
    const auto parent = nativeOrbitControlsConstructor();
    auto module = JSValue::object(nullptr);
    own(module, "MOUSE", nativeConstantsBinding("MOUSE"));
    own(module, "TOUCH", nativeConstantsBinding("TOUCH"));
    own(module, "Vector3", nativeVector3Constructor());
    own(module, "_plane", nativePlaneConstructor().construct());
    own(module, "_ray", nativeRayConstructor().construct());
    module.setInternalSlot("raycasterCamera", nullptr);
    own(module, "_mouse", nativeVector2Constructor().construct());
    own(module, "_panCurrent", module.get("Vector3").construct());

    auto constructor = JSValue::builtinConstructor(constructMapControls, {module}, "MapControls", 2);
    constructor.setPrototype(parent);
    constructor.setFunctionSourceText(std::string(classSource));
    own(module, "MapControls", constructor);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(parent.get("prototype"));
    defineMethod(prototype, "_handleMouseDownPan", handleMouseDownPan, module);
    defineMethod(prototype, "_handleMouseMovePan", handleMouseMovePan, module);

    auto facade = JSValue::object();
    own(facade, "MapControls", constructor);
    module.retainForHeapLifetime();
    facade.retainForHeapLifetime();
    mapBindings() = JSWeakValue(module);
    cache = JSWeakValue(facade);
    return facade;
}

JSValue nativeMapControlsBinding(const std::string& name) {
    const auto keeper = nativeMapControlsModule();
    return mapBindings().lock()->get(name);
}

JSValue nativeMapControlsConstructor() {
    return nativeMapControlsBinding("MapControls");
}
