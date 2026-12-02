// Port of src/renderers/common/ClippingContext.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/ClippingContext.h"

#include "core/JSGlobal.h"
#include "core/JSModuleObject.h"
#include "math/Matrix3.h"
#include "math/Matrix4.h"
#include "math/Plane.h"
#include "math/Vector4.h"

namespace {
using Args = std::vector<JSValue>;

// Source metadata for Function.prototype.toString.
constexpr char classSource[] =
    "class ClippingContext {\r\n\r\n"
    "\t/**\r\n\t * Constructs a new clipping context.\r\n\t *\r\n\t * @param {?ClippingContext} [parentContext=null] - A reference to the parent clipping context.\r\n\t */\r\n\tconstructor( parentContext = null ) {\r\n\r\n"
    "\t\t/**\r\n\t\t * The id of the clipping context.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @readonly\r\n\t\t */\r\n\t\tthis.id = _clippingContextId ++;\r\n\r\n"
    "\t\t/**\r\n\t\t * The clipping context's version.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @readonly\r\n\t\t */\r\n\t\tthis.version = 0;\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the intersection of the clipping planes is used to clip objects, rather than their union.\r\n\t\t *\r\n\t\t * @type {?boolean}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis.clipIntersection = null;\r\n\r\n"
    "\t\t/**\r\n\t\t * The clipping context's cache key.\r\n\t\t *\r\n\t\t * @type {string}\r\n\t\t */\r\n\t\tthis.cacheKey = '';\r\n\r\n"
    "\t\t/**\r\n\t\t * Whether the shadow pass is active or not.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default false\r\n\t\t */\r\n\t\tthis.shadowPass = false;\r\n\r\n"
    "\t\t/**\r\n\t\t * The view matrix.\r\n\t\t *\r\n\t\t * @type {Matrix4}\r\n\t\t */\r\n\t\tthis.viewMatrix = new Matrix4();\r\n\r\n"
    "\t\t/**\r\n\t\t * The view normal matrix.\r\n\t\t *\r\n\t\t * @type {Matrix3}\r\n\t\t */\r\n\t\tthis.viewNormalMatrix = new Matrix3();\r\n\r\n"
    "\t\t/**\r\n\t\t * Internal cache for maintaining clipping contexts.\r\n\t\t *\r\n\t\t * @type {WeakMap<ClippingGroup,ClippingContext>}\r\n\t\t */\r\n\t\tthis.clippingGroupContexts = new WeakMap();\r\n\r\n"
    "\t\t/**\r\n\t\t * The intersection planes.\r\n\t\t *\r\n\t\t * @type {Array<Vector4>}\r\n\t\t */\r\n\t\tthis.intersectionPlanes = [];\r\n\r\n"
    "\t\t/**\r\n\t\t * The intersection planes.\r\n\t\t *\r\n\t\t * @type {Array<Vector4>}\r\n\t\t */\r\n\t\tthis.unionPlanes = [];\r\n\r\n"
    "\t\t/**\r\n\t\t * The version of the clipping context's parent context.\r\n\t\t *\r\n\t\t * @type {?number}\r\n\t\t * @readonly\r\n\t\t */\r\n\t\tthis.parentVersion = null;\r\n\r\n"
    "\t\tif ( parentContext !== null ) {\r\n\r\n"
    "\t\t\tthis.viewMatrix = parentContext.viewMatrix;\r\n\t\t\tthis.viewNormalMatrix = parentContext.viewNormalMatrix;\r\n\t\t\tthis.clippingGroupContexts = parentContext.clippingGroupContexts;\r\n\r\n"
    "\t\t\tthis.shadowPass = parentContext.shadowPass;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Projects the given source clipping planes and writes the result into the\r\n\t * destination array.\r\n\t *\r\n\t * @param {Array<Plane>} source - The source clipping planes.\r\n\t * @param {Array<Vector4>} destination - The destination.\r\n\t * @param {number} offset - The offset.\r\n\t */\r\n\tprojectPlanes( source, destination, offset ) {\r\n\r\n"
    "\t\tconst l = source.length;\r\n\r\n"
    "\t\tfor ( let i = 0; i < l; i ++ ) {\r\n\r\n"
    "\t\t\t_plane.copy( source[ i ] ).applyMatrix4( this.viewMatrix, this.viewNormalMatrix );\r\n\r\n"
    "\t\t\tconst v = destination[ offset + i ];\r\n\t\t\tconst normal = _plane.normal;\r\n\r\n"
    "\t\t\tv.x = - normal.x;\r\n\t\t\tv.y = - normal.y;\r\n\t\t\tv.z = - normal.z;\r\n\t\t\tv.w = _plane.constant;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Updates the root clipping context of a scene.\r\n\t *\r\n\t * @param {Scene} scene - The scene.\r\n\t * @param {Camera} camera - The camera that is used to render the scene.\r\n\t */\r\n\tupdateGlobal( scene, camera ) {\r\n\r\n"
    "\t\tthis.shadowPass = ( scene.overrideMaterial !== null && scene.overrideMaterial.isShadowPassMaterial );\r\n\r\n"
    "\t\tthis.viewMatrix.copy( camera.matrixWorldInverse );\r\n\t\tthis.viewNormalMatrix.getNormalMatrix( this.viewMatrix );\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Updates the clipping context.\r\n\t *\r\n\t * @param {ClippingContext} parentContext - The parent context.\r\n\t * @param {ClippingGroup} clippingGroup - The clipping group this context belongs to.\r\n\t */\r\n\tupdate( parentContext, clippingGroup ) {\r\n\r\n"
    "\t\tlet update = false;\r\n\r\n"
    "\t\tif ( parentContext.version !== this.parentVersion ) {\r\n\r\n"
    "\t\t\tthis.intersectionPlanes = Array.from( parentContext.intersectionPlanes );\r\n\t\t\tthis.unionPlanes = Array.from( parentContext.unionPlanes );\r\n\t\t\tthis.parentVersion = parentContext.version;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tif ( this.clipIntersection !== clippingGroup.clipIntersection ) {\r\n\r\n"
    "\t\t\tthis.clipIntersection = clippingGroup.clipIntersection;\r\n\r\n"
    "\t\t\tif ( this.clipIntersection ) {\r\n\r\n"
    "\t\t\t\tthis.unionPlanes.length = parentContext.unionPlanes.length;\r\n\r\n"
    "\t\t\t} else {\r\n\r\n"
    "\t\t\t\tthis.intersectionPlanes.length = parentContext.intersectionPlanes.length;\r\n\r\n"
    "\t\t\t}\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tconst srcClippingPlanes = clippingGroup.clippingPlanes;\r\n\t\tconst l = srcClippingPlanes.length;\r\n\r\n"
    "\t\tlet dstClippingPlanes;\r\n\t\tlet offset;\r\n\r\n"
    "\t\tif ( this.clipIntersection ) {\r\n\r\n"
    "\t\t\tdstClippingPlanes = this.intersectionPlanes;\r\n\t\t\toffset = parentContext.intersectionPlanes.length;\r\n\r\n"
    "\t\t} else {\r\n\r\n"
    "\t\t\tdstClippingPlanes = this.unionPlanes;\r\n\t\t\toffset = parentContext.unionPlanes.length;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tif ( dstClippingPlanes.length !== offset + l ) {\r\n\r\n"
    "\t\t\tdstClippingPlanes.length = offset + l;\r\n\r\n"
    "\t\t\tfor ( let i = 0; i < l; i ++ ) {\r\n\r\n"
    "\t\t\t\tdstClippingPlanes[ offset + i ] = new Vector4();\r\n\r\n"
    "\t\t\t}\r\n\r\n"
    "\t\t\tupdate = true;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tthis.projectPlanes( srcClippingPlanes, dstClippingPlanes, offset );\r\n\r\n"
    "\t\tif ( update ) {\r\n\r\n"
    "\t\t\tthis.version ++;\r\n\t\t\tthis.cacheKey = `${ this.id }:${ this.intersectionPlanes.length }:${ this.unionPlanes.length }`;\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * Returns a clipping context for the given clipping group.\r\n\t *\r\n\t * @param {ClippingGroup} clippingGroup - The clipping group.\r\n\t * @return {ClippingContext} The clipping context.\r\n\t */\r\n\tgetGroupContext( clippingGroup ) {\r\n\r\n"
    "\t\tif ( this.shadowPass && ! clippingGroup.clipShadows ) return this;\r\n\r\n"
    "\t\tlet context = this.clippingGroupContexts.get( clippingGroup );\r\n\r\n"
    "\t\tif ( context === undefined ) {\r\n\r\n"
    "\t\t\tcontext = new ClippingContext( this );\r\n\t\t\tthis.clippingGroupContexts.set( clippingGroup, context );\r\n\r\n"
    "\t\t}\r\n\r\n"
    "\t\tcontext.update( this, clippingGroup );\r\n\r\n"
    "\t\treturn context;\r\n\r\n"
    "\t}\r\n\r\n"
    "\t/**\r\n\t * The count of union clipping planes.\r\n\t *\r\n\t * @type {number}\r\n\t * @readonly\r\n\t */\r\n\tget unionClippingCount() {\r\n\r\n"
    "\t\treturn this.unionPlanes.length;\r\n\r\n"
    "\t}\r\n\r\n"
    "}";

JSValue argument(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

JSValue add(const JSValue& a, const JSValue& b) {
    const auto left = a.toPrimitive();
    const auto right = b.toPrimitive();
    if (left.type() == JSValue::Type::String || right.type() == JSValue::Type::String) {
        const auto text = left.toString();
        return text + right.toString();
    }
    const auto number = left.toNumber();
    return number + right.toNumber();
}

JSValue construct(const JSValue& receiver, const Args& args, const Args& captures) {
    const auto parent = args.empty() || args.front().isUndefined() ? JSValue(nullptr) : args.front();
    auto self = receiver;
    auto state = captures[0];
    const auto id = state.get("id").toNumber();
    state.set("id", id + 1);
    self.set("id", id);
    self.set("version", 0);
    self.set("clipIntersection", nullptr);
    self.set("cacheKey", "");
    self.set("shadowPass", false);
    self.set("viewMatrix", captures[1].construct());
    self.set("viewNormalMatrix", captures[2].construct());
    self.set("clippingGroupContexts", nativeGlobalBinding("WeakMap").construct());
    self.set("intersectionPlanes", JSValue::array());
    self.set("unionPlanes", JSValue::array());
    self.set("parentVersion", nullptr);
    if (!parent.isNull()) {
        for (const auto* field : {"viewMatrix", "viewNormalMatrix", "clippingGroupContexts", "shadowPass"})
            self.set(field, parent.get(field));
    }
    return {};
}

JSValue projectPlanes(const JSValue& self, const Args& args, const Args& captures) {
    const auto source = argument(args, 0);
    const auto destination = argument(args, 1);
    const auto offset = argument(args, 2);
    const auto length = source.get("length");
    const auto& plane = captures[0];
    for (double i = 0; i < length.toNumber(); ++i) {
        const auto copy = plane.get("copy").call(plane, {source.get(JSValue(i))});
        copy.get("applyMatrix4").call(copy, {self.get("viewMatrix"), self.get("viewNormalMatrix")});
        auto vector = destination.get(add(offset, i));
        const auto normal = plane.get("normal");
        for (const auto* axis : {"x", "y", "z"}) vector.set(axis, -normal.get(axis).toNumber());
        vector.set("w", plane.get("constant"));
    }
    return {};
}

JSValue updateGlobal(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto scene = argument(args, 0);
    const auto camera = argument(args, 1);
    self.set("shadowPass", scene.get("overrideMaterial").isNull() ? JSValue(false) :
        scene.get("overrideMaterial").get("isShadowPassMaterial"));
    const auto view = self.get("viewMatrix");
    view.get("copy").call(view, {camera.get("matrixWorldInverse")});
    const auto normal = self.get("viewNormalMatrix");
    normal.get("getNormalMatrix").call(normal, {self.get("viewMatrix")});
    return {};
}

JSValue update(const JSValue& receiver, const Args& args, const Args& captures) {
    auto self = receiver;
    const auto parent = argument(args, 0);
    const auto group = argument(args, 1);
    if (!parent.get("version").strictEquals(self.get("parentVersion"))) {
        for (const auto* field : {"intersectionPlanes", "unionPlanes"}) {
            const auto array = nativeGlobalBinding("Array");
            self.set(field, array.get("from").call(array, {parent.get(field)}));
        }
        self.set("parentVersion", parent.get("version"));
    }
    if (!self.get("clipIntersection").strictEquals(group.get("clipIntersection"))) {
        self.set("clipIntersection", group.get("clipIntersection"));
        const auto* other = self.get("clipIntersection").toBoolean() ? "unionPlanes" : "intersectionPlanes";
        self.get(other).set("length", parent.get(other).get("length"));
    }
    const auto source = group.get("clippingPlanes");
    const auto length = source.get("length");
    const auto* field = self.get("clipIntersection").toBoolean() ? "intersectionPlanes" : "unionPlanes";
    auto destination = self.get(field);
    const auto offset = parent.get(field).get("length");
    const bool resize = !destination.get("length").strictEquals(add(offset, length));
    if (resize) {
        destination.set("length", add(offset, length));
        for (double i = 0; i < length.toNumber(); ++i) {
            const auto index = add(offset, i);
            destination.set(index, captures[0].construct());
        }
    }
    self.get("projectPlanes").call(self, {source, destination, offset});
    if (resize) {
        self.set("version", self.get("version").toNumber() + 1);
        auto key = self.get("id").toString();
        key += ":" + self.get("intersectionPlanes").get("length").toString();
        key += ":" + self.get("unionPlanes").get("length").toString();
        self.set("cacheKey", key);
    }
    return {};
}

JSValue getGroupContext(const JSValue& self, const Args& args, const Args& captures) {
    const auto group = argument(args, 0);
    if (self.get("shadowPass").toBoolean() && !group.get("clipShadows").toBoolean()) return self;
    const auto contexts = self.get("clippingGroupContexts");
    auto context = contexts.get("get").call(contexts, {group});
    if (context.isUndefined()) {
        context = captures[0].construct({self});
        const auto cache = self.get("clippingGroupContexts");
        cache.get("set").call(cache, {group, context});
    }
    context.get("update").call(context, {self, group});
    return context;
}

JSValue unionClippingCount(const JSValue& self, const Args&, const Args&) {
    return self.get("unionPlanes").get("length");
}
} // namespace

JSValue nativeClippingContextConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "ClippingContext");
    const auto plane = nativePlaneConstructor().construct();
    auto state = JSValue::object(nullptr);
    state.set("id", 0);
    auto constructor = JSValue::constructor(construct, {state, nativeMatrix4Constructor(), nativeMatrix3Constructor()},
        "ClippingContext", 0);
    const std::string source(classSource);
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    const auto install = [&](const char* name, unsigned length, JSValue::NativeFunction body,
                             const Args& captures, bool getter = false) {
        const auto fullName = std::string(getter ? "get " : "") + name;
        auto method = JSValue::function(body, captures, fullName, length);
        const auto start = source.find("\n\t" + fullName + "(") + 2;
        const auto end = source.find("\n\t}", start) + 3;
        method.setFunctionSourceText(source.substr(start, end - start));
        JSPropertyDescriptor descriptor;
        if (getter) descriptor.getter = method;
        else {
            descriptor.value = method;
            descriptor.writable = true;
        }
        descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    install("projectPlanes", 3, projectPlanes, {plane});
    install("updateGlobal", 2, updateGlobal, {});
    install("update", 2, update, {nativeVector4Constructor()});
    install("getGroupContext", 1, getGroupContext, {constructor});
    install("unionClippingCount", 0, unionClippingCount, {}, true);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}
