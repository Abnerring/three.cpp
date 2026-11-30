// Native port of the pinned examples/jsm/postprocessing/Pass.js.
#include "postprocessing/Pass.h"

#include "cameras/OrthographicCamera.h"
#include "core/BufferAttribute.h"
#include "core/BufferGeometry.h"
#include "core/JSGlobal.h"
#include "core/JSModuleObject.h"
#include "objects/Mesh.h"
#include "utils.h"

#include <initializer_list>

namespace {
using Args = std::vector<JSValue>;

JSValue first(const Args& args) {
    return args.empty() ? JSValue{} : args.front();
}

void method(JSValue prototype, const char* name, JSValue::NativeFunction body,
            std::uint32_t arity = 0, const Args& captures = {}) {
    JSPropertyDescriptor descriptor;
    descriptor.value = JSValue::function(body, captures, name, arity);
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}

JSValue makePassConstructor() {
    auto constructor = JSValue::constructor([](const JSValue& receiver, const Args&, const Args&) -> JSValue {
        auto self = receiver;
        self.set("isPass", true);
        self.set("enabled", true);
        self.set("needsSwap", true);
        self.set("clear", false);
        self.set("renderToScreen", false);
        return {};
    }, {}, "Pass");
    const auto prototype = constructor.get("prototype");
    const auto noop = [](const JSValue&, const Args&, const Args&) -> JSValue { return {}; };
    method(prototype, "setSize", noop);
    method(prototype, "render", [](const JSValue&, const Args&, const Args&) -> JSValue {
        const auto global = nativeGlobalObject();
        if (global.has("console")) {
            const auto console = global.get("console");
            console.get("error").call(console, {"THREE.Pass: .render() must be implemented in derived pass."});
        } else {
            ThreeUtils::error({"Pass: .render() must be implemented in derived pass."});
        }
        return {};
    });
    method(prototype, "dispose", noop);
    return constructor;
}

JSValue numberArray(std::initializer_list<int> values) {
    auto result = JSValue::array();
    int index = 0;
    for (const auto value : values) {
        JSPropertyDescriptor descriptor;
        descriptor.value = value;
        descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
        result.defineProperty(std::to_string(index++), descriptor);
    }
    return result;
}

JSValue makeFullscreenTriangleGeometry() {
    const auto base = nativeBufferGeometryConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor([](const JSValue& newTarget, const Args&, const Args& captures) {
        const auto geometry = captures[0].get("constructor").getPrototype().construct({}, newTarget);
        const auto attribute = captures[1];
        const auto setPosition = geometry.get("setAttribute");
        setPosition.call(geometry, {"position", attribute.construct({numberArray({-1, 3, 0, -1, -1, 0, 3, -1, 0}), 3})});
        const auto setUV = geometry.get("setAttribute");
        setUV.call(geometry, {"uv", attribute.construct({numberArray({0, 2, 0, 0, 2, 0}), 2})});
        return geometry;
    }, {home, nativeFloat32BufferAttributeConstructor()}, "FullscreenTriangleGeometry");
    home.set("constructor", constructor);
    constructor.setPrototype(base);
    constructor.get("prototype").setPrototype(base.get("prototype"));
    return constructor.construct();
}

JSValue makeFullScreenQuadConstructor(const JSValue& camera, const JSValue& geometry) {
    auto constructor = JSValue::constructor([](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        auto self = receiver;
        self.set("_mesh", captures[0].construct({captures[1], first(args)}));
        return {};
    }, {nativeMeshConstructor(), geometry}, "FullScreenQuad", 1);
    auto prototype = constructor.get("prototype");
    method(prototype, "dispose", [](const JSValue& self, const Args&, const Args&) -> JSValue {
        const auto meshGeometry = self.get("_mesh").get("geometry");
        meshGeometry.get("dispose").call(meshGeometry);
        return {};
    });
    method(prototype, "render", [](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto renderer = first(args);
        const auto render = renderer.get("render");
        render.call(renderer, {self.get("_mesh"), captures[0]});
        return {};
    }, 1, {camera});
    JSPropertyDescriptor material;
    material.getter = JSValue::function([](const JSValue& self, const Args&, const Args&) {
        return self.get("_mesh").get("material");
    }, {}, "get material");
    material.setter = JSValue::function([](const JSValue& self, const Args& args, const Args&) -> JSValue {
        self.get("_mesh").set("material", first(args));
        return {};
    }, {}, "set material", 1);
    material.configurable = true;
    prototype.defineProperty("material", material);
    return constructor;
}

JSValue passBindings() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isObject()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Pass");

    auto bindings = JSValue::object(nullptr);
    bindings.set("Pass", makePassConstructor());
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, 0, 1});
    const auto geometry = makeFullscreenTriangleGeometry();
    bindings.set("FullScreenQuad", makeFullScreenQuadConstructor(camera, geometry));
    bindings.retainForHeapLifetime();
    weak = JSWeakValue(bindings);
    return bindings;
}
} // namespace

JSValue nativePassConstructor() {
    return passBindings().get("Pass");
}

JSValue nativeFullScreenQuadConstructor() {
    return passBindings().get("FullScreenQuad");
}
