// Port of src/renderers/common/Info.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/Info.h"

#include "../../constants.h"
#include "core/JSModuleObject.h"
#include "core/JSWeakMap.h"
#include "materials/MaterialClassRuntime.h"
#include "utils.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace {
using MaterialClassRuntime::Args;
using MaterialClassRuntime::add;
using MaterialClassRuntime::arg;
using MaterialClassRuntime::numeric;

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue zeroFields(std::initializer_list<const char*> keys) {
    auto object = JSValue::object();
    for (auto key : keys) MaterialClassRuntime::own(object, key, 0);
    return object;
}

JSValue construct(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    self.set("autoReset", true);
    self.set("frame", 0);
    self.set("calls", 0);
    self.set("render", zeroFields({"calls", "frameCalls", "drawCalls", "triangles", "points", "lines", "timestamp"}));
    self.set("compute", zeroFields({"calls", "frameCalls", "timestamp"}));
    self.set("memory", zeroFields({"attributes", "attributesSize", "geometries", "indexAttributes",
        "indexAttributesSize", "indirectStorageAttributes", "indirectStorageAttributesSize", "programs",
        "programsSize", "readbackBuffers", "readbackBuffersSize", "renderTargets", "storageAttributes",
        "storageAttributesSize", "textures", "texturesSize", "uniformBuffers", "uniformBuffersSize", "total"}));
    self.set("memoryMap", createNativeWeakMap());
    return {};
}

void increment(JSValue object, const JSValue& key, int delta) {
    object.set(key, object.get(key).toNumber() + delta);
}

JSValue update(const JSValue& self, const Args& args, const Args&) {
    const auto object = arg(args, 0), count = arg(args, 1), instances = arg(args, 2);
    increment(self.get("render"), "drawCalls", 1);
    const char* key;
    enum { Triangle, Point, Segment, Line } primitive;
    if (object.get("isMesh").toBoolean() || object.get("isSprite").toBoolean()) {
        key = "triangles"; primitive = Triangle;
    } else if (object.get("isPoints").toBoolean()) {
        key = "points"; primitive = Point;
    } else if (object.get("isLineSegments").toBoolean()) {
        key = "lines"; primitive = Segment;
    } else if (object.get("isLine").toBoolean()) {
        key = "lines"; primitive = Line;
    } else {
        ThreeUtils::error({"WebGPUInfo: Unknown object type."});
        return {};
    }
    auto render = self.get("render");
    const auto previous = render.get(key);
    auto primitives = count;
    if (primitive == Triangle) primitives = numeric(count, 3, '/');
    if (primitive == Segment) primitives = numeric(count, 2, '/');
    if (primitive == Line) primitives = numeric(count, 1, '-');
    render.set(key, add(previous, numeric(instances, primitives, '*')));
    return {};
}

JSValue reset(const JSValue& self, const Args&, const Args&) {
    self.get("render").set("drawCalls", 0);
    self.get("render").set("frameCalls", 0);
    self.get("compute").set("frameCalls", 0);
    for (const char* key : {"triangles", "points", "lines"}) self.get("render").set(key, 0);
    return {};
}

JSValue dispose(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    call(self, "reset");
    self.set("calls", 0);
    self.get("render").set("calls", 0);
    self.get("compute").set("calls", 0);
    self.get("render").set("timestamp", 0);
    self.get("compute").set("timestamp", 0);
    MaterialClassRuntime::forIn(self.get("memory"), [&](const auto& key) { self.get("memory").set(key, 0); });
    self.set("memoryMap", createNativeWeakMap());
    return {};
}

JSValue orElse(const JSValue& value, const JSValue& fallback) {
    return value.toBoolean() ? value : fallback;
}

// ECMAScript >> first truncates its left operand to a signed 32-bit integer.
double mipDimension(const JSValue& base, double level) {
    const double n = base.toNumber();
    if (!std::isfinite(n)) return 1;
    auto wrapped = std::fmod(std::trunc(n), 4294967296.0);
    if (wrapped < 0) wrapped += 4294967296.0;
    const auto signedValue = static_cast<std::int32_t>(static_cast<std::uint32_t>(wrapped));
    const auto shift = static_cast<unsigned>(std::fmod(level, 32));
    return std::max(1, signedValue >> shift);
}

bool matches(const JSValue& object, const char* key, std::initializer_list<int> constants) {
    for (int value : constants) if (object.get(key).strictEquals(value)) return true;
    return false;
}

JSValue textureSize(const JSValue&, const Args& args, const Args&) {
    const auto texture = arg(args, 0);
    if (texture.get("isCompressedTexture").toBoolean()) return 1;
    int bytesPerChannel = 1;
    if (matches(texture, "type", {ByteType, UnsignedByteType})) bytesPerChannel = 1;
    else if (matches(texture, "type", {ShortType, UnsignedShortType, HalfFloatType})) bytesPerChannel = 2;
    else if (matches(texture, "type", {IntType, UnsignedIntType, FloatType})) bytesPerChannel = 4;
    int channels = 4;
    if (matches(texture, "format", {AlphaFormat, RedFormat, RedIntegerFormat, DepthFormat, DepthStencilFormat})) channels = 1;
    else if (matches(texture, "format", {RGFormat, RGIntegerFormat})) channels = 2;
    else if (matches(texture, "format", {RGBFormat, RGBIntegerFormat})) channels = 3;
    int bytesPerPixel = bytesPerChannel * channels;
    if (matches(texture, "type", {UnsignedShort4444Type, UnsignedShort5551Type})) bytesPerPixel = 2;
    else if (matches(texture, "type", {UnsignedInt248Type, UnsignedInt5999Type, UnsignedInt101111Type})) bytesPerPixel = 4;
    const auto width = orElse(texture.get("width"), 1);
    const auto height = orElse(texture.get("height"), 1);
    const auto depth = texture.get("isCubeTexture").toBoolean() ? JSValue(6) : orElse(texture.get("depth"), 1);
    auto pixelBytes = [&](const JSValue& w, const JSValue& h) {
        return numeric(numeric(numeric(w, h, '*'), depth, '*'), bytesPerPixel, '*');
    };
    auto size = pixelBytes(width, height);
    const auto mipmaps = texture.get("mipmaps");
    if (mipmaps.toBoolean() && mipmaps.get("length").toNumber() > 0) {
        JSValue mipmapSize = 0;
        for (double i = 0; i < mipmaps.get("length").toNumber(); ++i) {
            const auto mip = mipmaps.get(JSValue(i));
            if (mip.get("data").toBoolean()) {
                mipmapSize = add(mipmapSize, mip.get("data").get("byteLength"));
            } else {
                auto w = mip.get("width");
                if (!w.toBoolean()) w = mipDimension(width, i);
                auto h = mip.get("height");
                if (!h.toBoolean()) h = mipDimension(height, i);
                mipmapSize = add(mipmapSize, pixelBytes(w, h));
            }
        }
        size = add(size, mipmapSize);
    } else if (texture.get("generateMipmaps").toBoolean()) {
        size = numeric(size, 1.333, '*');
    }
    const auto n = size.toNumber(), lower = std::floor(n);
    if (n >= -0.5 && std::signbit(n)) return -0.0;
    return n - lower >= 0.5 ? lower + 1.0 : lower;
}

JSValue attributeSize(const JSValue&, const Args& args, const Args&) {
    auto attribute = arg(args, 0);
    if (attribute.get("isInterleavedBufferAttribute").toBoolean()) attribute = attribute.get("data");
    if (attribute.get("array").toBoolean()) return attribute.get("array").get("byteLength");
    if (attribute.get("count").toBoolean() && attribute.get("itemSize").toBoolean()) {
        const auto count = attribute.get("count"), itemSize = attribute.get("itemSize");
        return numeric(numeric(count, itemSize, '*'), 4, '*');
    }
    return 0;
}

void addResource(const JSValue& self, const JSValue& resource, const JSValue& type, const JSValue& size, bool record) {
    auto map = self.get("memoryMap");
    auto set = map.get("set");
    auto entry = size;
    if (record) {
        entry = JSValue::object();
        MaterialClassRuntime::own(entry, "size", size);
        MaterialClassRuntime::own(entry, "type", type);
    }
    set.call(map, {resource, entry});
    increment(self.get("memory"), type, 1);
    auto memory = self.get("memory");
    memory.set("total", add(memory.get("total"), size));
    memory = self.get("memory");
    const auto key = add(type, "Size");
    memory.set(key, add(memory.get(key), size));
}

JSValue createAttribute(const JSValue& self, const Args& args, const Args& captures) {
    const auto attribute = arg(args, 0);
    if (!captures.empty()) {
        call(self, "_createAttribute", {attribute, captures[0]});
    } else {
        addResource(self, attribute, arg(args, 1), call(self, "_getAttributeMemorySize", {attribute}), true);
    }
    return {};
}

JSValue createResource(const JSValue& self, const Args& args, const Args& captures) {
    const auto resource = arg(args, 0), type = captures[0];
    if (type.strictEquals("textures")) {
        addResource(self, resource, type, call(self, "_getTextureMemorySize", {resource}), false);
    } else if (type.strictEquals("programs")) {
        addResource(self, resource, type, resource.get("code").get("length"), false);
    } else {
        addResource(self, resource, type, resource.get(type.strictEquals("readbackBuffers") ? "maxByteLength" : "byteLength"), true);
    }
    return {};
}

JSValue destroyResource(const JSValue& self, const Args& args, const Args& captures) {
    const auto resource = arg(args, 0), type = captures[0];
    const auto entry = call(self.get("memoryMap"), "get", {resource});
    const bool attribute = type.strictEquals("attributes");
    const bool deferredSize = attribute || type.strictEquals("uniformBuffers");
    if (deferredSize && !entry.toBoolean()) return {};
    auto size = type.strictEquals("readbackBuffers") ? entry.get("size") : orElse(entry, 0);
    call(self.get("memoryMap"), "delete", {resource});
    auto memory = self.get("memory");
    increment(memory, attribute ? entry.get("type") : type, -1);
    memory = self.get("memory");
    const auto total = memory.get("total");
    memory.set("total", numeric(total, deferredSize ? entry.get("size") : size, '-'));
    memory = self.get("memory");
    const auto key = add(attribute ? entry.get("type") : type, "Size");
    const auto previous = memory.get(key);
    memory.set(key, numeric(previous, deferredSize ? entry.get("size") : size, '-'));
    return {};
}

// Reflection metadata follows the pinned JS source. All method bodies above execute natively.
const std::string& infoSource();
} // namespace

JSValue nativeInfoConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto ctor = cached.lock(); ctor && ctor->isConstructible()) return *ctor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Info");
    auto constructor = JSValue::constructor(construct, {}, "Info", 0);
    const auto& source = infoSource();
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    auto define = [&](const char* name, int arity, JSValue::NativeFunction body, const Args& captures = {}) {
        auto method = JSValue::function(body, captures, name, arity);
        const auto start = source.find(std::string("\r\n\t") + name + "(") + 3;
        const auto end = source.find("\r\n\t}", start) + 4;
        method.setFunctionSourceText(source.substr(start, end - start));
        JSPropertyDescriptor descriptor;
        descriptor.value = method;
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    define("update", 3, update);
    define("reset", 0, reset);
    define("dispose", 0, dispose);
    define("createTexture", 1, createResource, {"textures"});
    define("destroyTexture", 1, destroyResource, {"textures"});
    define("_createAttribute", 2, createAttribute);
    define("createAttribute", 1, createAttribute, {"attributes"});
    define("createIndexAttribute", 1, createAttribute, {"indexAttributes"});
    define("createStorageAttribute", 1, createAttribute, {"storageAttributes"});
    define("createIndirectStorageAttribute", 1, createAttribute, {"indirectStorageAttributes"});
    define("destroyAttribute", 1, destroyResource, {"attributes"});
    define("createReadbackBuffer", 1, createResource, {"readbackBuffers"});
    define("destroyReadbackBuffer", 1, destroyResource, {"readbackBuffers"});
    define("createUniformBuffer", 1, createResource, {"uniformBuffers"});
    define("destroyUniformBuffer", 1, destroyResource, {"uniformBuffers"});
    define("createProgram", 1, createResource, {"programs"});
    define("destroyProgram", 1, destroyResource, {"programs"});
    define("_getTextureMemorySize", 1, textureSize);
    define("_getAttributeMemorySize", 1, attributeSize);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

namespace {
const std::string& infoSource() {
    static const std::string source =
        "class Info {\r\n\r\n\t/**\r\n\t * Constructs a new info component.\r\n\t */\r\n\tconstructor() {\r\n\r\n\t\t/**\r\n"
        "\t\t * Whether frame related metrics should automatically\r\n\t\t * be resetted or not. This property should be set to `false`\r\n\t\t * by apps which manage their own animation loop. They must\r\n\t\t * then call `renderer.info.reset()` once per frame manually.\r\n\t\t *\r\n\t\t * @type {boolean}\r\n\t\t * @default true\r\n\t\t */\r\n"
        "\t\tthis.autoReset = true;\r\n\r\n\t\t/**\r\n\t\t * The current frame ID. This ID is managed\r\n\t\t * by `NodeFrame`.\r\n\t\t *\r\n\t\t * @type {number}\r\n\t\t * @readonly\r\n"
        "\t\t * @default 0\r\n\t\t */\r\n\t\tthis.frame = 0;\r\n\r\n\t\t/**\r\n\t\t * The number of render calls since the\r\n\t\t * app has been started.\r\n\t\t *\r\n"
        "\t\t * @type {number}\r\n\t\t * @readonly\r\n\t\t * @default 0\r\n\t\t */\r\n\t\tthis.calls = 0;\r\n\r\n\t\t/**\r\n\t\t * Render related metrics.\r\n"
        "\t\t *\r\n\t\t * @type {Object}\r\n\t\t * @readonly\r\n\t\t * @property {number} calls - The number of render calls since the app has been started.\r\n\t\t * @property {number} frameCalls - The number of render calls of the current frame.\r\n\t\t * @property {number} drawCalls - The number of draw calls of the current frame.\r\n\t\t * @property {number} triangles - The number of rendered triangle primitives of the current frame.\r\n\t\t * @property {number} points - The number of rendered point primitives of the current frame.\r\n"
        "\t\t * @property {number} lines - The number of rendered line primitives of the current frame.\r\n\t\t * @property {number} timestamp - The timestamp of the frame.\r\n\t\t */\r\n\t\tthis.render = {\r\n\t\t\tcalls: 0,\r\n\t\t\tframeCalls: 0,\r\n\t\t\tdrawCalls: 0,\r\n\t\t\ttriangles: 0,\r\n"
        "\t\t\tpoints: 0,\r\n\t\t\tlines: 0,\r\n\t\t\ttimestamp: 0,\r\n\t\t};\r\n\r\n\t\t/**\r\n\t\t * Compute related metrics.\r\n\t\t *\r\n"
        "\t\t * @type {Object}\r\n\t\t * @readonly\r\n\t\t * @property {number} calls - The number of compute calls since the app has been started.\r\n\t\t * @property {number} frameCalls - The number of compute calls of the current frame.\r\n\t\t * @property {number} timestamp - The timestamp of the frame when using `renderer.computeAsync()`.\r\n\t\t */\r\n\t\tthis.compute = {\r\n\t\t\tcalls: 0,\r\n"
        "\t\t\tframeCalls: 0,\r\n\t\t\ttimestamp: 0\r\n\t\t};\r\n\r\n\t\t/**\r\n\t\t * Memory related metrics.\r\n\t\t *\r\n\t\t * @type {Object}\r\n"
        "\t\t * @readonly\r\n\t\t * @property {number} attributes - The number of active attributes.\r\n\t\t * @property {number} attributesSize - The memory size of active attributes in bytes.\r\n\t\t * @property {number} geometries - The number of active geometries.\r\n\t\t * @property {number} indexAttributes - The number of active index attributes.\r\n\t\t * @property {number} indexAttributesSize - The memory size of active index attributes in bytes.\r\n\t\t * @property {number} indirectStorageAttributes - The number of active indirect storage attributes.\r\n\t\t * @property {number} indirectStorageAttributesSize - The memory size of active indirect storage attributes in bytes.\r\n"
        "\t\t * @property {number} programs - The number of active programs.\r\n\t\t * @property {number} programsSize - The memory size of active programs in bytes.\r\n\t\t * @property {number} readbackBuffers - The number of active readback buffers.\r\n\t\t * @property {number} readbackBuffersSize - The memory size of active readback buffers in bytes.\r\n\t\t * @property {number} renderTargets - The number of active renderTargets.\r\n\t\t * @property {number} storageAttributes - The number of active storage attributes.\r\n\t\t * @property {number} storageAttributesSize - The memory size of active storage attributes in bytes.\r\n\t\t * @property {number} textures - The number of active textures.\r\n"
        "\t\t * @property {number} texturesSize - The memory size of active textures in bytes.\r\n\t\t * @property {number} uniformBuffers - The number of active uniform buffers.\r\n\t\t * @property {number} uniformBuffersSize - The memory size of active uniform buffers in bytes.\r\n\t\t * @property {number} total - The total memory size in bytes.\r\n\t\t */\r\n\t\tthis.memory = {\r\n\t\t\tattributes: 0,\r\n\t\t\tattributesSize: 0,\r\n"
        "\t\t\tgeometries: 0,\r\n\t\t\tindexAttributes: 0,\r\n\t\t\tindexAttributesSize: 0,\r\n\t\t\tindirectStorageAttributes: 0,\r\n\t\t\tindirectStorageAttributesSize: 0,\r\n\t\t\tprograms: 0,\r\n\t\t\tprogramsSize: 0,\r\n\t\t\treadbackBuffers: 0,\r\n"
        "\t\t\treadbackBuffersSize: 0,\r\n\t\t\trenderTargets: 0,\r\n\t\t\tstorageAttributes: 0,\r\n\t\t\tstorageAttributesSize: 0,\r\n\t\t\ttextures: 0,\r\n\t\t\ttexturesSize: 0,\r\n\t\t\tuniformBuffers: 0,\r\n\t\t\tuniformBuffersSize: 0,\r\n"
        "\t\t\ttotal: 0\r\n\t\t};\r\n\r\n\t\t/**\r\n\t\t * Map for storing calculated byte sizes of tracked objects.\r\n\t\t *\r\n\t\t * @type {WeakMap<Object, number>}\r\n\t\t * @private\r\n"
        "\t\t */\r\n\t\tthis.memoryMap = new WeakMap();\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * This method should be executed per draw call and updates the corresponding metrics.\r\n\t *\r\n"
        "\t * @param {Object3D} object - The 3D object that is going to be rendered.\r\n\t * @param {number} count - The vertex or index count.\r\n\t * @param {number} instanceCount - The instance count.\r\n\t */\r\n\tupdate( object, count, instanceCount ) {\r\n\r\n\t\tthis.render.drawCalls ++;\r\n\r\n"
        "\t\tif ( object.isMesh || object.isSprite ) {\r\n\r\n\t\t\tthis.render.triangles += instanceCount * ( count / 3 );\r\n\r\n\t\t} else if ( object.isPoints ) {\r\n\r\n\t\t\tthis.render.points += instanceCount * count;\r\n\r\n"
        "\t\t} else if ( object.isLineSegments ) {\r\n\r\n\t\t\tthis.render.lines += instanceCount * ( count / 2 );\r\n\r\n\t\t} else if ( object.isLine ) {\r\n\r\n\t\t\tthis.render.lines += instanceCount * ( count - 1 );\r\n\r\n"
        "\t\t} else {\r\n\r\n\t\t\terror( 'WebGPUInfo: Unknown object type.' );\r\n\r\n\t\t}\r\n\r\n\t}\r\n\r\n"
        "\t/**\r\n\t * Resets frame related metrics.\r\n\t */\r\n\treset() {\r\n\r\n\t\tthis.render.drawCalls = 0;\r\n\t\tthis.render.frameCalls = 0;\r\n\t\tthis.compute.frameCalls = 0;\r\n"
        "\r\n\t\tthis.render.triangles = 0;\r\n\t\tthis.render.points = 0;\r\n\t\tthis.render.lines = 0;\r\n\r\n\r\n\t}\r\n\r\n"
        "\t/**\r\n\t * Performs a complete reset of the object.\r\n\t */\r\n\tdispose() {\r\n\r\n\t\tthis.reset();\r\n\r\n\t\tthis.calls = 0;\r\n"
        "\r\n\t\tthis.render.calls = 0;\r\n\t\tthis.compute.calls = 0;\r\n\r\n\t\tthis.render.timestamp = 0;\r\n\t\tthis.compute.timestamp = 0;\r\n\r\n\t\tfor ( const prop in this.memory ) {\r\n"
        "\r\n\t\t\tthis.memory[ prop ] = 0;\r\n\r\n\t\t}\r\n\r\n\t\tthis.memoryMap = new WeakMap();\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Tracks texture memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {Texture} texture\r\n\t */\r\n\tcreateTexture( texture ) {\r\n\r\n"
        "\t\tconst size = this._getTextureMemorySize( texture );\r\n\t\tthis.memoryMap.set( texture, size );\r\n\r\n\t\tthis.memory.textures ++;\r\n\t\tthis.memory.total += size;\r\n\t\tthis.memory.texturesSize += size;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Tracks texture memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {Texture} texture\r\n\t */\r\n\tdestroyTexture( texture ) {\r\n\r\n"
        "\t\tconst size = this.memoryMap.get( texture ) || 0;\r\n\t\tthis.memoryMap.delete( texture );\r\n\r\n\t\tthis.memory.textures --;\r\n\t\tthis.memory.total -= size;\r\n\t\tthis.memory.texturesSize -= size;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Tracks attribute memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {BufferAttribute} attribute\r\n\t * @param {string} type - type of attribute\r\n\t * @private\r\n\t */\r\n"
        "\t_createAttribute( attribute, type ) {\r\n\r\n\t\tconst size = this._getAttributeMemorySize( attribute );\r\n\t\tthis.memoryMap.set( attribute, { size, type } );\r\n\r\n\t\tthis.memory[ type ] ++;\r\n\t\tthis.memory.total += size;\r\n\t\tthis.memory[ type + 'Size' ] += size;\r\n"
        "\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks a regular attribute memory explicitly.\r\n\t *\r\n\t * @param {BufferAttribute} attribute - The attribute to track.\r\n\t */\r\n"
        "\tcreateAttribute( attribute ) {\r\n\r\n\t\tthis._createAttribute( attribute, 'attributes' );\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks an index attribute memory explicitly.\r\n"
        "\t *\r\n\t * @param {BufferAttribute} attribute - The index attribute to track.\r\n\t */\r\n\tcreateIndexAttribute( attribute ) {\r\n\r\n\t\tthis._createAttribute( attribute, 'indexAttributes' );\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Tracks a storage attribute memory explicitly.\r\n\t *\r\n\t * @param {BufferAttribute} attribute - The storage attribute to track.\r\n\t */\r\n\tcreateStorageAttribute( attribute ) {\r\n\r\n"
        "\t\tthis._createAttribute( attribute, 'storageAttributes' );\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks an indirect storage attribute memory explicitly.\r\n\t *\r\n\t * @param {BufferAttribute} attribute - The indirect storage attribute to track.\r\n"
        "\t */\r\n\tcreateIndirectStorageAttribute( attribute ) {\r\n\r\n\t\tthis._createAttribute( attribute, 'indirectStorageAttributes' );\r\n\r\n\t}\r\n\r\n\t/**\r\n"
        "\t * Tracks attribute memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {BufferAttribute} attribute\r\n\t */\r\n\tdestroyAttribute( attribute ) {\r\n\r\n\t\tconst data = this.memoryMap.get( attribute );\r\n\r\n"
        "\t\tif ( data ) {\r\n\r\n\t\t\tthis.memoryMap.delete( attribute );\r\n\r\n\t\t\tthis.memory[ data.type ] --;\r\n\t\t\tthis.memory.total -= data.size;\r\n\t\t\tthis.memory[ data.type + 'Size' ] -= data.size;\r\n\r\n"
        "\t\t}\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks a readback buffer memory explicitly.\r\n\t *\r\n\t * @param {ReadbackBuffer} readbackBuffer - The readback buffer to track.\r\n"
        "\t */\r\n\tcreateReadbackBuffer( readbackBuffer ) {\r\n\r\n\t\tconst maxByteLength = readbackBuffer.maxByteLength;\r\n\t\tthis.memoryMap.set( readbackBuffer, { size: maxByteLength, type: 'readbackBuffers' } );\r\n\r\n\t\tthis.memory.readbackBuffers ++;\r\n\t\tthis.memory.total += maxByteLength;\r\n"
        "\t\tthis.memory.readbackBuffersSize += maxByteLength;\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks a readback buffer memory explicitly.\r\n\t *\r\n\t * @param {ReadbackBuffer} readbackBuffer - The readback buffer to track.\r\n"
        "\t */\r\n\tdestroyReadbackBuffer( readbackBuffer ) {\r\n\r\n\t\tconst { size } = this.memoryMap.get( readbackBuffer );\r\n\t\tthis.memoryMap.delete( readbackBuffer );\r\n\r\n\t\tthis.memory.readbackBuffers --;\r\n\t\tthis.memory.total -= size;\r\n"
        "\t\tthis.memory.readbackBuffersSize -= size;\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks a uniform buffer memory explicitly.\r\n\t *\r\n\t * @param {UniformBuffer} uniformBuffer - The uniform buffer to track.\r\n"
        "\t */\r\n\tcreateUniformBuffer( uniformBuffer ) {\r\n\r\n\t\tconst size = uniformBuffer.byteLength;\r\n\t\tthis.memoryMap.set( uniformBuffer, { size, type: 'uniformBuffers' } );\r\n\r\n\t\tthis.memory.uniformBuffers ++;\r\n\t\tthis.memory.total += size;\r\n"
        "\t\tthis.memory.uniformBuffersSize += size;\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Tracks a uniform buffer memory explicitly.\r\n\t *\r\n\t * @param {UniformBuffer} uniformBuffer - The uniform buffer to track.\r\n"
        "\t */\r\n\tdestroyUniformBuffer( uniformBuffer ) {\r\n\r\n\t\tconst data = this.memoryMap.get( uniformBuffer );\r\n\r\n\t\tif ( data ) {\r\n\r\n\t\t\tthis.memoryMap.delete( uniformBuffer );\r\n"
        "\r\n\t\t\tthis.memory.uniformBuffers --;\r\n\t\t\tthis.memory.total -= data.size;\r\n\t\t\tthis.memory.uniformBuffersSize -= data.size;\r\n\r\n\t\t}\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Tracks program memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {ProgrammableStage} program - The program to track.\r\n\t */\r\n\tcreateProgram( program ) {\r\n\r\n"
        "\t\tconst size = program.code.length; // Approx size\r\n\r\n\t\tthis.memoryMap.set( program, size );\r\n\r\n\t\tthis.memory.programs ++;\r\n\t\tthis.memory.total += size;\r\n\t\tthis.memory.programsSize += size;\r\n\r\n"
        "\t}\r\n\r\n\t/**\r\n\t * Tracks program memory explicitly, updating counts and byte tracking.\r\n\t *\r\n\t * @param {Object} program - The program to track.\r\n\t */\r\n\tdestroyProgram( program ) {\r\n"
        "\r\n\t\tconst size = this.memoryMap.get( program ) || 0;\r\n\t\tthis.memoryMap.delete( program );\r\n\r\n\t\tthis.memory.programs --;\r\n\t\tthis.memory.total -= size;\r\n\t\tthis.memory.programsSize -= size;\r\n\r\n"
        "\t}\r\n\r\n\t/**\r\n\t * Calculates the memory size of a texture in bytes.\r\n\t *\r\n\t * @param {Texture} texture - The texture to calculate the size for.\r\n\t * @return {number} The calculated size in bytes.\r\n\t * @private\r\n"
        "\t */\r\n\t_getTextureMemorySize( texture ) {\r\n\r\n\t\tif ( texture.isCompressedTexture ) {\r\n\r\n\t\t\treturn 1; // Fallback estimate since exact format decompressed isn't readily available without format maps\r\n\r\n\t\t}\r\n"
        "\r\n\t\tlet bytesPerChannel = 1;\r\n\r\n\t\tif ( texture.type === ByteType || texture.type === UnsignedByteType ) bytesPerChannel = 1;\r\n\t\telse if ( texture.type === ShortType || texture.type === UnsignedShortType || texture.type === HalfFloatType ) bytesPerChannel = 2;\r\n\t\telse if ( texture.type === IntType || texture.type === UnsignedIntType || texture.type === FloatType ) bytesPerChannel = 4;\r\n\r\n\t\tlet channels = 4; // RGBA default\r\n"
        "\r\n\t\tif ( texture.format === AlphaFormat || texture.format === RedFormat || texture.format === RedIntegerFormat || texture.format === DepthFormat || texture.format === DepthStencilFormat ) channels = 1;\r\n\t\telse if ( texture.format === RGFormat || texture.format === RGIntegerFormat ) channels = 2;\r\n\t\telse if ( texture.format === RGBFormat || texture.format === RGBIntegerFormat ) channels = 3;\r\n\r\n\t\tlet bytesPerPixel = bytesPerChannel * channels;\r\n\r\n\t\t// Packed overrides\r\n"
        "\t\tif ( texture.type === UnsignedShort4444Type || texture.type === UnsignedShort5551Type ) bytesPerPixel = 2;\r\n\t\telse if ( texture.type === UnsignedInt248Type || texture.type === UnsignedInt5999Type || texture.type === UnsignedInt101111Type ) bytesPerPixel = 4;\r\n\r\n\t\tconst width = texture.width || 1;\r\n\t\tconst height = texture.height || 1;\r\n\t\tconst depth = texture.isCubeTexture ? 6 : ( texture.depth || 1 );\r\n\r\n\t\tlet size = width * height * depth * bytesPerPixel;\r\n"
        "\t\tconst mipmaps = texture.mipmaps;\r\n\r\n\t\tif ( mipmaps && mipmaps.length > 0 ) {\r\n\r\n\t\t\tlet mipmapSize = 0;\r\n\t\t\tfor ( let i = 0; i < mipmaps.length; i ++ ) {\r\n\r\n\t\t\t\tconst mipmap = mipmaps[ i ];\r\n"
        "\t\t\t\tif ( mipmap.data ) {\r\n\r\n\t\t\t\t\tmipmapSize += mipmap.data.byteLength;\r\n\r\n\t\t\t\t} else {\r\n\r\n\t\t\t\t\tconst mipWidth = mipmap.width || Math.max( 1, width >> i );\r\n\t\t\t\t\tconst mipHeight = mipmap.height || Math.max( 1, height >> i );\r\n"
        "\t\t\t\t\tmipmapSize += mipWidth * mipHeight * depth * bytesPerPixel;\r\n\r\n\t\t\t\t}\r\n\r\n\t\t\t}\r\n\r\n\t\t\tsize += mipmapSize;\r\n\r\n"
        "\t\t} else if ( texture.generateMipmaps ) {\r\n\r\n\t\t\tsize = size * 1.333; // MiP chain approximation\r\n\r\n\t\t}\r\n\r\n\t\treturn Math.round( size );\r\n\r\n"
        "\t}\r\n\r\n\t/**\r\n\t * Calculates the memory size of an attribute in bytes.\r\n\t *\r\n\t * @param {BufferAttribute} attribute - The attribute to calculate the size for.\r\n\t * @return {number} The calculated size in bytes.\r\n\t * @private\r\n"
        "\t */\r\n\t_getAttributeMemorySize( attribute ) {\r\n\r\n\t\tif ( attribute.isInterleavedBufferAttribute ) attribute = attribute.data;\r\n\r\n\t\tif ( attribute.array ) {\r\n\r\n\t\t\treturn attribute.array.byteLength;\r\n"
        "\r\n\t\t} else if ( attribute.count && attribute.itemSize ) {\r\n\r\n\t\t\treturn attribute.count * attribute.itemSize * 4; // Assume Float32\r\n\r\n\t\t}\r\n\r\n\t\treturn 0;\r\n"
        "\r\n\t}\r\n\r\n}";
    return source;
}
} // namespace
