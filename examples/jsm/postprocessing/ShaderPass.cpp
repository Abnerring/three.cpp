// Native port of the pinned examples/jsm/postprocessing/ShaderPass.js.
#include "postprocessing/ShaderPass.h"

#include "core/JSGlobal.h"
#include "core/JSModuleObject.h"
#include "materials/ShaderMaterial.h"
#include "postprocessing/Pass.h"
#include "renderers/shaders/UniformsUtils.h"

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

void own(JSValue& object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(key, descriptor);
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    auto self = captures[0].get("constructor").getPrototype().construct({}, newTarget);
    const auto shader = arg(args, 0);
    const auto textureID = arg(args, 1);
    self.set("textureID", textureID.isUndefined() ? JSValue("tDiffuse") : textureID);
    self.set("uniforms", nullptr);
    self.set("material", nullptr);

    const auto shaderMaterial = captures[1];
    if (shader.instanceOf(shaderMaterial)) {
        self.set("uniforms", shader.get("uniforms"));
        self.set("material", shader);
    } else if (shader.toBoolean()) {
        const auto uniformsUtils = captures[2];
        const auto clone = uniformsUtils.get("clone");
        self.set("uniforms", clone.call(uniformsUtils, {shader.get("uniforms")}));

        auto parameters = JSValue::object();
        own(parameters, "name", shader.get("name").isUndefined() ? JSValue("unspecified") : shader.get("name"));
        const auto object = nativeGlobalBinding("Object");
        const auto assign = object.get("assign");
        own(parameters, "defines", assign.call(object, {JSValue::object(), shader.get("defines")}));
        own(parameters, "uniforms", self.get("uniforms"));
        own(parameters, "vertexShader", shader.get("vertexShader"));
        own(parameters, "fragmentShader", shader.get("fragmentShader"));
        self.set("material", shaderMaterial.construct({parameters}));
    }

    self.set("_fsQuad", captures[3].construct({self.get("material")}));
    return self;
}

JSValue render(const JSValue& self, const Args& args, const Args&) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    const auto readBuffer = arg(args, 2);

    if (self.get("uniforms").get(self.get("textureID")).toBoolean()) {
        auto uniform = self.get("uniforms").get(self.get("textureID"));
        uniform.set("value", readBuffer.get("texture"));
    }

    self.get("_fsQuad").set("material", self.get("material"));
    if (self.get("renderToScreen").toBoolean()) {
        renderer.get("setRenderTarget").call(renderer, {nullptr});
    } else {
        renderer.get("setRenderTarget").call(renderer, {writeBuffer});
        if (self.get("clear").toBoolean()) {
            const auto clear = renderer.get("clear");
            clear.call(renderer, {renderer.get("autoClearColor"), renderer.get("autoClearDepth"),
                                 renderer.get("autoClearStencil")});
        }
    }
    const auto quad = self.get("_fsQuad");
    quad.get("render").call(quad, {renderer});
    return {};
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    const auto material = self.get("material");
    material.get("dispose").call(material);
    const auto quad = self.get("_fsQuad");
    quad.get("dispose").call(quad);
    return {};
}

void method(JSValue& prototype, const char* name, JSValue::NativeFunction body, std::uint32_t arity) {
    JSPropertyDescriptor descriptor;
    descriptor.value = JSValue::function(body, {}, name, arity);
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeShaderPassConstructor() {
    static thread_local JSWeakValue weak;
    if (const auto cached = weak.lock(); cached && cached->isConstructible()) return *cached;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "ShaderPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct,
        {home, nativeShaderMaterialConstructor(), nativeUniformsUtils(), nativeFullScreenQuadConstructor()}, "ShaderPass", 1);
    home.set("constructor", constructor);
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "render", render, 3);
    method(prototype, "dispose", dispose, 0);
    constructor.retainForHeapLifetime();
    weak = JSWeakValue(constructor);
    return constructor;
}
