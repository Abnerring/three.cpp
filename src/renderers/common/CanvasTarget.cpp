#include "renderers/common/CanvasTarget.h"

#include "core/EventDispatcher.h"
#include "core/JSGlobal.h"
#include "core/JSModuleObject.h"
#include "math/Vector4.h"
#include "textures/DepthTexture.h"
#include "textures/FramebufferTexture.h"

namespace {
using Args = std::vector<JSValue>;

const std::string& classSource();

JSValue argument(const Args& args, size_t index, const JSValue& fallback = {}) {
    return index < args.size() && !args[index].isUndefined() ? args[index] : fallback;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures.front().get("constructor").getPrototype();
    auto self = base.construct({}, newTarget);
    self.set("domElement", argument(args, 0));
    self.set("_pixelRatio", 1);
    self.set("_width", self.get("domElement").get("width"));
    self.set("_height", self.get("domElement").get("height"));
    const auto vector4 = nativeVector4Constructor();
    self.set("_viewport", vector4.construct({0, 0, self.get("_width"), self.get("_height")}));
    self.set("_scissor", vector4.construct({0, 0, self.get("_width"), self.get("_height")}));
    self.set("_scissorTest", false);
    self.set("colorTexture", nativeFramebufferTextureConstructor().construct());
    self.set("depthTexture", nativeDepthTextureConstructor().construct());
    return self;
}

JSValue getPixelRatio(const JSValue& self, const Args&, const Args&) {
    return self.get("_pixelRatio");
}

double physicalSize(const JSValue& logicalSize, const JSValue& pixelRatio) {
    const double logical = logicalSize.toNumber();
    return logical * pixelRatio.toNumber();
}

JSValue getDrawingBufferSize(const JSValue& self, const Args& args, const Args&) {
    const auto target = argument(args, 0);
    const auto set = target.get("set");
    const auto width = self.get("_width");
    const double x = physicalSize(width, self.get("_pixelRatio"));
    const auto height = self.get("_height");
    const double y = physicalSize(height, self.get("_pixelRatio"));
    const auto result = set.call(target, {x, y});
    return result.get("floor").call(result);
}

JSValue getSize(const JSValue& self, const Args& args, const Args&) {
    const auto target = argument(args, 0);
    return target.get("set").call(target, {self.get("_width"), self.get("_height")});
}

JSValue setPixelRatio(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    const auto ratio = argument(args, 0, 1);
    if (self.get("_pixelRatio").strictEquals(ratio)) return {};
    self.set("_pixelRatio", ratio);
    self.get("setSize").call(self, {self.get("_width"), self.get("_height"), false});
    return {};
}

bool presenting(const JSValue& self) {
    return self.get("xr").toBoolean() && self.get("xr").get("isPresenting").toBoolean();
}

// The DOM setters and Math.floor can be supplied by the host. Resolve each on its turn.
void resizeDimension(const JSValue& self, const char* name, const JSValue& size, const JSValue* ratio) {
    auto canvas = self.get("domElement");
    const auto math = nativeGlobalBinding("Math");
    const auto floor = math.get("floor");
    canvas.set(name, floor.call(math, {physicalSize(size, ratio ? *ratio : self.get("_pixelRatio"))}));
}

void finishResize(const JSValue& self, const JSValue& width, const JSValue& height) {
    self.get("setViewport").call(self, {0, 0, width, height});
    self.get("_dispatchResize").call(self);
}

JSValue setDrawingBufferSize(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    if (presenting(self)) return {};
    const auto width = argument(args, 0);
    const auto height = argument(args, 1);
    const auto ratio = argument(args, 2);
    self.set("_width", width);
    self.set("_height", height);
    self.set("_pixelRatio", ratio);
    resizeDimension(self, "width", width, &ratio);
    resizeDimension(self, "height", height, &ratio);
    finishResize(self, width, height);
    return {};
}

JSValue setSize(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    if (presenting(self)) return {};
    const auto width = argument(args, 0);
    const auto height = argument(args, 1);
    self.set("_width", width);
    self.set("_height", height);
    resizeDimension(self, "width", width, nullptr);
    resizeDimension(self, "height", height, nullptr);
    if (argument(args, 2, true).strictEquals(true)) {
        self.get("domElement").get("style").set("width", width.toPrimitive().toString() + "px");
        self.get("domElement").get("style").set("height", height.toPrimitive().toString() + "px");
    }
    finishResize(self, width, height);
    return {};
}

JSValue getScissor(const JSValue& self, const Args& args, const Args&) {
    auto target = argument(args, 0);
    const auto scissor = self.get("_scissor");
    for (const char* field : {"x", "y", "width", "height"}) target.set(field, scissor.get(field));
    return target;
}

void setRectangle(const JSValue& rectangle, const Args& args) {
    const auto x = argument(args, 0);
    if (x.get("isVector4").toBoolean()) {
        rectangle.get("copy").call(rectangle, {x});
    } else {
        rectangle.get("set").call(rectangle, {x, argument(args, 1), argument(args, 2), argument(args, 3)});
    }
}

JSValue setScissor(const JSValue& self, const Args& args, const Args&) {
    setRectangle(self.get("_scissor"), args);
    return {};
}

JSValue getScissorTest(const JSValue& self, const Args&, const Args&) {
    return self.get("_scissorTest");
}

JSValue setScissorTest(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    self.set("_scissorTest", argument(args, 0));
    return {};
}

JSValue getViewport(const JSValue& self, const Args& args, const Args&) {
    const auto target = argument(args, 0);
    return target.get("copy").call(target, {self.get("_viewport")});
}

JSValue setViewport(const JSValue& self, const Args& args, const Args&) {
    auto viewport = self.get("_viewport");
    setRectangle(viewport, args);
    viewport.set("minDepth", argument(args, 4, 0));
    viewport.set("maxDepth", argument(args, 5, 1));
    return {};
}

void dispatch(const JSValue& self, const char* type) {
    const auto dispatchEvent = self.get("dispatchEvent");
    auto event = JSValue::object();
    JSPropertyDescriptor field;
    field.value = type;
    field.writable = field.configurable = field.enumerable = true;
    event.defineProperty("type", field);
    dispatchEvent.call(self, {event});
}

JSValue dispatchResize(const JSValue& self, const Args&, const Args&) {
    dispatch(self, "resize");
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    dispatch(self, "dispose");
    return {};
}

struct Method {
    const char* name;
    int length;
    JSValue::NativeFunction body;
};

constexpr Method methods[] = {
    {"getPixelRatio", 0, getPixelRatio}, {"getDrawingBufferSize", 1, getDrawingBufferSize},
    {"getSize", 1, getSize}, {"setPixelRatio", 0, setPixelRatio},
    {"setDrawingBufferSize", 3, setDrawingBufferSize}, {"setSize", 2, setSize},
    {"getScissor", 1, getScissor}, {"setScissor", 4, setScissor},
    {"getScissorTest", 0, getScissorTest}, {"setScissorTest", 1, setScissorTest},
    {"getViewport", 1, getViewport}, {"setViewport", 4, setViewport},
    {"_dispatchResize", 0, dispatchResize}, {"dispose", 0, dispose}
};
} // namespace

JSValue nativeCanvasTargetConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "CanvasTarget");

    const auto base = EventDispatcher::runtimeConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {holder}, "CanvasTarget", 1);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    const auto& source = classSource();
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    for (const auto& method : methods) {
        auto function = JSValue::function(method.body, {}, method.name, method.length);
        const auto start = source.find(std::string("\n\t") + method.name + "(") + 2;
        const auto end = source.find("\n\t}", start) + 3;
        function.setFunctionSourceText(source.substr(start, end - start));
        JSPropertyDescriptor descriptor;
        descriptor.value = function;
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(method.name, descriptor);
    }
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

namespace {
// Function.prototype.toString exposes the class text from the pinned upstream source.
const std::string& classSource() {
    static const std::string source =
        "class CanvasTarget extends EventDispatcher {\r\n\r\n\t/**\r\n\t * Constructs a new CanvasTarget.\r\n\t *\r\n\t * @param {HTMLCanvasElement|OffscreenCanvas} domElement - The canvas element to render to.\r\n\t */\r\n\tconstructor( domElement ) {\r\n\r\n\t\tsuper();\r\n\r\n\t\t/**\r\n\t\t * A reference to the canvas element the renderer is drawing to.\r\n\t\t * This value of this property will automatically be created by\r\n\t\t * the renderer.\r\n\t\t *\r\n\t\t * @type {HTMLCanvasElement|OffscreenCanvas}\r\n\t\t */\r\n\t\tthis.domElement = domElement;\r\n\r\n\t\t/**\r\n\t\t * The renderer's pixel ratio.\r\n\t\t *\r\n\t\t * @private\r\n\t\t * @type {number}\r\n\t\t * @default 1\r\n\t\t */\r\n"
        "\t\tthis._pixelRatio = 1;\r\n\r\n\t\t/**\r\n\t\t * The width of the renderer's default framebuffer in logical pixel unit.\r\n\t\t *\r\n\t\t * @private\r\n\t\t * @type {number}\r\n\t\t */\r\n\t\tthis._width = this.domElement.width;\r\n\r\n\t\t/**\r\n\t\t * The height of the renderer's default framebuffer in logical pixel unit.\r\n\t\t *\r\n\t\t * @private\r\n\t\t * @type {number}\r\n\t\t */\r\n\t\tthis._height = this.domElement.height;\r\n\r\n\t\t/**\r\n\t\t * The viewport of the renderer in logical pixel unit.\r\n\t\t *\r\n\t\t * @private\r\n\t\t * @type {Vector4}\r\n\t\t */\r\n\t\tthis._viewport = new Vector4( 0, 0, this._width, this._height );\r\n\r\n\t\t/**\r\n\t\t * The scissor rectangle of the renderer in logical pixel unit.\r\n"
        "\t\t *\r\n\t\t * @private\r\n\t\t * @type {Vector4}\r\n\t\t */\r\n\t\tthis._scissor = new Vector4( 0, 0, this._width, this._height );\r\n\r\n\t\t/**\r\n\t\t * Whether the scissor test should be enabled or not.\r\n\t\t *\r\n\t\t * @private\r\n\t\t * @type {boolean}\r\n\t\t */\r\n\t\tthis._scissorTest = false;\r\n\r\n\t\t/**\r\n\t\t * The color texture of the default framebuffer.\r\n\t\t *\r\n\t\t * @type {FramebufferTexture}\r\n\t\t */\r\n\t\tthis.colorTexture = new FramebufferTexture();\r\n\r\n\t\t/**\r\n\t\t * The depth texture of the default framebuffer.\r\n\t\t *\r\n\t\t * @type {DepthTexture}\r\n\t\t */\r\n\t\tthis.depthTexture = new DepthTexture();\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the pixel ratio.\r\n\t *\r\n\t * @return {number} The pixel ratio.\r\n\t */\r\n\tgetPixelRatio() {\r\n\r\n\t\treturn this._pixelRatio;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the drawing buffer size in physical pixels. This method honors the pixel ratio.\r\n\t *\r\n\t * @param {Vector2} target - The method writes the result in this target object.\r\n\t * @return {Vector2} The drawing buffer size.\r\n\t */\r\n\tgetDrawingBufferSize( target ) {\r\n\r\n\t\treturn target.set( this._width * this._pixelRatio, this._height * this._pixelRatio ).floor();\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the renderer's size in logical pixels. This method does not honor the pixel ratio.\r\n\t *\r\n\t * @param {Vector2} target - The method writes the result in this target object.\r\n\t * @return {Vector2} The renderer's size in logical pixels.\r\n\t */\r\n\tgetSize( target ) {\r\n\r\n\t\treturn target.set( this._width, this._height );\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Sets the given pixel ratio and resizes the canvas if necessary.\r\n\t *\r\n\t * @param {number} [value=1] - The pixel ratio.\r\n\t */\r\n\tsetPixelRatio( value = 1 ) {\r\n\r\n\t\tif ( this._pixelRatio === value ) return;\r\n\r\n\t\tthis._pixelRatio = value;\r\n\r\n\t\tthis.setSize( this._width, this._height, false );\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * This method allows to define the drawing buffer size by specifying\r\n\t * width, height and pixel ratio all at once. The size of the drawing\r\n\t * buffer is computed with this formula:\r\n\t * ```js\r\n\t * size.x = width * pixelRatio;\r\n\t * size.y = height * pixelRatio;\r\n\t * ```\r\n\t *\r\n\t * @param {number} width - The width in logical pixels.\r\n\t * @param {number} height - The height in logical pixels.\r\n\t * @param {number} pixelRatio - The pixel ratio.\r\n\t */\r\n\tsetDrawingBufferSize( width, height, pixelRatio ) {\r\n\r\n\t\t// Renderer can't be resized while presenting in XR.\r\n\t\tif ( this.xr && this.xr.isPresenting ) return;\r\n"
        "\r\n\t\tthis._width = width;\r\n\t\tthis._height = height;\r\n\r\n\t\tthis._pixelRatio = pixelRatio;\r\n\r\n\t\tthis.domElement.width = Math.floor( width * pixelRatio );\r\n\t\tthis.domElement.height = Math.floor( height * pixelRatio );\r\n\r\n\t\tthis.setViewport( 0, 0, width, height );\r\n\r\n\t\tthis._dispatchResize();\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Sets the size of the renderer.\r\n\t *\r\n\t * @param {number} width - The width in logical pixels.\r\n\t * @param {number} height - The height in logical pixels.\r\n\t * @param {boolean} [updateStyle=true] - Whether to update the `style` attribute of the canvas or not.\r\n\t */\r\n\tsetSize( width, height, updateStyle = true ) {\r\n\r\n\t\t// Renderer can't be resized while presenting in XR.\r\n\t\tif ( this.xr && this.xr.isPresenting ) return;\r\n\r\n\t\tthis._width = width;\r\n\t\tthis._height = height;\r\n\r\n\t\tthis.domElement.width = Math.floor( width * this._pixelRatio );\r\n\t\tthis.domElement.height = Math.floor( height * this._pixelRatio );\r\n"
        "\r\n\t\tif ( updateStyle === true ) {\r\n\r\n\t\t\tthis.domElement.style.width = width + 'px';\r\n\t\t\tthis.domElement.style.height = height + 'px';\r\n\r\n\t\t}\r\n\r\n\t\tthis.setViewport( 0, 0, width, height );\r\n\r\n\t\tthis._dispatchResize();\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the scissor rectangle.\r\n\t *\r\n\t * @param {Vector4} target - The method writes the result in this target object.\r\n\t * @return {Vector4} The scissor rectangle.\r\n\t */\r\n\tgetScissor( target ) {\r\n\r\n\t\tconst scissor = this._scissor;\r\n\r\n\t\ttarget.x = scissor.x;\r\n\t\ttarget.y = scissor.y;\r\n\t\ttarget.width = scissor.width;\r\n\t\ttarget.height = scissor.height;\r\n\r\n\t\treturn target;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Defines the scissor rectangle.\r\n\t *\r\n\t * @param {number | Vector4} x - The horizontal coordinate for the lower left corner of the box in logical pixel unit.\r\n\t * Instead of passing four arguments, the method also works with a single four-dimensional vector.\r\n\t * @param {number} y - The vertical coordinate for the lower left corner of the box in logical pixel unit.\r\n\t * @param {number} width - The width of the scissor box in logical pixel unit.\r\n\t * @param {number} height - The height of the scissor box in logical pixel unit.\r\n\t */\r\n\tsetScissor( x, y, width, height ) {\r\n\r\n\t\tconst scissor = this._scissor;\r\n"
        "\r\n\t\tif ( x.isVector4 ) {\r\n\r\n\t\t\tscissor.copy( x );\r\n\r\n\t\t} else {\r\n\r\n\t\t\tscissor.set( x, y, width, height );\r\n\r\n\t\t}\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the scissor test value.\r\n\t *\r\n\t * @return {boolean} Whether the scissor test should be enabled or not.\r\n\t */\r\n\tgetScissorTest() {\r\n\r\n\t\treturn this._scissorTest;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Defines the scissor test.\r\n\t *\r\n\t * @param {boolean} boolean - Whether the scissor test should be enabled or not.\r\n\t */\r\n\tsetScissorTest( boolean ) {\r\n\r\n\t\tthis._scissorTest = boolean;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the viewport definition.\r\n\t *\r\n\t * @param {Vector4} target - The method writes the result in this target object.\r\n\t * @return {Vector4} The viewport definition.\r\n\t */\r\n\tgetViewport( target ) {\r\n\r\n\t\treturn target.copy( this._viewport );\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Defines the viewport.\r\n\t *\r\n\t * @param {number | Vector4} x - The horizontal coordinate for the lower left corner of the viewport origin in logical pixel unit.\r\n\t * @param {number} y - The vertical coordinate for the lower left corner of the viewport origin  in logical pixel unit.\r\n\t * @param {number} width - The width of the viewport in logical pixel unit.\r\n\t * @param {number} height - The height of the viewport in logical pixel unit.\r\n\t * @param {number} minDepth - The minimum depth value of the viewport. WebGPU only.\r\n\t * @param {number} maxDepth - The maximum depth value of the viewport. WebGPU only.\r\n"
        "\t */\r\n\tsetViewport( x, y, width, height, minDepth = 0, maxDepth = 1 ) {\r\n\r\n\t\tconst viewport = this._viewport;\r\n\r\n\t\tif ( x.isVector4 ) {\r\n\r\n\t\t\tviewport.copy( x );\r\n\r\n\t\t} else {\r\n\r\n\t\t\tviewport.set( x, y, width, height );\r\n\r\n\t\t}\r\n\r\n\t\tviewport.minDepth = minDepth;\r\n\t\tviewport.maxDepth = maxDepth;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Dispatches the resize event.\r\n\t *\r\n\t * @private\r\n\t */\r\n\t_dispatchResize() {\r\n\r\n\t\tthis.dispatchEvent( { type: 'resize' } );\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Frees the GPU-related resources allocated by this instance. Call this\r\n\t * method whenever this instance is no longer used in your app.\r\n\t *\r\n\t * @fires RenderTarget#dispose\r\n\t */\r\n\tdispose() {\r\n\r\n\t\tthis.dispatchEvent( { type: 'dispose' } );\r\n\r\n\t}\r\n"
        "\r\n}";
    return source;
}
} // namespace
