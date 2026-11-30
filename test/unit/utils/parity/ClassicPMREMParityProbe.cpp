#include "constants.h"
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "extras/PMREMGenerator.h"
#include "math/Color.h"
#include "math/Vector3.h"
#include "scenes/Scene.h"
#include "textures/CubeTexture.h"
#include "textures/Texture.h"

#include <iostream>
#include <string_view>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue array(const Args& values = {}) {
    auto result = JSValue::array();
    for (const auto& value : values) call(result, "push", {value});
    return result;
}

JSValue object(std::initializer_list<std::pair<const char*, JSValue>> fields) {
    auto result = JSValue::object();
    for (const auto& [name, value] : fields) result.set(name, value);
    return result;
}

JSValue arg(const Args& args, std::size_t i) {
    return i < args.size() ? args[i] : JSValue{};
}

void append(const JSValue& result, const Args& values) {
    call(result, "push", {array(values)});
}

JSValue traceId(const JSValue& values, const JSValue& value) {
    if (value.isUndefined() || value.isNull()) return value;
    for (unsigned i = 0; i < values.length(); ++i) {
        if (values.get(JSValue(i)).strictEquals(value)) return i;
    }
    const auto id = JSValue(values.length());
    call(values, "push", {value});
    return id;
}

JSValue flags(const JSValue& renderer) {
    return array({renderer.get("autoClear"), renderer.get("autoClearColor"),
        renderer.get("autoClearDepth"), renderer.get("autoClearStencil"),
        renderer.get("xr").get("enabled")});
}

JSValue rgb(const JSValue& color) {
    if (color.isNull() || color.isUndefined()) return color;
    return array({color.get("r"), color.get("g"), color.get("b")});
}

JSValue errorName(std::exception_ptr error) {
    return nativeExceptionValue(error).get("name");
}

void row(const char* kind, const JSValue& value) {
    std::cout << call(nativeGlobalBinding("JSON"), "stringify", {array({kind, value})}).string() << '\n';
}

struct RecordingRenderer {
    JSValue renderer = object({
        {"coordinateSystem", WebGLCoordinateSystem}, {"isWebGLRenderer", true},
        {"xr", object({{"enabled", true}})}, {"autoClear", false}, {"autoClearColor", true},
        {"autoClearDepth", false}, {"autoClearStencil", false}
    });
    JSValue trace = array();
    JSValue shaders = JSValue::object();
    JSValue previous = object({{"label", "previous"}});
    JSValue targets = array({previous});
    JSValue textures = array();
    JSValue status;

    explicit RecordingRenderer(bool throwOnRender = false)
        : status(object({{"target", previous}, {"face", 4}, {"lod", 2}, {"throw", throwOnRender}})) {
        renderer.set("state", object({{"buffers", object({{"depth", object({
            {"getReversed", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
                return false;
            })}
        })}})}}));
        for (const auto* name : {"getRenderTarget", "getActiveCubeFace", "getActiveMipmapLevel"}) {
            const std::string_view method(name);
            const char* key = method == "getRenderTarget" ? "target" : method == "getActiveCubeFace" ? "face" : "lod";
            renderer.set(name, JSValue::function(+[](const JSValue&, const Args&, const Args& captures) {
                return captures[0].get(captures[1]);
            }, {status, key}));
        }
        renderer.set("setRenderTarget", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            auto state = c[0];
            const auto target = arg(args, 0), face = arg(args, 1), lod = arg(args, 2);
            state.set("target", target);
            state.set("face", face);
            state.set("lod", lod);
            if (target.hasOwn("label")) {
                append(c[1], {"set", 0, face, lod});
            } else {
                const auto texture = target.get("texture");
                append(c[1], {"set", traceId(c[2], target), face, lod, target.get("width"),
                    call(target.get("viewport"), "toArray"), texture.get("mipmapsAutoUpdate"),
                    traceId(c[3], texture)});
            }
            return {};
        }, {status, trace, targets, textures}));
        renderer.set("getClearColor", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) {
            append(c[0], {"clearColor"});
            return call(arg(args, 0), "setRGB", {.125, .25, .5});
        }, {trace}));
        renderer.set("compile", JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
            const auto material = arg(args, 0).get("material");
            recordShader(c[1], material);
            append(c[0], {"compile", material.get("name"), arg(args, 1).get("isPerspectiveCamera")});
            return {};
        }, {trace, shaders}));
        renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
            const auto meshOrScene = arg(args, 0), camera = arg(args, 1), state = c[0];
            if (state.get("throw").toBoolean() && state.get("face").strictEquals(2)) {
                append(c[1], {"throw", state.get("face"), state.get("lod")});
                throw JSTypeError("recording renderer rejected face");
            }
            if (meshOrScene.get("isScene").toBoolean()) {
                append(c[1], {"capture", state.get("face"), state.get("lod"), flags(self),
                    rgb(meshOrScene.get("background")), call(camera.get("parent").get("position"), "toArray"),
                    camera.get("near"), camera.get("far")});
                return {};
            }
            const auto material = meshOrScene.get("material"), uniforms = material.get("uniforms");
            recordShader(c[2], material);
            auto parameters = array();
            for (const auto* name : {"roughness", "lodBias", "sourceLod", "sigma", "flipEnvMap"}) {
                const auto uniform = uniforms.get(name);
                call(parameters, "push", {uniform.isUndefined() ? JSValue{} : uniform.get("value")});
            }
            append(c[1], {"draw", state.get("face"), state.get("lod"), material.get("name"),
                traceId(c[3], uniforms.get("envMap").get("value")), parameters,
                meshOrScene.get("geometry").get("isBufferGeometry"), camera.get("isPerspectiveCamera")});
            return {};
        }, {status, trace, shaders, textures}));
    }

    static void recordShader(JSValue shaders, const JSValue& material) {
        const auto name = material.get("name");
        if (!shaders.hasOwn(name)) {
            shaders.set(name, array({material.get("vertexShader"), material.get("fragmentShader"),
                material.get("side"), material.get("blending"), material.get("depthTest"), material.get("depthWrite")}));
        }
    }

    JSValue endState(const JSValue& generator, const JSValue& output, const JSValue& scene) const {
        Args targetInfo;
        if (!output.isUndefined()) {
            const auto texture = output.get("texture"), mipmaps = texture.get("mipmaps");
            auto sizes = array();
            for (unsigned i = 0; i < mipmaps.length(); ++i) {
                const auto mip = mipmaps.get(JSValue(i));
                append(sizes, {mip.get("width"), mip.get("height")});
            }
            targetInfo = {traceId(targets, output), output.get("width"), output.get("height"),
                output.get("depthBuffer"), texture.get("name"), texture.get("isPMREMTexture"),
                texture.get("generateMipmaps"), texture.get("pmremVersion"), sizes,
                call(output.get("viewport"), "toArray")};
        }
        const auto current = status.get("target"), source = generator.get("_sourceTarget");
        return array({trace, shaders, array(targetInfo), flags(renderer), traceId(targets, current),
            status.get("face"), status.get("lod"), current.strictEquals(previous),
            generator.get("_cubeSize"), source.isNull() ? JSValue{} : source.get("depthBuffer"),
            scene.isUndefined() ? JSValue{} : rgb(scene.get("background"))});
    }
};

void metadata() {
    const auto constructor = nativeClassicPMREMGeneratorConstructor();
    auto descriptors = array();
    const auto prototype = constructor.get("prototype");
    for (const auto& key : prototype.ownPropertyNames()) {
        const auto descriptor = *prototype.getOwnPropertyDescriptor(key);
        const auto function = *descriptor.value;
        append(descriptors, {key, function.get("name"), function.get("length"),
            descriptor.writable.value_or(false), descriptor.enumerable.value_or(false),
            descriptor.configurable.value_or(false), call(function, "toString")});
    }
    auto staticDescriptor = constructor.getOwnPropertyDescriptor("lodToRoughness").value();
    const auto roughness = staticDescriptor.value.value();
    auto values = array();
    for (const auto& input : {Args{0, 5}, Args{1, 5}, Args{4, 5}, Args{5, 5}, Args{1, 0}, Args{8, 5}, Args{}}) {
        call(values, "push", {roughness.call(constructor, input)});
    }
    JSValue missingNew;
    try { constructor.call({}); } catch (...) { missingNew = errorName(std::current_exception()); }
    row("metadata", array({constructor.get("name"), constructor.get("length"),
        constructor.strictEquals(nativeClassicPMREMGeneratorModule().get("PMREMGenerator")),
        descriptors, roughness.get("length"), staticDescriptor.enumerable.value_or(false),
        call(roughness, "toString"), values, missingNew}));
}

void watch(const JSValue& resource, const JSValue& trace, const char* name) {
    if (resource.isNull() || resource.isUndefined()) return;
    call(resource, "addEventListener", {"dispose", JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        append(c[0], {"dispose", c[1], arg(args, 0).get("target").strictEquals(self)});
        return {};
    }, {trace, name})});
}

void run(const char* name) {
    const std::string_view mode(name);
    const bool sceneMode = mode == "scene" || mode == "blur" || mode == "throw", cubeMode = mode == "cube";
    RecordingRenderer context(mode == "throw");
    const auto generator = nativeClassicPMREMGeneratorConstructor().construct({context.renderer});
    JSValue scene, output;
    auto outcome = JSValue("ok");
    try {
        if (sceneMode) {
            scene = nativeSceneConstructor().construct();
            if (mode == "blur") {
                const auto position = nativeVector3Constructor().construct({2, 3, 4});
                scene.set("background", nativeColorConstructor().construct({.2, .4, .6}));
                output = call(generator, "fromScene", {scene, 7, .25, 11,
                    object({{"size", 520}, {"position", position}})});
            } else {
                output = call(generator, "fromScene", {scene});
            }
        } else {
            for (const auto* method : {"compileCubemapShader", "compileEquirectangularShader"}) {
                call(generator, method);
                call(generator, method);
            }
            if (cubeMode) {
                const auto texture = nativeCubeTextureConstructor().construct({
                    array({object({{"image", object({{"width", 300}})}})}), CubeRefractionMapping
                });
                traceId(context.textures, texture);
                output = call(generator, "fromCubemap", {texture});
                const auto again = call(generator, "fromCubemap", {texture, output});
                append(context.trace, {"reuse", again.strictEquals(output)});
            } else {
                auto texture = nativeTextureConstructor().construct({object({{"width", 1030}, {"height", 515}})});
                texture.set("mapping", EquirectangularReflectionMapping);
                traceId(context.textures, texture);
                output = call(generator, "fromEquirectangular", {texture});
            }
        }
    } catch (...) {
        outcome = errorName(std::current_exception());
    }
    for (const auto* member : {"_sourceTarget", "_cubemapMaterial", "_equirectMaterial",
        "_blurMaterial", "_ggxMaterial", "_integrationMaterial"}) {
        watch(generator.get(member), context.trace, member);
    }
    watch(generator.get("_boxMesh").get("geometry"), context.trace, "geometry");
    watch(output, context.trace, "output");
    call(generator, "dispose");
    row(name, array({outcome, context.endState(generator, output, scene)}));
}

} // namespace

int main() {
    try {
        metadata();
        for (const auto* name : {"equirectangular", "cube", "scene", "blur", "throw"}) run(name);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
