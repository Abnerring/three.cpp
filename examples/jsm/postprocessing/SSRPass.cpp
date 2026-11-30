// Pinned examples/jsm/postprocessing/SSRPass.js SHA-256: bc98e5913a1eb6dac17a6d2423843d3a1820e7fad337067e2bdefde690a7bdcd
#include "postprocessing/SSRPass.h"

#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/MeshNormalMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"
#include "shaders/SSRShader.h"
#include "textures/DepthTexture.h"

#include <initializer_list>
#include <string_view>
#include <utility>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

#include "SSRPassSource.inc"

JSValue call(const JSValue& value, const char* name, const Args& args = {}) {
    return value.get(name).call(value, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [key, value] : entries) own(result, key, value);
    return result;
}

JSValue defaultValue(const JSValue& value, const JSValue& fallback) {
    return value.isUndefined() ? fallback : value;
}

JSValue either(const JSValue& value, const JSValue& fallback) {
    return value.toBoolean() ? value : fallback;
}

JSValue uniform(const JSValue& material, const char* name) {
    return material.get("uniforms").get(name);
}

void setUniform(const JSValue& material, const char* name, const JSValue& value) {
    auto entry = uniform(material, name);
    entry.set("value", value);
}

JSValue isArray(const JSValue& value) {
    return call(nativeGlobalBinding("Array"), "isArray", {value});
}

JSValue diagonal(const JSValue& width, const JSValue& height) {
    const auto widthSquared = binary("*", width, width);
    const auto heightSquared = binary("*", height, height);
    return call(nativeGlobalBinding("Math"), "sqrt", {binary("+", widthSquared, heightSquared)});
}

void setResolution(const JSValue& material, const JSValue& width, const JSValue& height) {
    call(uniform(material, "resolution").get("value"), "set", {width, height});
}

void setProjection(const JSValue& material, const JSValue& camera) {
    call(uniform(material, "cameraProjectionMatrix").get("value"), "copy", {camera.get("projectionMatrix")});
    call(uniform(material, "cameraInverseProjectionMatrix").get("value"), "copy", {camera.get("projectionMatrixInverse")});
}

JSValue materialOptions(const JSValue& shader) {
    return fields({
        {"uniforms", call(nativeUniformsUtils(), "clone", {shader.get("uniforms")})},
        {"vertexShader", shader.get("vertexShader")},
        {"fragmentShader", shader.get("fragmentShader")}
    });
}

JSValue shaderDefines(const JSValue& shader, const JSValue& extra = {}) {
    const auto object = nativeGlobalBinding("Object");
    Args args{JSValue::object(), shader.get("defines")};
    if (!extra.isUndefined()) args.push_back(extra);
    return call(object, "assign", args);
}

JSValue ownGetter(const JSValue& self, const Args&, const Args& captures) {
    return self.get(captures[0]);
}

JSValue setSelects(const JSValue& self, const Args& args, const Args&) {
    const auto value = arg(args, 0);
    if (self.get("_selects").strictEquals(value)) return {};
    auto pass = self;
    pass.set("_selects", value);
    const auto selective = isArray(value);
    pass.set("selective", selective);
    pass.get("ssrMaterial").get("defines").set("SELECTIVE", selective);
    pass.get("ssrMaterial").set("needsUpdate", true);
    return {};
}

JSValue setBouncing(const JSValue& self, const Args& args, const Args&) {
    const auto value = arg(args, 0);
    if (self.get("_bouncing").strictEquals(value)) return {};
    auto pass = self;
    pass.set("_bouncing", value);
    const auto target = value.toBoolean() ? "prevRenderTarget" : "beautyRenderTarget";
    setUniform(pass.get("ssrMaterial"), "tDiffuse", pass.get(target).get("texture"));
    return {};
}

JSValue setShaderOption(const JSValue& self, const Args& args, const Args& captures) {
    const auto value = arg(args, 0);
    if (self.get(captures[0]).strictEquals(value)) return {};
    auto pass = self;
    pass.set(captures[0], value);
    auto material = pass.get("ssrMaterial");
    material.get("defines").set(captures[1], value);
    material.set("needsUpdate", true);
    return {};
}

void ownAccessor(JSValue pass, const char* name, const char* slot,
                 JSValue::NativeFunction setter, std::string_view getSource, std::string_view setSource,
                 const Args& captures = {}) {
    JSPropertyDescriptor descriptor;
    descriptor.getter = JSValue::function(ownGetter, {slot}, "get", 0);
    descriptor.setter = JSValue::function(setter, captures, "set", 1);
    descriptor.getter->setFunctionSourceText(std::string(getSource));
    descriptor.setter->setFunctionSourceText(std::string(setSource));
    descriptor.configurable = descriptor.enumerable = false;
    pass.defineProperty(name, descriptor);
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto options = arg(args, 0);
    if (options.isUndefined()) throw JSTypeError("Cannot destructure property 'renderer' of 'undefined' as it is undefined.");
    if (options.isNull()) throw JSTypeError("Cannot destructure property 'renderer' of 'object null' as it is null.");
    const auto renderer = options.get("renderer");
    const auto scene = options.get("scene");
    const auto camera = options.get("camera");
    const auto width = defaultValue(options.get("width"), 512);
    const auto height = defaultValue(options.get("height"), 512);
    const auto selects = defaultValue(options.get("selects"), nullptr);
    const auto bouncing = defaultValue(options.get("bouncing"), false);
    const auto groundReflector = defaultValue(options.get("groundReflector"), nullptr);
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);
    const auto& shaders = captures[1];
    const auto shader = shaders.get("SSRShader");
    const auto color = nativeColorConstructor();

    pass.set("width", width);
    pass.set("height", height);
    pass.set("clear", true);
    pass.set("renderer", renderer);
    pass.set("scene", scene);
    pass.set("camera", camera);
    pass.set("groundReflector", groundReflector);
    pass.set("opacity", uniform(shader, "opacity").get("value"));
    pass.set("output", 0);
    pass.set("maxDistance", uniform(shader, "maxDistance").get("value"));
    pass.set("thickness", uniform(shader, "thickness").get("value"));
    pass.set("tempColor", color.construct());
    pass.set("_selects", selects);
    pass.set("_resolutionScale", 1);
    pass.set("selective", isArray(selects));
    ownAccessor(pass, "selects", "_selects", setSelects, getSelectsSource, setSelectsSource);

    pass.set("_bouncing", bouncing);
    ownAccessor(pass, "bouncing", "_bouncing", setBouncing, getBouncingSource, setBouncingSource);
    pass.set("blur", true);
    pass.set("_distanceAttenuation", shader.get("defines").get("DISTANCE_ATTENUATION"));
    ownAccessor(pass, "distanceAttenuation", "_distanceAttenuation", setShaderOption, getDistanceAttenuationSource,
                setDistanceAttenuationSource, {"_distanceAttenuation", "DISTANCE_ATTENUATION"});
    pass.set("_fresnel", shader.get("defines").get("FRESNEL"));
    ownAccessor(pass, "fresnel", "_fresnel", setShaderOption, getFresnelSource, setFresnelSource,
                {"_fresnel", "FRESNEL"});
    pass.set("_infiniteThick", shader.get("defines").get("INFINITE_THICK"));
    ownAccessor(pass, "infiniteThick", "_infiniteThick", setShaderOption, getInfiniteThickSource, setInfiniteThickSource,
                {"_infiniteThick", "INFINITE_THICK"});

    const auto target = nativeWebGLRenderTargetConstructor();
    auto depthTexture = nativeDepthTextureConstructor().construct();
    depthTexture.set("type", UnsignedShortType);
    depthTexture.set("minFilter", NearestFilter);
    depthTexture.set("magFilter", NearestFilter);
    pass.set("beautyRenderTarget", target.construct({width, height, fields({
        {"minFilter", NearestFilter}, {"magFilter", NearestFilter}, {"type", HalfFloatType},
        {"depthTexture", depthTexture}, {"depthBuffer", true}
    })}));
    pass.set("prevRenderTarget", target.construct({width, height, fields({
        {"minFilter", NearestFilter}, {"magFilter", NearestFilter}, {"depthBuffer", false}
    })}));
    pass.set("normalRenderTarget", target.construct({width, height, fields({
        {"minFilter", NearestFilter}, {"magFilter", NearestFilter}, {"type", HalfFloatType}
    })}));
    pass.set("metalnessRenderTarget", target.construct({width, height, fields({
        {"minFilter", NearestFilter}, {"magFilter", NearestFilter}, {"type", HalfFloatType}
    })}));
    pass.set("ssrRenderTarget", target.construct({width, height, fields({
        {"minFilter", NearestFilter}, {"magFilter", NearestFilter}, {"depthBuffer", false}
    })}));
    pass.set("blurRenderTarget", call(pass.get("ssrRenderTarget"), "clone"));
    pass.set("blurRenderTarget2", call(pass.get("ssrRenderTarget"), "clone"));

    const auto shaderMaterial = nativeShaderMaterialConstructor();
    const auto defines = shaderDefines(shader, fields({{"MAX_STEP", diagonal(width, height)}}));
    auto ssrOptions = materialOptions(shader);
    own(ssrOptions, "defines", defines);
    own(ssrOptions, "blending", NoBlending);
    auto ssr = shaderMaterial.construct({ssrOptions});
    pass.set("ssrMaterial", ssr);
    const auto beauty = pass.get("beautyRenderTarget");
    // The pinned constructor starts with beauty even when bouncing is supplied.
    setUniform(ssr, "tDiffuse", beauty.get("texture"));
    setUniform(ssr, "tNormal", pass.get("normalRenderTarget").get("texture"));
    ssr.get("defines").set("SELECTIVE", pass.get("selective"));
    ssr.set("needsUpdate", true);
    setUniform(ssr, "tMetalness", pass.get("metalnessRenderTarget").get("texture"));
    setUniform(ssr, "tDepth", beauty.get("depthTexture"));
    setUniform(ssr, "cameraNear", camera.get("near"));
    setUniform(ssr, "cameraFar", camera.get("far"));
    setUniform(ssr, "thickness", pass.get("thickness"));
    setResolution(ssr, width, height);
    setProjection(ssr, camera);

    pass.set("normalMaterial", nativeMeshNormalMaterialConstructor().construct());
    pass.get("normalMaterial").set("blending", NoBlending);
    const auto basic = nativeMeshBasicMaterialConstructor();
    pass.set("metalnessOnMaterial", basic.construct({fields({{"color", "white"}})}));
    pass.set("metalnessOffMaterial", basic.construct({fields({{"color", "black"}})}));

    const auto blurShader = shaders.get("SSRBlurShader");
    for (const auto& [name, source] : std::initializer_list<std::pair<const char*, const char*>>{
             {"blurMaterial", "ssrRenderTarget"}, {"blurMaterial2", "blurRenderTarget"}}) {
        const auto blurDefines = shaderDefines(blurShader);
        auto blurOptions = materialOptions(blurShader);
        own(blurOptions, "defines", blurDefines);
        auto blur = shaderMaterial.construct({blurOptions});
        pass.set(name, blur);
        setUniform(blur, "tDiffuse", pass.get(source).get("texture"));
        setResolution(blur, width, height);
    }

    const auto depthShader = shaders.get("SSRDepthShader");
    const auto depthDefines = shaderDefines(depthShader);
    auto depthOptions = materialOptions(depthShader);
    own(depthOptions, "defines", depthDefines);
    own(depthOptions, "blending", NoBlending);
    auto depthMaterial = shaderMaterial.construct({depthOptions});
    pass.set("depthRenderMaterial", depthMaterial);
    setUniform(depthMaterial, "tDepth", beauty.get("depthTexture"));
    setUniform(depthMaterial, "cameraNear", camera.get("near"));
    setUniform(depthMaterial, "cameraFar", camera.get("far"));

    auto copyOptions = materialOptions(captures[2]);
    own(copyOptions, "transparent", true);
    own(copyOptions, "depthTest", false);
    own(copyOptions, "depthWrite", false);
    own(copyOptions, "blendSrc", SrcAlphaFactor);
    own(copyOptions, "blendDst", OneMinusSrcAlphaFactor);
    own(copyOptions, "blendEquation", AddEquation);
    own(copyOptions, "blendSrcAlpha", SrcAlphaFactor);
    own(copyOptions, "blendDstAlpha", OneMinusSrcAlphaFactor);
    own(copyOptions, "blendEquationAlpha", AddEquation);
    pass.set("copyMaterial", shaderMaterial.construct({copyOptions}));
    pass.set("fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    pass.set("originalClearColor", color.construct());
    return pass;
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    pass.set("width", width);
    pass.set("height", height);
    const auto math = nativeGlobalBinding("Math");
    const auto effectiveWidth = call(math, "round", {binary("*", pass.get("resolutionScale"), width)});
    const auto effectiveHeight = call(math, "round", {binary("*", pass.get("resolutionScale"), height)});

    pass.get("ssrMaterial").get("defines").set("MAX_STEP", diagonal(effectiveWidth, effectiveHeight));
    pass.get("ssrMaterial").set("needsUpdate", true);

    for (const auto* name : {"beautyRenderTarget", "normalRenderTarget", "metalnessRenderTarget"})
        call(pass.get(name), "setSize", {width, height});
    for (const auto* name : {"ssrRenderTarget", "prevRenderTarget", "blurRenderTarget", "blurRenderTarget2"})
        call(pass.get(name), "setSize", {effectiveWidth, effectiveHeight});

    setResolution(pass.get("ssrMaterial"), effectiveWidth, effectiveHeight);
    setProjection(pass.get("ssrMaterial"), pass.get("camera"));
    setResolution(pass.get("blurMaterial"), effectiveWidth, effectiveHeight);
    setResolution(pass.get("blurMaterial2"), effectiveWidth, effectiveHeight);
    return {};
}

JSValue setResolutionScale(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    pass.set("_resolutionScale", arg(args, 0));
    call(pass, "setSize", {pass.get("width"), pass.get("height")});
    return {};
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* name : {"beautyRenderTarget", "prevRenderTarget", "normalRenderTarget", "metalnessRenderTarget",
                            "ssrRenderTarget", "blurRenderTarget", "blurRenderTarget2", "normalMaterial",
                            "metalnessOnMaterial", "metalnessOffMaterial", "blurMaterial", "blurMaterial2",
                            "copyMaterial", "depthRenderMaterial", "fsQuad"}) {
        call(pass.get(name), "dispose");
    }
    return {};
}

struct ClearState {
    JSValue alpha;
    JSValue autoClear;
};

ClearState captureClearState(const JSValue& pass, const JSValue& renderer) {
    const auto color = pass.get("originalClearColor");
    call(color, "copy", {call(renderer, "getClearColor", {pass.get("tempColor")})});
    return {call(renderer, "getClearAlpha", {pass.get("tempColor")}), renderer.get("autoClear")};
}

void restoreClearState(const JSValue& pass, JSValue renderer, const ClearState& state) {
    renderer.set("autoClear", state.autoClear);
    call(renderer, "setClearColor", {pass.get("originalClearColor")});
    call(renderer, "setClearAlpha", {state.alpha});
}

void clearTarget(const JSValue& renderer, const JSValue& color, const JSValue& alpha) {
    if (!color.isUndefined() && !color.isNull()) {
        call(renderer, "setClearColor", {color});
        call(renderer, "setClearAlpha", {either(alpha, 0)});
        call(renderer, "clear");
    }
}

JSValue renderPass(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto original = captureClearState(pass, renderer);
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    clearTarget(renderer, arg(args, 3), arg(args, 4));
    pass.get("fsQuad").set("material", arg(args, 1));
    call(pass.get("fsQuad"), "render", {renderer});
    restoreClearState(pass, renderer, original);
    return {};
}

JSValue renderOverride(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto overrideMaterial = arg(args, 1);
    const auto original = captureClearState(pass, renderer);
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    const auto color = either(overrideMaterial.get("clearColor"), arg(args, 3));
    const auto alpha = either(overrideMaterial.get("clearAlpha"), arg(args, 4));
    clearTarget(renderer, color, alpha);
    pass.get("scene").set("overrideMaterial", overrideMaterial);
    call(renderer, "render", {pass.get("scene"), pass.get("camera")});
    pass.get("scene").set("overrideMaterial", nullptr);
    restoreClearState(pass, renderer, original);
    return {};
}

JSValue overrideMetalness(const JSValue&, const Args& args, const Args& captures) {
    const auto& pass = captures[0];
    auto child = arg(args, 0);
    child.set("_SSRPassBackupMaterial", child.get("material"));
    const auto selected = call(pass.get("_selects"), "includes", {child}).toBoolean();
    child.set("material", pass.get(selected ? "metalnessOnMaterial" : "metalnessOffMaterial"));
    return {};
}

JSValue restoreMaterial(const JSValue&, const Args& args, const Args&) {
    auto child = arg(args, 0);
    child.set("material", child.get("_SSRPassBackupMaterial"));
    return {};
}

JSValue renderMetalness(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto overrideMaterial = arg(args, 1);
    const auto original = captureClearState(pass, renderer);
    const auto originalBackground = pass.get("scene").get("background");
    const auto originalFog = pass.get("scene").get("fog");
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    pass.get("scene").set("background", nullptr);
    pass.get("scene").set("fog", nullptr);
    const auto color = either(overrideMaterial.get("clearColor"), arg(args, 3));
    const auto alpha = either(overrideMaterial.get("clearAlpha"), arg(args, 4));
    clearTarget(renderer, color, alpha);

    call(pass.get("scene"), "traverseVisible", {JSValue::function(overrideMetalness, {pass}, "", 1)});
    call(renderer, "render", {pass.get("scene"), pass.get("camera")});
    call(pass.get("scene"), "traverseVisible", {JSValue::function(restoreMaterial, {}, "", 1)});
    restoreClearState(pass, renderer, original);
    pass.get("scene").set("background", originalBackground);
    pass.get("scene").set("fog", originalFog);
    return {};
}

void copyTarget(const JSValue& pass, const JSValue& renderer, const char* source,
                int blending, const JSValue& target) {
    const auto texture = pass.get(source).get("texture");
    setUniform(pass.get("copyMaterial"), "tDiffuse", texture);
    pass.get("copyMaterial").set("blending", blending);
    call(pass, "_renderPass", {renderer, pass.get("copyMaterial"), target});
}

JSValue render(const JSValue& pass, const Args& args, const Args& captures) {
    const auto renderer = arg(args, 0);
    const auto writeBuffer = arg(args, 1);
    call(renderer, "setRenderTarget", {pass.get("beautyRenderTarget")});
    call(renderer, "clear");
    if (pass.get("groundReflector").toBoolean()) {
        pass.get("groundReflector").set("visible", false);
        call(pass.get("groundReflector"), "doRender", {pass.get("renderer"), pass.get("scene"), pass.get("camera")});
        pass.get("groundReflector").set("visible", true);
    }
    call(renderer, "render", {pass.get("scene"), pass.get("camera")});
    if (pass.get("groundReflector").toBoolean()) pass.get("groundReflector").set("visible", false);

    call(pass, "_renderOverride", {renderer, pass.get("normalMaterial"), pass.get("normalRenderTarget"), 0, 0});
    if (pass.get("selective").toBoolean())
        call(pass, "_renderMetalness", {renderer, pass.get("metalnessOnMaterial"), pass.get("metalnessRenderTarget"), 0, 0});

    for (const auto* name : {"opacity", "maxDistance", "thickness"}) setUniform(pass.get("ssrMaterial"), name, pass.get(name));
    call(pass, "_renderPass", {renderer, pass.get("ssrMaterial"), pass.get("ssrRenderTarget")});

    if (pass.get("blur").toBoolean()) {
        call(pass, "_renderPass", {renderer, pass.get("blurMaterial"), pass.get("blurRenderTarget")});
        call(pass, "_renderPass", {renderer, pass.get("blurMaterial2"), pass.get("blurRenderTarget2")});
    }

    const auto output = pass.get("output");
    const auto matches = [&](const char* name) {
        return output.strictEquals(captures[0].getInternalSlot("constructor").get("OUTPUT").get(name));
    };
    const auto reflection = [&] { return pass.get("blur").toBoolean() ? "blurRenderTarget2" : "ssrRenderTarget"; };
    const auto destination = [&]() -> JSValue {
        return pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : writeBuffer;
    };
    if (matches("Default")) {
        if (pass.get("bouncing").toBoolean()) {
            copyTarget(pass, renderer, "beautyRenderTarget", NoBlending, pass.get("prevRenderTarget"));
            copyTarget(pass, renderer, reflection(), NormalBlending, pass.get("prevRenderTarget"));
            copyTarget(pass, renderer, "prevRenderTarget", NoBlending, destination());
        } else {
            copyTarget(pass, renderer, "beautyRenderTarget", NoBlending, destination());
            copyTarget(pass, renderer, reflection(), NormalBlending, destination());
        }
    } else if (matches("SSR")) {
        copyTarget(pass, renderer, reflection(), NoBlending, destination());
        if (pass.get("bouncing").toBoolean()) {
            const auto* source = pass.get("blur").toBoolean() ? "blurRenderTarget2" : "beautyRenderTarget";
            copyTarget(pass, renderer, source, NoBlending, pass.get("prevRenderTarget"));
            copyTarget(pass, renderer, "ssrRenderTarget", NormalBlending, pass.get("prevRenderTarget"));
        }
    } else if (matches("Beauty")) {
        copyTarget(pass, renderer, "beautyRenderTarget", NoBlending, destination());
    } else if (matches("Depth")) {
        call(pass, "_renderPass", {renderer, pass.get("depthRenderMaterial"), destination()});
    } else if (matches("Normal")) {
        copyTarget(pass, renderer, "normalRenderTarget", NoBlending, destination());
    } else if (matches("Metalness")) {
        copyTarget(pass, renderer, "metalnessRenderTarget", NoBlending, destination());
    } else {
        call(nativeGlobalBinding("console"), "warn", {"THREE.SSRPass: Unknown output type."});
    }
    return {};
}

void method(JSValue prototype, const char* name, unsigned length, JSValue::NativeFunction callback,
            std::string_view source, const Args& captures = {}) {
    auto function = JSValue::function(callback, captures, name, length);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeSSRPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SSRPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {
        home, SSRShader::nativeSSRShader(), CopyShader::nativeCopyShader().get("CopyShader")
    }, "SSRPass", 1);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    JSPropertyDescriptor resolutionScale;
    resolutionScale.getter = JSValue::function(ownGetter, {"_resolutionScale"}, "get resolutionScale", 0);
    resolutionScale.setter = JSValue::function(setResolutionScale, {}, "set resolutionScale", 1);
    resolutionScale.getter->setFunctionSourceText(std::string(getResolutionScaleSource));
    resolutionScale.setter->setFunctionSourceText(std::string(setResolutionScaleSource));
    resolutionScale.configurable = true;
    prototype.defineProperty("resolutionScale", resolutionScale);

    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "render", 2, render, renderSource, {home});
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "_renderPass", 5, renderPass, renderPassSource);
    method(prototype, "_renderOverride", 5, renderOverride, renderOverrideSource);
    method(prototype, "_renderMetalness", 5, renderMetalness, renderMetalnessSource);
    constructor.set("OUTPUT", fields({{"Default", 0}, {"SSR", 1}, {"Beauty", 3}, {"Depth", 4},
                                      {"Normal", 5}, {"Metalness", 7}}));

    auto module = JSValue::object();
    own(module, "SSRPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeSSRPassBinding(const std::string& name) {
    return nativeSSRPassModule().get(name);
}

JSValue nativeSSRPassConstructor() {
    return nativeSSRPassBinding("SSRPass");
}
