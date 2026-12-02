// Port of src/renderers/common/Animation.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/common/Animation.h"

#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSModuleObject.h"

namespace {
using Args = std::vector<JSValue>;
constexpr auto requestsSlot = "Animation.rendererRequests";

const std::string& classSource();

JSValue arg(const Args& args, unsigned i) {
    return i < args.size() ? args[i] : JSValue{};
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

void cancelOnTeardown(const JSValue& provider, const JSValue& id) {
    try { call(provider, "cancelAnimationFrame", {id}); }
    catch (...) { /* Other providers must still receive their cancellations. */ }
}

bool closed(const JSValue& table) {
    return table.getInternalSlot("closed").toBoolean();
}

// Each start has its own update closure and at most one scheduled delivery.
// Record the provider before calling it: a custom provider can deliver the
// callback synchronously or destroy the renderer before returning its handle.
bool scheduleNext(JSValue animation, const JSValue& closure, const JSValue& table) {
    if (table.isUndefined()) {
        const auto context = animation.get("_context");
        animation.set("_requestId", call(context, "requestAnimationFrame", {closure.get("update")}));
        return true;
    }
    JSMap requests(table);
    requests.remove(closure);
    if (closed(table)) return false;
    const auto context = animation.get("_context");
    const auto request = context.get("requestAnimationFrame");
    if (closed(table)) return false;
    auto entry = JSValue::object(nullptr);
    entry.set("context", context);
    requests.set(closure, entry);
    JSValue id;
    try { id = request.call(context, {closure.get("update")}); }
    catch (...) {
        if (requests.get(closure).strictEquals(entry)) requests.remove(closure);
        throw;
    }
    if (requests.get(closure).strictEquals(entry)) {
        if (closed(table)) {
            requests.remove(closure);
            cancelOnTeardown(context, id);
            return false;
        }
        entry.set("id", id);
    }
    if (closed(table)) return false;
    animation.set("_requestId", id);
    return !closed(table);
}

// A normal stop uses the current context and public ID, which may have been
// changed by application code. Forget only the request that call actually
// addressed. Keep any other start or previous provider pending for teardown.
JSValue pendingClosure(const JSMap& requests, const JSValue& context, const JSValue& id) {
    const auto keys = requests.keys();
    for (;;) {
        const auto step = JSIterator::next(keys, JSIterator::Brand::Map);
        if (step.get("done").toBoolean()) return {};
        const auto key = step.get("value");
        const auto entry = requests.get(key);
        if (entry.hasOwn("id") && entry.get("context").strictEquals(context) && entry.get("id").strictEquals(id))
            return key;
    }
}

JSValue construct(const JSValue& receiver, const Args& args, const Args&) {
    auto self = receiver;
    self.set("renderer", arg(args, 0));
    self.set("nodes", arg(args, 1));
    self.set("info", arg(args, 2));
    const auto global = nativeGlobalObject();
    self.set("_context", global.get("self").isUndefined() ? JSValue(nullptr) : nativeGlobalBinding("self"));
    self.set("_animationLoop", nullptr);
    self.set("_requestId", nullptr);
    return {};
}

JSValue update(const JSValue&, const Args& args, const Args& captures) {
    auto animation = captures[0];
    if (!scheduleNext(animation, captures[1], captures[2])) return {};
    if (animation.get("renderer").get("_inspector").get("isRunning").toBoolean())
        call(animation.get("renderer").get("_inspector"), "finish");
    if (animation.get("info").get("autoReset").strictEquals(true))
        call(animation.get("info"), "reset");
    call(animation.get("nodes").get("nodeFrame"), "update");
    auto info = animation.get("info");
    info.set("frame", animation.get("nodes").get("nodeFrame").get("frameId"));
    call(animation.get("renderer").get("_inspector"), "begin");
    if (!animation.get("_animationLoop").isNull())
        call(animation, "_animationLoop", {arg(args, 0), arg(args, 1)});
    return {};
}

JSValue start(const JSValue& self, const Args&, const Args&) {
    // Each start owns a distinct callback. A pending callback always reschedules itself,
    // including after another start has installed a second frame loop.
    auto closure = JSValue::object(nullptr);
    const auto table = self.isObject() ? self.getInternalSlot(requestsSlot) : JSValue{};
    auto fn = JSValue::function(update, {self, closure, table}, "update", 2);
    const auto& source = classSource();
    const auto first = source.find("( time, xrFrame ) =>");
    const auto last = source.find("\r\n\t\t};", first) + 5;
    fn.setFunctionSourceText(source.substr(first, last - first));
    closure.set("update", fn);
    fn.call({}, {});
    return {};
}

JSValue stop(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    if (self.get("renderer").get("_inspector").get("isRunning").toBoolean())
        call(self.get("renderer").get("_inspector"), "finish");
    if (!self.get("_context").isNull()) {
        const auto context = self.get("_context");
        const auto cancel = context.get("cancelAnimationFrame");
        const auto id = self.get("_requestId");
        const auto table = self.isObject() ? self.getInternalSlot(requestsSlot) : JSValue{};
        if (table.isUndefined()) {
            cancel.call(context, {id});
        } else {
            JSMap requests(table);
            const auto key = pendingClosure(requests, context, id);
            // Detach before invoking user code, which can deliver a new frame
            // or destroy the renderer inside cancelAnimationFrame.
            const auto entry = requests.get(key);
            requests.remove(key);
            try { cancel.call(context, {id}); }
            catch (...) {
                if (!entry.isUndefined() && !requests.has(key) && !closed(table)) requests.set(key, entry);
                throw;
            }
        }
    }
    self.set("_requestId", nullptr);
    return {};
}

JSValue getField(const JSValue& self, const Args&, const Args& fields) {
    return self.get(fields[0]);
}

JSValue setField(const JSValue& receiver, const Args& args, const Args& fields) {
    auto self = receiver;
    self.set(fields[0], arg(args, 0));
    return {};
}

JSValue dispose(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    call(self, "stop");
    self.set("_animationLoop", nullptr);
    return {};
}
}

void trackRendererAnimationRequests(JSValue animation) {
    animation.setInternalSlot(requestsSlot, JSMap::create(nullptr));
}

void closeRendererAnimationRequests(const JSValue& animation) {
    if (animation.isUndefined()) return;
    auto table = animation.getInternalSlot(requestsSlot);
    if (table.isUndefined() || closed(table)) return;
    table.setInternalSlot("closed", true);
    JSMap requests(table);
    const auto keys = requests.keys();
    for (;;) {
        const auto step = JSIterator::next(keys, JSIterator::Brand::Map);
        if (step.get("done").toBoolean()) break;
        const auto key = step.get("value");
        const auto entry = requests.get(key);
        // An in-flight request will see that the table is closed and cancel
        // when its provider returns the handle.
        if (!entry.hasOwn("id")) continue;
        requests.remove(key);
        cancelOnTeardown(entry.get("context"), entry.get("id"));
    }
}

JSValue nativeAnimationConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto ctor = cached.lock(); ctor && ctor->isConstructible()) return *ctor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Animation");
    auto constructor = JSValue::constructor(construct, {}, "Animation", 3);
    const auto& source = classSource();
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    auto define = [&](const char* name, int arity, JSValue::NativeFunction body, const Args& captures = {}) {
        auto method = JSValue::function(body, captures, name, arity);
        const auto first = source.find(std::string("\r\n\t") + name + "(") + 3;
        const auto last = source.find("\r\n\t}", first) + 4;
        method.setFunctionSourceText(source.substr(first, last - first));
        JSPropertyDescriptor descriptor;
        descriptor.value = method;
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    define("start", 0, start);
    define("stop", 0, stop);
    define("getAnimationLoop", 0, getField, {"_animationLoop"});
    define("setAnimationLoop", 1, setField, {"_animationLoop"});
    define("getContext", 0, getField, {"_context"});
    define("setContext", 1, setField, {"_context"});
    define("dispose", 0, dispose);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

namespace {
// Used only by Function.prototype.toString.
const std::string& classSource() {
    static const std::string source =
        "class Animation {\r\n\r\n\t/**\r\n\t * Constructs a new animation loop management component.\r\n\t *\r\n\t * @param {Renderer} renderer - A reference to the main renderer.\r\n\t * @param {NodeManager} nodes - Renderer component for managing nodes related logic.\r\n\t * @param {Info} info - Renderer component for managing metrics and monitoring data.\r\n"
        "\t */\r\n\tconstructor( renderer, nodes, info ) {\r\n\r\n\t\t/**\r\n\t\t * A reference to the main renderer.\r\n\t\t *\r\n\t\t * @type {Renderer}\r\n\t\t */\r\n"
        "\t\tthis.renderer = renderer;\r\n\r\n\t\t/**\r\n\t\t * Renderer component for managing nodes related logic.\r\n\t\t *\r\n\t\t * @type {NodeManager}\r\n\t\t */\r\n\t\tthis.nodes = nodes;\r\n"
        "\r\n\t\t/**\r\n\t\t * Renderer component for managing metrics and monitoring data.\r\n\t\t *\r\n\t\t * @type {Info}\r\n\t\t */\r\n\t\tthis.info = info;\r\n\r\n"
        "\t\t/**\r\n\t\t * A reference to the context from `requestAnimationFrame()` can\r\n\t\t * be called (usually `window`).\r\n\t\t *\r\n\t\t * @type {?(Window|XRSession)}\r\n\t\t */\r\n\t\tthis._context = typeof self !== 'undefined' ? self : null;\r\n\r\n"
        "\t\t/**\r\n\t\t * The user-defined animation loop.\r\n\t\t *\r\n\t\t * @type {?Function}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis._animationLoop = null;\r\n\r\n"
        "\t\t/**\r\n\t\t * The requestId which is returned from the `requestAnimationFrame()` call.\r\n\t\t * Can be used to cancel the stop the animation loop.\r\n\t\t *\r\n\t\t * @type {?number}\r\n\t\t * @default null\r\n\t\t */\r\n\t\tthis._requestId = null;\r\n"
        "\r\n\t}\r\n\r\n\t/**\r\n\t * Starts the internal animation loop.\r\n\t */\r\n\tstart() {\r\n\r\n"
        "\t\tconst update = ( time, xrFrame ) => {\r\n\r\n\t\t\tthis._requestId = this._context.requestAnimationFrame( update );\r\n\r\n\t\t\tif ( this.renderer._inspector.isRunning ) {\r\n\r\n\t\t\t\tthis.renderer._inspector.finish();\r\n\r\n"
        "\t\t\t}\r\n\r\n\t\t\tif ( this.info.autoReset === true ) this.info.reset();\r\n\r\n\t\t\tthis.nodes.nodeFrame.update();\r\n\r\n\t\t\tthis.info.frame = this.nodes.nodeFrame.frameId;\r\n\r\n"
        "\t\t\tthis.renderer._inspector.begin();\r\n\r\n\t\t\tif ( this._animationLoop !== null ) {\r\n\r\n\t\t\t\tthis._animationLoop( time, xrFrame );\r\n\r\n\t\t\t}\r\n\r\n"
        "\t\t};\r\n\r\n\t\tupdate();\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Stops the internal animation loop.\r\n"
        "\t */\r\n\tstop() {\r\n\r\n\t\tif ( this.renderer._inspector.isRunning ) this.renderer._inspector.finish();\r\n\r\n\t\tif ( this._context !== null ) this._context.cancelAnimationFrame( this._requestId );\r\n\r\n\t\tthis._requestId = null;\r\n"
        "\r\n\t}\r\n\r\n\t/**\r\n\t * Returns the user-level animation loop.\r\n\t *\r\n\t * @return {?Function} The animation loop.\r\n\t */\r\n"
        "\tgetAnimationLoop() {\r\n\r\n\t\treturn this._animationLoop;\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Defines the user-level animation loop.\r\n"
        "\t *\r\n\t * @param {?Function} callback - The animation loop.\r\n\t */\r\n\tsetAnimationLoop( callback ) {\r\n\r\n\t\tthis._animationLoop = callback;\r\n\r\n\t}\r\n"
        "\r\n\t/**\r\n\t * Returns the animation context.\r\n\t *\r\n\t * @return {Window|XRSession} The animation context.\r\n\t */\r\n\tgetContext() {\r\n\r\n"
        "\t\treturn this._context;\r\n\r\n\t}\r\n\r\n\t/**\r\n\t * Defines the context in which `requestAnimationFrame()` is executed.\r\n\t *\r\n\t * @param {Window|XRSession} context - The context to set.\r\n"
        "\t */\r\n\tsetContext( context ) {\r\n\r\n\t\tthis._context = context;\r\n\r\n\t}\r\n\r\n\t/**\r\n"
        "\t * Frees all internal resources and stops the animation loop.\r\n\t */\r\n\tdispose() {\r\n\r\n\t\tthis.stop();\r\n\r\n\t\tthis._animationLoop = null;\r\n\r\n"
        "\t}\r\n\r\n}";
    return source;
}
}
