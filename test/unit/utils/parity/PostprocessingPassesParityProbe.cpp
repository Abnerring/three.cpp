#include "cameras/PerspectiveCamera.h"
#include "cameras/OrthographicCamera.h"
#include "constants.h"
#include "core/JSGlobal.h"
#include "core/Object3D.h"
#include "math/Box3.h"
#include "math/Color.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "objects/Mesh.h"
#include "postprocessing/AfterimagePass.h"
#include "postprocessing/BloomPass.h"
#include "postprocessing/BokehPass.h"
#include "postprocessing/ClearPass.h"
#include "postprocessing/CubeTexturePass.h"
#include "postprocessing/DotScreenPass.h"
#include "postprocessing/FXAAPass.h"
#include "postprocessing/FilmPass.h"
#include "postprocessing/GlitchPass.h"
#include "postprocessing/GTAOPass.h"
#include "postprocessing/HalftonePass.h"
#include "postprocessing/LUTPass.h"
#include "postprocessing/OutlinePass.h"
#include "postprocessing/OutputPass.h"
#include "postprocessing/RenderPixelatedPass.h"
#include "postprocessing/RenderTransitionPass.h"
#include "postprocessing/SAOPass.h"
#include "postprocessing/SavePass.h"
#include "postprocessing/SMAAPass.h"
#include "postprocessing/SSAARenderPass.h"
#include "postprocessing/SSAOPass.h"
#include "postprocessing/SSRPass.h"
#include "postprocessing/TAARenderPass.h"
#include "postprocessing/TexturePass.h"
#include "postprocessing/UnrealBloomPass.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include "textures/CubeTexture.h"
#include "textures/Data3DTexture.h"
#include "textures/DepthTexture.h"

#include <cmath>
#include <iostream>
#include <string>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    const auto method = object.get(name);
    if (!method.isCallable()) throw std::runtime_error(std::string("Missing probe method ") + name);
    return method.call(object, args);
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (std::size_t i = 0; i < values.size(); ++i) result.set(JSValue(i), values[i]);
    return result;
}

void row(const JSValue& rows, const Args& values) {
    call(rows, "push", {array(values)});
}

JSValue rgb(const JSValue& color) {
    return array({color.get("r"), color.get("g"), color.get("b")});
}

JSValue color(double r, double g, double b) {
    return nativeColorConstructor().construct({r, g, b});
}

JSValue uniform(const JSValue& pass, const char* name) {
    return pass.get("uniforms").get(name).get("value");
}

JSValue makeRenderer(const JSValue& rows) {
    auto renderer = JSValue::object();
    renderer.set("label", "");
    renderer.set("autoClear", true);
    renderer.set("autoClearColor", true);
    renderer.set("autoClearDepth", false);
    renderer.set("autoClearStencil", true);
    renderer.set("outputColorSpace", SRGBColorSpace);
    renderer.set("toneMapping", NoToneMapping);
    renderer.set("toneMappingExposure", 1);
    renderer.set("clearColor", color(0.25, 0.5, 0.75));
    renderer.set("clearAlpha", 0.75);
    renderer.set("getClearColor", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) {
        row(captured[0], {self.get("label"), "get color"});
        return call(args.at(0), "copy", {self.get("clearColor")});
    }, {rows}));
    renderer.set("getClearAlpha", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) {
        row(captured[0], {self.get("label"), "get alpha"});
        return self.get("clearAlpha");
    }, {rows}));
    renderer.set("setClearColor", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captured) -> JSValue {
        auto self = receiver;
        const auto current = self.get("clearColor");
        call(current, "set", {args.at(0)});
        const auto alpha = args.size() < 2 || args[1].isUndefined() ? JSValue(1) : args[1];
        self.set("clearAlpha", alpha);
        row(captured[0], {self.get("label"), "set color", rgb(current), alpha});
        return {};
    }, {rows}));
    renderer.set("setRenderTarget", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        const auto target = args.at(0);
        row(captured[0], {self.get("label"), "target", target.isObject() ? target.get("texture").get("name") : JSValue(nullptr)});
        return {};
    }, {rows}));
    renderer.set("clear", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        Args trace{self.get("label"), "clear", self.get("autoClear")};
        trace.insert(trace.end(), args.begin(), args.end());
        row(captured[0], trace);
        return {};
    }, {rows}));
    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        const auto material = args.at(0).get("material");
        row(captured[0], {self.get("label"), "draw", self.get("autoClear"), material.get("isRawShaderMaterial").toBoolean(),
            material.get("transparent"), uniform(material, "tDiffuse").get("name")});
        return {};
    }, {rows}));
    return renderer;
}

void trackDispose(const JSValue& pass, const JSValue& rows, const char* label, const JSValue& target = {}) {
    const auto makeListener = [&](const char* event) {
        return JSValue::function(+[](const JSValue&, const Args&, const Args& captured) -> JSValue {
            row(captured[0], {captured[1], captured[2]});
            return {};
        }, {rows, label, event});
    };
    if (target.isObject()) call(target, "addEventListener", {"dispose", makeListener("dispose target")});
    call(pass.get("material"), "addEventListener", {"dispose", makeListener("dispose material")});
    auto quad = pass.get("_fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) {
        row(captured[0], {captured[1], "dispose quad"});
        return captured[2].call(self);
    }, {rows, label, quad.get("dispose")}));
    call(pass, "dispose");
}

void track(const JSValue& resource, const JSValue& renderer, const JSValue& rows, const char* label) {
    const auto listener = JSValue::function(+[](const JSValue&, const Args&, const Args& captured) -> JSValue {
        row(captured[0], {captured[1].get("label"), "dispose", captured[2]});
        return {};
    }, {rows, renderer, label});
    call(resource, "addEventListener", {"dispose", listener});
}

void traceExtendedPasses(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    const Args draw{renderer, write, read};
    auto stencil = JSValue::object();
    stencil.set("setTest", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        row(captured[0], {captured[1].get("label"), "stencil", args.at(0)});
        return {};
    }, {rows, renderer}));
    auto buffers = JSValue::object();
    buffers.set("stencil", stencil);
    auto renderState = JSValue::object();
    renderState.set("buffers", buffers);
    renderer.set("state", renderState);
    renderer.set("label", "bloom");
    const auto bloom = nativeBloomPassConstructor().construct({0.5, 7, 1});
    call(bloom, "setSize", {12, 6});
    const auto targetX = bloom.get("_renderTargetX"), targetY = bloom.get("_renderTargetY");
    const auto convolution = bloom.get("materialConvolution"), combine = bloom.get("materialCombine");
    const auto defines = convolution.get("defines");
    const auto kernel = uniform(convolution, "cKernel");
    Args kernelValues;
    for (std::size_t i = 0; i < kernel.get("length").toNumber(); ++i) {
        kernelValues.emplace_back(std::round(kernel.get(JSValue(i)).toNumber() * 1e9));
    }
    row(rows, {"bloom", "state", bloom.get("needsSwap"), uniform(combine, "strength"), array(kernelValues),
        defines.get("KERNEL_SIZE_FLOAT"), defines.get("KERNEL_SIZE_INT"),
        targetX.get("width"), targetY.get("height"), targetX.get("texture").get("type")});
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto m = args.at(0).get("material");
        const auto offset = m.get("uniforms").get("uImageIncrement");
        const auto direction = offset.isUndefined() ? JSValue(nullptr) :
            array({offset.get("value").get("x"), offset.get("value").get("y")});
        row(captured[0], {"bloom", "draw", m.get("name"), uniform(m, "tDiffuse").get("name"), direction});
        return {};
    }, {rows}));
    call(bloom, "render", {renderer, write, read, 0.25, true});
    track(targetX, renderer, rows, "x");
    track(targetY, renderer, rows, "y");
    track(combine, renderer, rows, "combine");
    track(convolution, renderer, rows, "convolution");
    call(bloom, "dispose");

    renderer.set("label", "afterimage");
    auto window = JSValue::object();
    window.set("innerWidth", 60);
    window.set("innerHeight", 40);
    nativeGlobalObject().set("window", window);
    auto afterimage = nativeAfterimagePassConstructor().construct({0.5});
    const auto originalOld = afterimage.get("_textureOld"), originalComp = afterimage.get("_textureComp");
    originalOld.get("texture").set("name", "old");
    originalComp.get("texture").set("name", "comp");
    row(rows, {"afterimage", "initial", afterimage.get("damp"), originalOld.get("width"), originalOld.get("height"),
        originalOld.get("texture").get("magFilter"), originalComp.get("texture").get("type"), originalComp.get("depthBuffer")});
    afterimage.set("damp", 0.75);
    call(afterimage, "setSize", {12, 6});
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto m = args.at(0).get("material");
        if (m.get("uniforms").has("tOld"))
            row(captured[0], {"afterimage", "compose", uniform(m, "tOld").get("name"), uniform(m, "tNew").get("name")});
        else row(captured[0], {"afterimage", "copy", uniform(m, "tDiffuse").get("name")});
        return {};
    }, {rows}));
    afterimage.set("clear", true);
    call(afterimage, "render", draw);
    row(rows, {"afterimage", "swapped", originalComp.strictEquals(afterimage.get("_textureOld")),
        originalOld.strictEquals(afterimage.get("_textureComp"))});
    afterimage.set("renderToScreen", true);
    call(afterimage, "render", draw);
    row(rows, {"afterimage", "state", afterimage.get("damp"), originalOld.strictEquals(afterimage.get("_textureOld")),
        originalComp.strictEquals(afterimage.get("_textureComp")), originalOld.get("width"), originalComp.get("height")});
    track(originalOld, renderer, rows, "old");
    track(originalComp, renderer, rows, "comp");
    track(afterimage.get("compFsMaterial"), renderer, rows, "compose");
    track(afterimage.get("copyFsMaterial"), renderer, rows, "copy");
    call(afterimage, "dispose");

    renderer.set("label", "halftone");
    auto parent = JSValue::object();
    parent.set("shape", 4);
    auto params = JSValue::object(parent);
    params.set("radius", 3);
    params.set("greyscale", true);
    params.set("unknown", 21);
    auto halftone = nativeHalftonePassConstructor().construct({params});
    call(halftone, "setSize", {12, 6});
    row(rows, {"halftone", "state", uniform(halftone, "shape"), uniform(halftone, "radius"), uniform(halftone, "greyscale"),
        uniform(halftone, "width"), uniform(halftone, "height"), halftone.get("uniforms").hasOwn("unknown")});
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        row(captured[0], {"halftone", "draw", uniform(args.at(0).get("material"), "tDiffuse").get("name")});
        return {};
    }, {rows}));
    halftone.set("clear", true);
    call(halftone, "render", draw);
    halftone.set("renderToScreen", true);
    call(halftone, "render", draw);
    trackDispose(halftone, rows, "halftone");

    renderer.set("label", "transition");
    const auto object = [](const char* id) {
        auto value = JSValue::object();
        value.set("id", id);
        return value;
    };
    const auto sceneA = object("scene A"), sceneB = object("scene B");
    const auto cameraA = object("camera A"), cameraB = object("camera B");
    auto transition = nativeRenderTransitionPassConstructor().construct({sceneA, cameraA, sceneB, cameraB});
    const auto a = transition.get("_renderTargetA"), b = transition.get("_renderTargetB");
    a.get("texture").set("name", "a");
    b.get("texture").set("name", "b");
    call(transition, "setSize", {12, 6});
    call(transition, "setTransition", {0.25});
    call(transition, "useTexture", {false});
    call(transition, "setTexture", {read.get("texture")});
    call(transition, "setTextureThreshold", {0.5});
    const auto material = transition.get("material");
    row(rows, {"transition", "state", a.get("width"), b.get("height"), a.get("texture").get("type"), b.get("texture").get("type"),
        uniform(material, "mixRatio"), uniform(material, "useTexture"), uniform(material, "threshold"), uniform(material, "tMixTexture").get("name")});
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto object = args.at(0);
        if (object.strictEquals(captured[1]) || object.strictEquals(captured[2]))
            row(captured[0], {"transition", "scene", object.get("id"), args.at(1).get("id")});
        else {
            const auto m = object.get("material");
            row(captured[0], {"transition", "draw", uniform(m, "tDiffuse1").get("name"),
                uniform(m, "tDiffuse2").get("name"), uniform(m, "useTexture")});
        }
        return {};
    }, {rows, sceneA, sceneB}));
    call(transition, "render", {renderer, write});
    call(transition, "useTexture", {true});
    transition.set("renderToScreen", true);
    call(transition, "render", {renderer, write});
    track(material, renderer, rows, "material");
    track(a, renderer, rows, "a");
    track(b, renderer, rows, "b");
    call(transition, "dispose");
}
void traceLut(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    renderer.set("label", "lut");
    auto lut = nativeLUTPassConstructor().construct();
    const auto pushLut = [&](const char* label, const JSValue& expected) {
        row(rows, {"lut", label, lut.get("lut").strictEquals(expected), uniform(lut, "lutSize"), lut.get("intensity")});
    };
    pushLut("default", nullptr);
    const auto texture = nativeData3DTextureConstructor().construct({nullptr, 8, 8, 8});
    auto optionsPrototype = JSValue::object();
    optionsPrototype.set("intensity", 0);
    auto options = JSValue::object();
    options.setPrototype(optionsPrototype);
    options.set("lut", texture);
    const auto suppliedLut = nativeLUTPassConstructor().construct({options});
    row(rows, {"lut", "options", suppliedLut.get("lut").strictEquals(texture), uniform(suppliedLut, "lutSize"),
        suppliedLut.get("intensity"), suppliedLut.instanceOf(nativeLUTPassConstructor()), suppliedLut.get("material").get("name")});
    lut.set("lut", texture);
    texture.get("image").set("width", 16);
    lut.set("lut", texture);
    pushLut("same texture", texture);
    lut.set("lut", nullptr);
    lut.set("intensity", 0.25);
    pushLut("cleared", nullptr);
    lut.set("lut", texture);
    pushLut("rebound", texture);

    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto material = args.at(0).get("material");
        row(captured.at(0), {"lut", "draw", uniform(material, "tDiffuse").get("name"), uniform(material, "lutSize")});
        return {};
    }, {rows}));
    lut.set("clear", true);
    call(lut, "render", {renderer, write, read});
    lut.set("renderToScreen", true);
    call(lut, "render", {renderer, write, read});
    trackDispose(lut, rows, "lut");
    call(suppliedLut, "dispose");
}
void traceBokeh(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    renderer.set("label", "bokeh");
    auto bokehScene = JSValue::object();
    bokehScene.set("overrideMaterial", JSValue::object());
    auto bokehCamera = JSValue::object();
    bokehCamera.set("aspect", 3);
    bokehCamera.set("near", 0.125);
    bokehCamera.set("far", 32);
    JSValue missingParams;
    try { nativeBokehPassConstructor().construct({bokehScene, bokehCamera}); }
    catch (const JSTypeError&) { missingParams = "TypeError"; }
    row(rows, {"bokeh", "missing params", missingParams});
    auto bokehParams = JSValue::object();
    bokehParams.set("focus", JSValue(0));
    bokehParams.set("aperture", 0.5);
    auto bokeh = nativeBokehPassConstructor().construct({bokehScene, bokehCamera, bokehParams});
    const auto bokehTarget = bokeh.get("_renderTargetDepth");
    const auto bokehDepthTexture = bokehTarget.get("texture");
    const auto bokehDepthMaterial = bokeh.get("_materialDepth");
    const auto bokehMaterial = bokeh.get("materialBokeh");
    row(rows, {"bokeh", "initial", bokeh.get("needsSwap"),
        bokehTarget.get("width"), bokehTarget.get("height"), bokehDepthTexture.get("type"),
        bokehDepthTexture.get("minFilter"), bokehDepthTexture.get("magFilter"), bokehTarget.get("depthBuffer"),
        bokehDepthMaterial.get("depthPacking"), bokehDepthMaterial.get("blending"),
        bokeh.get("uniforms").strictEquals(bokehMaterial.get("uniforms")),
        uniform(bokeh, "tDepth").strictEquals(bokehDepthTexture),
        uniform(bokeh, "focus"), uniform(bokeh, "aperture"), uniform(bokeh, "maxblur"),
        uniform(bokeh, "aspect"), uniform(bokeh, "nearClip"), uniform(bokeh, "farClip")});
    call(bokeh, "setSize", {16, 8});
    row(rows, {"bokeh", "size", bokehTarget.get("width"), bokehTarget.get("height"), uniform(bokeh, "aspect")});
    renderer.set("autoClear", true);
    renderer.set("setClearAlpha", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        auto receiver = self;
        receiver.set("clearAlpha", args.at(0));
        row(captured[0], {self.get("label"), "set alpha", args.at(0)});
        return {};
    }, {rows}));
    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        const auto object = args.at(0);
        const auto pass = captured[3];
        if (object.strictEquals(captured[1]))
            row(captured[0], {"bokeh", "depth", args.at(1).strictEquals(captured[2]),
                object.get("overrideMaterial").strictEquals(pass.get("_materialDepth")), self.get("autoClear")});
        else
            row(captured[0], {"bokeh", "draw", object.get("material").strictEquals(pass.get("materialBokeh")),
                uniform(pass, "tColor").get("name"), uniform(pass, "nearClip"), uniform(pass, "farClip")});
        return {};
    }, {rows, bokehScene, bokehCamera, bokeh}));
    bokehCamera.set("near", 0.25);
    bokehCamera.set("far", 64);
    call(bokeh, "render", {renderer, write, read});
    row(rows, {"bokeh", "restored", bokehScene.get("overrideMaterial").isNull(), renderer.get("autoClear"),
        rgb(renderer.get("clearColor")), renderer.get("clearAlpha")});
    bokeh.set("renderToScreen", true);
    call(bokeh, "render", {renderer, write, read});
    track(bokehTarget, renderer, rows, "target");
    track(bokehDepthMaterial, renderer, rows, "depth material");
    track(bokehMaterial, renderer, rows, "bokeh material");
    auto bokehQuad = bokeh.get("_fsQuad");
    bokehQuad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) {
        row(captured[0], {"bokeh", "dispose", "quad"});
        return captured[1].call(self);
    }, {rows, bokehQuad.get("dispose")}));
    call(bokeh, "dispose");
}

void traceRenderPixelatedPass(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    renderer.set("label", "pixelated");
    const auto previousOverride = JSValue::object();
    auto scene = JSValue::object();
    scene.set("overrideMaterial", previousOverride);
    const auto camera = JSValue::object();
    auto options = JSValue::object();
    options.set("normalEdgeStrength", JSValue(0));
    options.set("depthEdgeStrength", 0.625);
    auto pass = nativeRenderPixelatedPassConstructor().construct({3, scene, camera, options});
    const auto beauty = pass.get("_beautyRenderTarget"), normal = pass.get("_normalRenderTarget");
    const auto beautyTexture = beauty.get("texture"), normalTexture = normal.get("texture");
    beauty.get("texture").set("name", "beauty");
    normal.get("texture").set("name", "normal");
    const auto normalMaterial = pass.get("_normalMaterial");
    const auto material = pass.get("pixelatedMaterial");
    row(rows, {"pixelated", "initial", pass.get("isPass"), pass.get("needsSwap"), pass.get("pixelSize"),
        pass.get("scene").strictEquals(scene), pass.get("camera").strictEquals(camera),
        pass.get("normalEdgeStrength"), pass.get("depthEdgeStrength"), beautyTexture.get("minFilter"),
        beautyTexture.get("magFilter"), beautyTexture.get("type"), beauty.get("depthTexture").get("isDepthTexture"),
        normalTexture.get("minFilter"), normalTexture.get("magFilter"), normalTexture.get("type"), normal.get("depthTexture"),
        normalMaterial.get("isMeshNormalMaterial"), pass.get("_fsQuad").get("material").strictEquals(material)});
    const auto resolution = [&] {
        const auto vector = uniform(material, "resolution");
        const auto full = pass.get("_resolution");
        row(rows, {"pixelated", "size", pass.get("pixelSize"), full.get("x"), full.get("y"),
            beauty.get("width"), beauty.get("height"), normal.get("width"), normal.get("height"),
            vector.get("x"), vector.get("y"), vector.get("z"), vector.get("w")});
    };
    call(pass, "setSize", {13, 7});
    resolution();
    call(pass, "setPixelSize", {4});
    resolution();
    call(pass, "setPixelSize", {JSValue(0)});
    const auto empty = uniform(material, "resolution");
    row(rows, {"pixelated", "zero pixel size", empty.get("x"), empty.get("y"),
        std::isinf(empty.get("z").toNumber()) && empty.get("z").toNumber() > 0,
        std::isinf(empty.get("w").toNumber()) && empty.get("w").toNumber() > 0});
    call(pass, "setPixelSize", {4});

    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto object = args.at(0);
        if (object.strictEquals(captured[1])) {
            const auto overrideMaterial = object.get("overrideMaterial");
            row(captured[0], {"pixelated", "scene", overrideMaterial.strictEquals(captured[2]),
                overrideMaterial.strictEquals(captured[3]), args.at(1).strictEquals(captured[4])});
        } else {
            const auto material = object.get("material");
            row(captured[0], {"pixelated", "draw", uniform(material, "tDiffuse").get("name"),
                uniform(material, "tDepth").strictEquals(captured[5].get("depthTexture")),
                uniform(material, "tNormal").get("name"), uniform(material, "normalEdgeStrength"),
                uniform(material, "depthEdgeStrength")});
        }
        return {};
    }, {rows, scene, previousOverride, normalMaterial, camera, beauty}));
    pass.set("clear", true);
    call(pass, "render", {renderer, write, read});
    row(rows, {"pixelated", "restored", scene.get("overrideMaterial").strictEquals(previousOverride)});
    pass.set("renderToScreen", true);
    pass.set("normalEdgeStrength", 0.125);
    pass.set("depthEdgeStrength", JSValue(0));
    call(pass, "render", {renderer, write, read});
    row(rows, {"pixelated", "restored", scene.get("overrideMaterial").strictEquals(previousOverride)});

    track(beauty, renderer, rows, "beauty");
    track(normal, renderer, rows, "normal");
    track(material, renderer, rows, "pixelated material");
    track(normalMaterial, renderer, rows, "normal material");
    auto quad = pass.get("_fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) {
        row(captured[0], {"pixelated", "dispose", "quad"});
        return captured[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
}

void traceGlitchAndCube(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    const Args draw{renderer, write, read};
    const auto quantize = [](const JSValue& value) { return std::round(value.toNumber() * 1e8); };
    renderer.set("label", "glitch");
    auto math = nativeGlobalBinding("Math");
    const auto restoreRandom = math.getOwnPropertyDescriptor("random");
    auto counter = JSValue::object();
    counter.set("cursor", 0);
    math.set("random", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures[0];
        const int cursor = static_cast<int>(state.get("cursor").toNumber()) + 1;
        state.set("cursor", cursor);
        return (cursor % 64) / 64.0;
    }, {counter}));
    try {
        auto glitch = nativeGlitchPassConstructor().construct({2});
        const auto texture = glitch.get("_heightMap");
        const auto image = texture.get("image");
        const auto data = image.get("data");
        Args texels;
        for (int i = 0; i < data.get("length").toNumber(); ++i) texels.emplace_back(quantize(data.get(JSValue(i))));
        row(rows, {"glitch", "initial", glitch.get("needsSwap"), glitch.get("goWild"), glitch.get("_curF"),
            glitch.get("_randX"), texture.get("format"), texture.get("type"), texture.get("version"),
            image.get("width"), image.get("height"), texture.strictEquals(uniform(glitch, "tDisp")),
            array(texels), counter.get("cursor")});
        renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            const auto material = args.at(0).get("material");
            Args trace{"glitch", "draw", uniform(material, "tDiffuse").get("name"), uniform(material, "byp")};
            for (const auto* name : {"seed", "amount", "angle", "seed_x", "seed_y", "distortion_x", "distortion_y"}) {
                trace.emplace_back(std::round(uniform(material, name).toNumber() * 1e8));
            }
            const auto& glitch = captures[1];
            trace.insert(trace.end(), {glitch.get("_curF"), glitch.get("_randX"), captures[2].get("cursor")});
            row(captures[0], trace);
            return {};
        }, {rows, glitch, counter}));
        glitch.set("clear", true);
        call(glitch, "render", draw);
        call(glitch, "render", draw);
        glitch.set("_curF", glitch.get("_randX").toNumber() - 1);
        glitch.set("renderToScreen", true);
        call(glitch, "render", draw);
        call(glitch, "render", draw);
        glitch.set("goWild", 1);
        call(glitch, "render", draw);
        track(glitch.get("material"), renderer, rows, "material");
        track(texture, renderer, rows, "texture");
        auto quad = glitch.get("_fsQuad");
        quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
            row(captures[0], {"glitch", "dispose", "quad"});
            return captures[1].call(self);
        }, {rows, quad.get("dispose")}));
        call(glitch, "dispose");
    } catch (...) {
        math.defineProperty("random", *restoreRandom);
        throw;
    }
    math.defineProperty("random", *restoreRandom);

    renderer.set("label", "cubetexture");
    const auto camera = nativePerspectiveCameraConstructor().construct({64, 2, 0.5, 20});
    call(camera.get("matrixWorld"), "makeRotationY", {math.get("PI")});
    auto texture = nativeCubeTextureConstructor().construct();
    auto cube = nativeCubeTexturePassConstructor().construct({camera, texture, 0.5});
    const auto mesh = cube.get("_cubeMesh");
    const auto material = mesh.get("material");
    const auto descriptor = material.getOwnPropertyDescriptor("envMap");
    row(rows, {"cubetexture", "initial", cube.get("needsSwap"), cube.get("opacity"), material.get("depthTest"),
        material.get("depthWrite"), material.get("side"), cube.get("_cubeScene").get("children").get("0").strictEquals(mesh),
        descriptor->enumerable.value_or(false), descriptor->configurable.value_or(false),
        material.get("envMap").strictEquals(uniform(material, "tCube"))});
    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& cube = captures[1];
        const auto material = cube.get("_cubeMesh").get("material");
        const auto camera = args.at(1);
        const auto rotor = camera.get("quaternion");
        row(captures[0], {"cubetexture", "draw", args.at(0).strictEquals(cube.get("_cubeScene")),
            camera.strictEquals(cube.get("_cubeCamera")), self.get("autoClear"), uniform(material, "tFlip"),
            uniform(material, "opacity"), material.get("transparent"), material.get("envMap").strictEquals(captures[2]),
            call(camera.get("projectionMatrix"), "equals", {cube.get("camera").get("projectionMatrix")}),
            std::round(rotor.get("y").toNumber() * 1e8), std::round(rotor.get("w").toNumber() * 1e8)});
        return {};
    }, {rows, cube, texture}));
    cube.set("clear", true);
    call(cube, "render", draw);
    row(rows, {"cubetexture", "after", renderer.get("autoClear")});
    texture.set("isRenderTargetTexture", true);
    cube.set("opacity", 1);
    cube.set("renderToScreen", true);
    call(cube, "render", draw);
    track(mesh.get("geometry"), renderer, rows, "geometry");
    track(material, renderer, rows, "material");
    call(cube, "dispose");
}
void traceSmaa(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    auto global = nativeGlobalObject();
    const auto oldImage = global.getOwnPropertyDescriptor("Image");
    global.set("Image", JSValue::constructor(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        return {};
    }, {}, "Image", 0));
    auto pass = nativeSMAAPassConstructor().construct();
    if (oldImage) global.defineProperty("Image", *oldImage);
    else global.erase("Image");
    renderer.set("label", "smaa");
    const auto area = pass.get("_areaTexture"), search = pass.get("_searchTexture");
    const auto lookup = [](const JSValue& texture) {
        return array({texture.get("name"), texture.get("image").get("src").get("length"),
            texture.get("magFilter"), texture.get("minFilter"), texture.get("generateMipmaps"),
            texture.get("flipY"), texture.get("version")});
    };
    row(rows, {"smaa", "lookup", lookup(area), lookup(search)});
    call(area.get("image"), "onload");
    call(search.get("image"), "onload");
    row(rows, {"smaa", "loaded", area.get("version"), search.get("version")});
    call(pass, "setSize", {12, 8});
    const auto targetState = [](const JSValue& target) {
        return array({target.get("width"), target.get("height"), target.get("depthBuffer"), target.get("texture").get("type")});
    };
    const auto edges = pass.get("_edgesRT"), weights = pass.get("_weightsRT");
    const auto edgeMat = pass.get("_materialEdges"), weightsMat = pass.get("_materialWeights"), blendMat = pass.get("_materialBlend");
    const auto resolution = [](const JSValue& material) { return call(uniform(material, "resolution"), "toArray"); };
    row(rows, {"smaa", "size", targetState(edges), targetState(weights),
        resolution(edgeMat), resolution(weightsMat), resolution(blendMat)});
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto uniforms = args.at(0).get("material").get("uniforms");
        const auto textureName = [&](const char* key) {
            const auto value = uniforms.get(key);
            return value.isUndefined() ? JSValue(nullptr) : value.get("value").get("name");
        };
        row(captured.at(0), {"smaa", "draw", textureName("tDiffuse"), textureName("tColor"),
            textureName("tArea"), textureName("tSearch")});
        return {};
    }, {rows}));
    pass.set("clear", true);
    renderer.set("autoClear", true);
    call(pass, "render", {renderer, write, read});
    pass.set("renderToScreen", true);
    call(pass, "render", {renderer, write, read});
    int id = 0;
    for (const auto& resource : {edges, weights, area, search, edgeMat, weightsMat, blendMat}) {
        const auto listener = JSValue::function(+[](const JSValue&, const Args&, const Args& captured) -> JSValue {
            row(captured.at(0), {"smaa", "dispose", captured.at(1)});
            return {};
        }, {rows, id++});
        call(resource, "addEventListener", {"dispose", listener});
    }
    call(pass, "dispose");
}

void traceSsaa(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    renderer.set("label", "ssaa");
    renderer.set("autoClear", true);
    call(renderer.get("clearColor"), "setRGB", {0.25, 0.5, 0.75});
    renderer.set("clearAlpha", 0.75);
    const auto scene = JSValue::object();
    const auto camera = nativePerspectiveCameraConstructor().construct();
    auto pass = nativeSSAARenderPassConstructor().construct({scene, camera});
    const auto material = pass.get("_copyMaterial");
    const auto uniforms = pass.get("_copyUniforms");
    call(pass, "setSize", {3, 4});
    row(rows, {"ssaa", "defaults", pass.get("sampleLevel"), pass.get("unbiased"), pass.get("stencilBuffer"),
        pass.get("clearColor"), pass.get("clearAlpha"), pass.get("needsSwap"), pass.get("_sampleRenderTarget"),
        material.get("transparent"), material.get("premultipliedAlpha"), material.get("depthTest"), material.get("depthWrite"),
        material.get("blending"), material.get("uniforms").strictEquals(uniforms)});
    pass.set("sampleLevel", 1);
    pass.set("stencilBuffer", true);
    pass.set("clearColor", color(0.5, 0.25, 0.125));
    pass.set("clearAlpha", 0.5);
    call(camera, "setViewOffset", {32, 16, 6, 3, 16, 8});
    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& rows = captures[0];
        const auto& scene = captures[1];
        const auto& camera = captures[2];
        const auto& material = captures[3];
        const auto& uniforms = captures[4];
        if (args.at(0).strictEquals(scene)) {
            Args record{"ssaa", "scene", self.get("autoClear"), args.at(1).strictEquals(camera)};
            const auto view = camera.get("view");
            for (const auto* key : {"enabled", "fullWidth", "fullHeight", "offsetX", "offsetY", "width", "height"})
                record.push_back(view.get(key));
            row(rows, record);
        } else {
            row(rows, {"ssaa", "copy", self.get("autoClear"), args.at(0).get("material").strictEquals(material),
                uniforms.get("tDiffuse").get("value").get("name"), uniforms.get("opacity").get("value")});
        }
        return {};
    }, {rows, scene, camera, material, uniforms}));

    call(pass, "render", {renderer, write, read});
    const auto target = pass.get("_sampleRenderTarget");
    const auto view = camera.get("view");
    row(rows, {"ssaa", "restored", view.get("enabled"), view.get("fullWidth"), view.get("fullHeight"),
        view.get("offsetX"), view.get("offsetY"), view.get("width"), view.get("height"),
        renderer.get("autoClear"), rgb(renderer.get("clearColor")), renderer.get("clearAlpha")});
    row(rows, {"ssaa", "sample target", target.get("width"), target.get("height"),
        target.get("stencilBuffer"), target.get("texture").get("type")});

    pass.set("stencilBuffer", false);
    pass.set("sampleLevel", -2);
    pass.set("unbiased", false);
    pass.set("renderToScreen", true);
    call(camera, "clearViewOffset");
    call(pass, "setSize", {12, 6});
    call(pass, "render", {renderer, write, read});
    row(rows, {"ssaa", "reused", target.strictEquals(pass.get("_sampleRenderTarget")),
        target.get("width"), target.get("height"), target.get("stencilBuffer"), camera.get("view").get("enabled")});
    track(target, renderer, rows, "target");
    track(material, renderer, rows, "material");
    auto quad = pass.get("_fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) {
        row(captures[0], {"ssaa", "dispose", "quad"});
        return captures[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
    row(rows, {"ssaa", "disposed target", pass.get("_sampleRenderTarget")});
}

void traceTaa(const JSValue& rows, const JSValue& write, const JSValue& read) {
    const auto scene = JSValue::object();
    auto camera = JSValue::object();
    camera.set("view", nullptr);
    auto pass = nativeTAARenderPassConstructor().construct({scene, camera});
    const auto events = JSValue::array();
    const auto state = JSValue::object();
    camera.set("setViewOffset", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        row(captures[0], {"view", args.at(0), args.at(1), args.at(2), args.at(3)});
        return {};
    }, {events}));
    camera.set("clearViewOffset", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        row(captures[0], {"clear view"});
        return {};
    }, {events}));
    auto renderer = JSValue::object();
    renderer.set("autoClear", true);
    renderer.set("clearColor", color(0.25, 0.5, 0.75));
    renderer.set("clearAlpha", 0.75);
    renderer.set("setRenderTarget", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("target", args.at(0).get("texture").get("name"));
        return {};
    }, {state}));
    renderer.set("clear", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        row(captures[0], {"clear", captures[1].get("target")});
        return {};
    }, {events, state}));
    renderer.set("getClearColor", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) {
        return call(args.at(0), "copy", {self.get("clearColor")});
    }));
    renderer.set("getClearAlpha", JSValue::function(+[](const JSValue& self, const Args&, const Args&) {
        return self.get("clearAlpha");
    }));
    renderer.set("setClearColor", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        call(self.get("clearColor"), "set", {args.at(0)});
        auto renderer = self;
        renderer.set("clearAlpha", args.at(1));
        return {};
    }));
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto object = args.at(0);
        const auto target = captures[1].get("target");
        if (object.strictEquals(captures[2])) {
            row(captures[0], {"scene", target});
        } else {
            const auto material = object.get("material");
            row(captures[0], {"copy", target, uniform(material, "opacity"), uniform(material, "tDiffuse").get("name")});
        }
        return {};
    }, {events, state, scene}));
    row(rows, {"taa", "defaults", pass.get("sampleLevel"), pass.get("accumulate"),
        pass.get("accumulateIndex"), pass.get("_holdRenderTarget")});
    const auto record = [&](const char* stage) {
        call(pass, "render", {renderer, write, read, 0.25});
        row(rows, {"taa", stage, pass.get("accumulateIndex"), renderer.get("autoClear"),
            rgb(renderer.get("clearColor")), renderer.get("clearAlpha"), call(events, "splice", {0})});
    };
    pass.set("accumulate", true);
    pass.set("sampleLevel", 1);
    record("first");
    record("second");
    const auto sample = pass.get("_sampleRenderTarget");
    const auto hold = pass.get("_holdRenderTarget");
    row(rows, {"taa", "targets", sample.get("depthBuffer"), hold.get("depthBuffer"),
        sample.get("texture").get("type"), hold.get("texture").get("type")});
    pass.set("sampleLevel", 5);
    record("finish");
    record("complete");
    call(pass, "setSize", {8, 4});
    row(rows, {"taa", "resize", sample.get("width"), sample.get("height"), hold.get("width"), hold.get("height")});
    pass.set("accumulate", false);
    pass.set("sampleLevel", 0);
    record("fallback");
    const auto pair = [&](const JSValue& resource, const char* label) {
        auto listener = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            row(captures[0], {"taa", "dispose", captures[1]});
            return {};
        }, {rows, label});
        call(resource, "addEventListener", {"dispose", listener});
    };
    pair(sample, "sample");
    pair(hold, "hold");
    pair(pass.get("_copyMaterial"), "material");
    call(pass, "dispose");
    row(rows, {"taa", "disposed", pass.get("_sampleRenderTarget").isNull(),
        pass.get("_holdRenderTarget").strictEquals(hold)});
}

void traceUnrealBloom(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    const auto ctor = nativeUnrealBloomPassConstructor();
    const auto resolution = nativeVector2Constructor().construct({31, 19});
    auto pass = ctor.construct({resolution, JSValue{}, 0.25, 0.75});
    const auto vec2 = [](const JSValue& v) { return array({v.get("x"), v.get("y")}); };
    const auto shape = [](const JSValue& t) {
        const auto texture = t.get("texture");
        return array({t.get("width"), t.get("height"), texture.get("type"),
            t.get("depthBuffer"), texture.get("generateMipmaps")});
    };
    const auto elements = [](const JSValue& values) {
        Args result;
        const auto count = values.get("length").toNumber();
        for (int i = 0; i < count; ++i) result.push_back(values.get(JSValue(i)));
        return result;
    };
    const auto shapes = [&](const char* name) {
        Args shapes;
        for (const auto& target : elements(pass.get(name))) shapes.push_back(shape(target));
        return array(shapes);
    };
    const auto materials = [&] {
        Args list;
        for (const auto& m : elements(pass.get("separableBlurMaterials"))) {
            Args row{m.get("defines").get("KERNEL_PAIRS"), vec2(uniform(m, "invSize")),
                std::round(uniform(m, "centerWeight").toNumber() * 1e10)};
            for (const auto* name : {"gaussianOffsets", "gaussianWeights"}) {
                for (const auto& v : elements(uniform(m, name))) row.emplace_back(std::round(v.toNumber() * 1e10));
            }
            list.push_back(array(row));
        }
        return array(list);
    };
    renderer.set("label", "unreal bloom");
    row(rows, {"unreal bloom", "initial", pass.get("needsSwap"), pass.get("strength"), pass.get("radius"), pass.get("threshold"),
        !pass.get("resolution").strictEquals(resolution), vec2(pass.get("resolution")), rgb(pass.get("clearColor")), pass.get("nMips"),
        shape(pass.get("renderTargetBright")), shapes("renderTargetsHorizontal"), shapes("renderTargetsVertical"),
        uniform(pass.get("compositeMaterial"), "bloomTintColors").strictEquals(pass.get("bloomTintColors")),
        pass.get("blendMaterial").get("premultipliedAlpha"), pass.get("blendMaterial").get("transparent")});
    row(rows, {"unreal bloom", "kernel", materials()});
    call(pass, "setSize", {27, 13});
    row(rows, {"unreal bloom", "size", shape(pass.get("renderTargetBright")), shapes("renderTargetsHorizontal"), materials()});
    pass.set("strength", 0.5);
    pass.set("radius", 0.125);
    pass.set("threshold", 0.625);
    auto stencil = JSValue::object();
    stencil.set("setTest", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        row(captured[0], {"unreal bloom", "stencil", args.at(0)});
        return {};
    }, {rows}));
    auto buffers = JSValue::object();
    buffers.set("stencil", stencil);
    auto state = JSValue::object();
    state.set("buffers", buffers);
    renderer.set("state", state);
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        const auto m = args.at(0).get("material");
        const auto& pass = captured[1];
        if (m.strictEquals(pass.get("_basic"))) {
            row(captured[0], {"unreal bloom", "background", m.get("map").get("name")});
        } else if (m.strictEquals(pass.get("materialHighPassFilter"))) {
            row(captured[0], {"unreal bloom", "highpass", uniform(m, "tDiffuse").get("name"), uniform(m, "luminosityThreshold")});
        } else if (m.strictEquals(pass.get("compositeMaterial"))) {
            Args values{"unreal bloom", "combine", uniform(m, "bloomStrength"), uniform(m, "bloomRadius")};
            for (const auto* name : {"blurTexture1", "blurTexture2", "blurTexture3", "blurTexture4", "blurTexture5"})
                values.push_back(uniform(m, name).get("name"));
            row(captured[0], values);
        } else if (m.strictEquals(pass.get("blendMaterial"))) {
            row(captured[0], {"unreal bloom", "blend", uniform(m, "tDiffuse").get("name")});
        } else {
            row(captured[0], {"unreal bloom", "blur", uniform(m, "colorTexture").get("name"),
                uniform(m, "direction").strictEquals(captured[2].get("BlurDirectionX")) ? "X" : "Y"});
        }
        return {};
    }, {rows, pass, ctor}));
    call(pass, "render", {renderer, write, read, 0, true});
    row(rows, {"unreal bloom", "restored", renderer.get("autoClear"), rgb(renderer.get("clearColor")), renderer.get("clearAlpha")});
    pass.set("renderToScreen", true);
    call(pass, "render", {renderer, write, read, 0, false});
    for (const auto* list : {"renderTargetsHorizontal", "renderTargetsVertical"}) {
        for (const auto& resource : elements(pass.get(list))) {
            const auto label = resource.get("texture").get("name").string();
            track(resource, renderer, rows, label.c_str());
        }
    }
    track(pass.get("renderTargetBright"), renderer, rows, "UnrealBloomPass.bright");
    int index = 0;
    for (const auto& material : elements(pass.get("separableBlurMaterials"))) {
        const auto label = "blur" + std::to_string(index++);
        track(material, renderer, rows, label.c_str());
    }
    track(pass.get("materialHighPassFilter"), renderer, rows, "highpass material");
    track(pass.get("compositeMaterial"), renderer, rows, "composite material");
    track(pass.get("blendMaterial"), renderer, rows, "blend material");
    track(pass.get("_basic"), renderer, rows, "basic material");
    auto quad = pass.get("_fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) -> JSValue {
        row(captured[0], {"unreal bloom", "dispose", "quad"});
        return captured[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
}
void traceGtao(const JSValue& rows, const JSValue& write, const JSValue& read) {
    const auto constructor = nativeGTAOPassConstructor();
    auto scene = nativeObject3DConstructor().construct();
    auto point = nativeObject3DConstructor().construct();
    point.set("isPoints", true);
    call(scene, "add", {point});
    const auto camera = nativePerspectiveCameraConstructor().construct({60, 2, 0.5, 50});
    auto math = nativeGlobalBinding("Math");
    const auto original = math.get("random");
    auto count = JSValue::object();
    count.set("value", 0);
    math.set("random", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto counter = captures[0];
        const double next = counter.get("value").toNumber() + 1;
        counter.set("value", next);
        return std::fmod(next * 31, 251) / 251;
    }, {count}));
    auto pass = constructor.construct({scene, camera, 12, 8});
    math.set("random", original);
    const auto normal = pass.get("normalRenderTarget");
    const auto ao = pass.get("gtaoMaterial");
    const auto pd = pass.get("pdMaterial");
    const auto data = pass.get("pdNoiseTexture").get("image").get("data");
    row(rows, {"gtao", "initial", pass.get("clear"), pass.get("needsSwap"), count.get("value"),
        data.get(JSValue(0)), data.get(JSValue(403)), data.get(JSValue(16253)),
        normal.get("depthTexture").get("format"), pass.get("gtaoMap").strictEquals(pass.get("pdRenderTarget").get("texture"))});
    const auto vec = nativeVector3Constructor();
    const auto box = nativeBox3Constructor().construct({vec.construct({-1,-2,-3}), vec.construct({1,2,3})});
    for (const auto& value : Args{box, box, nullptr, nullptr}) {
        call(pass, "setSceneClipBox", {value});
        row(rows, {"gtao", "clip", ao.get("defines").get("SCENE_CLIP_BOX"), ao.get("version"),
            uniform(ao, "sceneBoxMin").get("z")});
    }
    auto parameters = JSValue::object();
    parameters.set("radius", 0.25);
    parameters.set("samples", 8);
    parameters.set("screenSpaceRadius", true);
    call(pass, "updateGtaoMaterial", {parameters});
    parameters.set("rings", 4);
    parameters.set("radiusExponent", 3);
    call(pass, "updatePdMaterial", {parameters});
    row(rows, {"gtao", "parameters", uniform(ao, "radius"), ao.get("defines").get("SAMPLES"),
        ao.get("defines").get("SCREEN_SPACE_RADIUS"), ao.get("version"), uniform(pd, "radius"),
        pd.get("defines").get("SAMPLES"), pass.get("pdRings"), pass.get("pdRadiusExponent"), pd.get("version")});
    call(pass, "setSize", {16, 6});
    row(rows, {"gtao", "resize", normal.get("width"), pass.get("gtaoRenderTarget").get("height"),
        uniform(ao, "resolution").get("x"), uniform(pd, "resolution").get("y")});

    auto renderer = makeRenderer(rows);
    renderer.set("label", "gtao");
    renderer.set("setClearAlpha", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        auto receiver = self;
        receiver.set("clearAlpha", args.at(0));
        row(captured[0], {"gtao", "set alpha", args.at(0)});
        return {};
    }, {rows}));
    renderer.set("render", JSValue::function(+[](const JSValue& renderer, const Args& args, const Args& captured) -> JSValue {
        const auto& scene = captured[1];
        const auto& pass = captured[3];
        if (args.at(0).strictEquals(scene)) {
            row(captured[0], {"gtao", "normals", captured[2].get("visible"),
                scene.get("overrideMaterial").strictEquals(pass.get("normalMaterial")), renderer.get("autoClear")});
        } else {
            const auto material = args.at(0).get("material");
            for (const auto* label : {"gtaoMaterial", "pdMaterial", "depthRenderMaterial", "copyMaterial", "blendMaterial"}) {
                if (material.strictEquals(pass.get(label))) {
                    const auto entry = material.get("uniforms").get("tDiffuse");
                    const auto input = entry.isUndefined() ? JSValue{} : entry.get("value");
                    row(captured[0], {"gtao", "draw", label, input.isNull() || input.isUndefined() ? JSValue(nullptr) : input.get("name"),
                        renderer.get("autoClear")});
                    break;
                }
            }
        }
        return {};
    }, {rows, scene, point, pass}));
    for (const auto* key : {"normalRenderTarget", "gtaoRenderTarget", "pdRenderTarget"})
        pass.get(key).get("texture").set("name", key);
    for (const auto* name : {"Off", "Default", "AO", "Depth", "Diffuse", "Denoise", "Normal"}) {
        pass.set("output", constructor.get("OUTPUT").get(name));
        pass.set("renderToScreen", std::string_view(name) == "AO");
        row(rows, {"gtao", "mode", name});
        call(pass, "render", {renderer, write, read});
        row(rows, {"gtao", "restored", point.get("visible"), scene.get("overrideMaterial").isNull(),
            renderer.get("autoClear"), renderer.get("clearAlpha"), pass.get("_visibilityCache").get("length")});
    }
    const auto depth = nativeDepthTextureConstructor().construct();
    call(pass, "setGBuffer", {depth});
    row(rows, {"gtao", "external", pass.get("_renderGBuffer"), uniform(ao, "tDepth").strictEquals(depth),
        uniform(ao, "tNormal").isUndefined(), ao.get("defines").get("NORMAL_VECTOR_TYPE")});
    call(pass, "render", {renderer, write, read});
    call(pass, "setGBuffer");
    row(rows, {"gtao", "internal", pass.get("_renderGBuffer"), pass.get("normalRenderTarget").strictEquals(normal),
        pd.get("defines").get("NORMAL_VECTOR_TYPE")});
    for (const auto* label : {"gtaoNoiseTexture", "pdNoiseTexture", "normalRenderTarget", "gtaoRenderTarget",
                            "pdRenderTarget", "normalMaterial", "gtaoMaterial", "pdMaterial", "copyMaterial",
                            "depthRenderMaterial", "blendMaterial"}) track(pass.get(label), renderer, rows, label);
    call(pass, "dispose");
}
void traceSao(const JSValue& rows, const JSValue& write, const JSValue& read) {
    auto renderer = makeRenderer(rows);
    renderer.set("label", "sao");
    renderer.set("setClearAlpha", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        auto receiver = self;
        receiver.set("clearAlpha", args.at(0));
        row(captured[0], {"sao", "set alpha", args.at(0)});
        return {};
    }, {rows}));

    auto scene = JSValue::object();
    scene.set("overrideMaterial", JSValue::object());
    auto camera = nativePerspectiveCameraConstructor().construct({45, 2, 0.25, 64});
    const auto resolution = nativeVector2Constructor().construct({12, 6});
    auto pass = nativeSAOPassConstructor().construct({scene, camera, resolution});
    const auto params = pass.get("params");
    const auto normal = pass.get("normalRenderTarget");
    const auto ao = pass.get("saoRenderTarget");
    const auto blur = pass.get("blurIntermediateRenderTarget");
    const auto depth = normal.get("depthTexture");
    const auto aoMaterial = pass.get("saoMaterial");
    const auto vBlur = pass.get("vBlurMaterial");
    const auto hBlur = pass.get("hBlurMaterial");
    const auto copy = pass.get("materialCopy");
    auto normalTexture = normal.get("texture");
    normalTexture.set("name", "normal");
    ao.get("texture").set("name", "ao");
    blur.get("texture").set("name", "blur");
    row(rows, {"sao", "initial", pass.get("clear"), pass.get("needsSwap"), !pass.get("resolution").strictEquals(resolution),
        normal.get("width"), normal.get("height"), ao.get("depthBuffer"), blur.get("depthBuffer"),
        normalTexture.get("type"), normalTexture.get("minFilter"), normalTexture.get("magFilter"), depth.get("format"),
        depth.get("type"), uniform(aoMaterial, "tNormal").strictEquals(normalTexture), uniform(aoMaterial, "tDepth").strictEquals(depth),
        uniform(vBlur, "tDepth").strictEquals(depth), uniform(hBlur, "tDepth").strictEquals(depth),
        uniform(vBlur, "tDiffuse").strictEquals(ao.get("texture")), uniform(hBlur, "tDiffuse").strictEquals(blur.get("texture")),
        aoMaterial.get("defines").get("PERSPECTIVE_CAMERA")});

    camera.set("fov", 60);
    call(camera, "updateProjectionMatrix");
    call(pass, "setSize", {16, 8});
    const auto matrix = uniform(aoMaterial, "cameraInverseProjectionMatrix");
    const auto cameraInverse = camera.get("projectionMatrixInverse");
    row(rows, {"sao", "resize", normal.get("width"), normal.get("height"), ao.get("width"), blur.get("height"),
        uniform(aoMaterial, "size").get("x"), uniform(vBlur, "size").get("y"), uniform(hBlur, "size").get("x"),
        !matrix.strictEquals(cameraInverse), call(matrix, "equals", {cameraInverse}),
        uniform(aoMaterial, "cameraProjectionMatrix").strictEquals(camera.get("projectionMatrix"))});

    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captured) -> JSValue {
        const auto object = args.at(0);
        const auto pass = captured[3];
        if (object.strictEquals(captured[1])) {
            row(captured[0], {"sao", "normal draw", self.get("autoClear"), args.at(1).strictEquals(captured[2]),
                object.get("overrideMaterial").strictEquals(pass.get("normalMaterial"))});
            return {};
        }
        const auto material = object.get("material");
        for (const auto* label : {"saoMaterial", "vBlurMaterial", "hBlurMaterial", "materialCopy"}) {
            if (material.strictEquals(pass.get(label))) {
                const auto entry = material.get("uniforms").get("tDiffuse");
                const auto input = entry.isObject() ? entry.get("value") : JSValue(nullptr);
                row(captured[0], {"sao", "quad draw", label, self.get("autoClear"), material.get("blending"),
                    input.isObject() ? input.get("name") : JSValue(nullptr)});
                break;
            }
        }
        return {};
    }, {rows, scene, camera, pass}));

    const auto output = nativeSAOPassConstructor().get("OUTPUT");
    auto settings = params;
    settings.set("saoBias", 0.75);
    settings.set("saoBlurDepthCutoff", 0.125);
    settings.set("saoBlurRadius", 3.75);
    const auto afterRender = [&](const char* label, const JSValue& previousOffsets) {
        const auto vOffsets = uniform(vBlur, "sampleUvOffsets");
        const auto hOffsets = uniform(hBlur, "sampleUvOffsets");
        const auto lastV = vOffsets.get(JSValue(3));
        const auto lastH = hOffsets.get(JSValue(3));
        row(rows, {"sao", label, params.get("saoBlurRadius"), vBlur.get("defines").get("KERNEL_RADIUS"),
            vOffsets.get("length"), lastV.get("x"), lastV.get("y"), lastH.get("x"), lastH.get("y"),
            vOffsets.strictEquals(previousOffsets), vBlur.get("version"), hBlur.get("version"),
            uniform(aoMaterial, "bias"), uniform(aoMaterial, "cameraNear"), uniform(aoMaterial, "cameraFar"),
            uniform(vBlur, "depthCutoff"), uniform(hBlur, "depthCutoff"), copy.get("version"),
            scene.get("overrideMaterial").isNull(), renderer.get("autoClear"), rgb(renderer.get("clearColor")), renderer.get("clearAlpha")});
    };

    call(pass, "render", {renderer, write, read});
    afterRender("default", JSValue());
    const auto offsets = uniform(vBlur, "sampleUvOffsets");
    settings.set("saoBlurRadius", 3.25);
    settings.set("output", output.get("SAO"));
    pass.set("renderToScreen", true);
    call(pass, "render", {renderer, write, read});
    afterRender("ao screen", offsets);

    settings.set("saoBlur", false);
    settings.set("saoBlurStdDev", 2);
    settings.set("output", output.get("Normal"));
    pass.set("renderToScreen", false);
    renderer.set("autoClear", false);
    call(pass, "render", {renderer, write, read});
    afterRender("normal without blur", offsets);

    for (const auto* name : {"saoRenderTarget", "blurIntermediateRenderTarget", "normalRenderTarget",
            "normalMaterial", "saoMaterial", "vBlurMaterial", "hBlurMaterial", "materialCopy"}) {
        track(pass.get(name), renderer, rows, name);
    }
    auto quad = pass.get("fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captured) {
        row(captured[0], {"sao", "dispose", "quad"});
        return captured[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
}

void traceSsao(const JSValue& rows, const JSValue& write, const JSValue& read) {
    auto scene = nativeObject3DConstructor().construct();
    auto points = nativeObject3DConstructor().construct();
    auto hiddenLine = nativeObject3DConstructor().construct();
    points.set("isPoints", true);
    hiddenLine.set("isLine2", true);
    hiddenLine.set("visible", false);
    call(scene, "add", {points, hiddenLine});
    auto camera = nativePerspectiveCameraConstructor().construct({60, 2, 0.5, 50});

    auto math = nativeGlobalBinding("Math");
    const auto oldRandom = math.getOwnPropertyDescriptor("random");
    auto counter = JSValue::object();
    counter.set("value", 0);
    math.set("random", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        auto state = captures[0];
        const auto count = state.get("value").toNumber() + 1;
        state.set("value", count);
        return std::fmod(count * 31, 251) / 251;
    }, {counter}));
    const auto constructor = nativeSSAOPassConstructor();
    JSValue pass;
    try {
        pass = constructor.construct({scene, camera, 12, 8, 4});
    } catch (...) {
        math.defineProperty("random", *oldRandom);
        throw;
    }
    math.defineProperty("random", *oldRandom);

    const auto quantize = [](const JSValue& value) { return std::floor(value.toNumber() * 1e8 + 0.5); };
    const auto kernel = pass.get("kernel");
    Args samples;
    for (int i = 0; i < 4; ++i) {
        const auto sample = kernel.get(JSValue(i));
        samples.emplace_back(array({quantize(sample.get("x")), quantize(sample.get("y")), quantize(sample.get("z"))}));
    }
    const auto noise = pass.get("noiseTexture");
    const auto image = noise.get("image");
    const auto data = image.get("data");
    Args texels;
    for (int i = 0; i < 16; ++i) texels.emplace_back(quantize(data.get(JSValue(i))));
    row(rows, {"ssao", "initial", pass.get("clear"), pass.get("needsSwap"), pass.get("width"), pass.get("height"),
        pass.get("kernelRadius"), pass.get("minDistance"), pass.get("maxDistance"), constructor.get("length"),
        call(nativeGlobalBinding("Object"), "keys", {constructor.get("OUTPUT")}),
        pass.get("ssaoMaterial").get("defines").get("KERNEL_SIZE"), array(samples), array(texels),
        noise.get("format"), noise.get("type"), noise.get("wrapS"), noise.get("wrapT"), noise.get("version"),
        image.get("width"), image.get("height"),
        kernel.strictEquals(uniform(pass.get("ssaoMaterial"), "kernel")),
        noise.strictEquals(uniform(pass.get("ssaoMaterial"), "tNoise"))});

    const auto normal = pass.get("normalRenderTarget");
    const auto ssao = pass.get("ssaoRenderTarget");
    const auto blur = pass.get("blurRenderTarget");
    auto depth = normal.get("depthTexture");
    normal.get("texture").set("name", "ssao normal");
    ssao.get("texture").set("name", "ssao raw");
    blur.get("texture").set("name", "ssao blur");
    depth.set("name", "ssao depth");
    call(pass, "setSize", {7, 5});
    const auto resolution = uniform(pass.get("ssaoMaterial"), "resolution");
    row(rows, {"ssao", "size", normal.get("width"), ssao.get("height"), blur.get("width"),
        depth.get("format"), depth.get("type"), normal.get("depthBuffer"), ssao.get("depthBuffer"),
        resolution.get("x"), resolution.get("y")});

    auto renderer = makeRenderer(rows);
    renderer.set("label", "ssao");
    renderer.set("setClearAlpha", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captured) -> JSValue {
        auto self = receiver;
        self.set("clearAlpha", args.at(0));
        row(captured[0], {"ssao", "set alpha", args.at(0)});
        return {};
    }, {rows}));
    renderer.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& pass = captures[1];
        if (args.at(0).strictEquals(pass.get("scene"))) {
            row(captures[0], {"ssao", "scene", args.at(0).get("overrideMaterial").strictEquals(pass.get("normalMaterial")),
                !captures[2].get("visible").toBoolean(), !captures[3].get("visible").toBoolean(), self.get("autoClear")});
        } else {
            const auto material = args.at(0).get("material");
            for (const auto* name : {"ssaoMaterial", "blurMaterial", "depthRenderMaterial", "copyMaterial"}) {
                if (material.strictEquals(pass.get(name))) {
                    const auto diffuse = material.get("uniforms").get("tDiffuse");
                    const auto source = diffuse.isObject() ? diffuse.get("value") : JSValue{};
                    row(captures[0], {"ssao", "draw", name, material.get("blending"),
                        source.isObject() ? source.get("name") : JSValue{}});
                }
            }
        }
        return {};
    }, {rows, pass, points, hiddenLine}));
    const auto draw = Args{renderer, write, read};
    for (int mode = 0; mode < 5; ++mode) {
        pass.set("output", mode);
        pass.set("renderToScreen", mode == 4);
        call(pass, "render", draw);
        row(rows, {"ssao", "restored", mode, points.get("visible"), hiddenLine.get("visible"),
            scene.get("overrideMaterial").isNull(), renderer.get("autoClear"), renderer.get("clearAlpha"),
            pass.get("_visibilityCache").get("length")});
    }
    for (const auto* name : {"normalRenderTarget", "ssaoRenderTarget", "blurRenderTarget", "normalMaterial",
            "ssaoMaterial", "blurMaterial", "copyMaterial", "depthRenderMaterial", "noiseTexture"}) {
        track(pass.get(name), renderer, rows, name);
    }
    call(pass, "dispose");
}

void traceOutline(JSValue renderer, const JSValue& rows, const JSValue& write, const JSValue& read) {
    const auto ctor = nativeOutlinePassConstructor();
    const auto object = nativeObject3DConstructor();
    auto scene = object.construct({});
    const auto background = color(0.125, 0.25, 0.5);
    const auto originalMaterial = JSValue::object();
    scene.set("background", background);
    scene.set("overrideMaterial", originalMaterial);
    const auto selectedGroup = object.construct({});
    const auto makeObject = [&](const char* flag, bool visible) {
        auto node = object.construct({});
        node.set(flag, true);
        node.set("visible", visible);
        return node;
    };
    const auto selected = makeObject("isMesh", true), selectedHidden = makeObject("isMesh", false);
    const auto mesh = makeObject("isMesh", true), hidden = makeObject("isMesh", false);
    const auto sprite = makeObject("isSprite", true), points = makeObject("isPoints", true);
    const auto line = makeObject("isLine", false), line2 = makeObject("isLine2", true);
    call(selectedGroup, "add", {selected, selectedHidden, points});
    call(scene, "add", {selectedGroup, mesh, hidden, sprite, line, line2});
    const auto nodes = array({selected, selectedHidden, mesh, hidden, sprite, points, line, line2});
    const auto selection = array({selectedGroup, selected});
    const auto camera = nativePerspectiveCameraConstructor().construct({60, 1, 0.25, 8});
    const auto ortho = nativeOrthographicCameraConstructor().construct({});
    const auto resolution = nativeVector2Constructor().construct({31, 19});
    auto pass = ctor.construct({resolution, scene, camera, selection});
    const auto defaultPass = ctor.construct({JSValue{}, scene, ortho});
    const auto vec2 = [](const JSValue& v) { return array({v.get("x"), v.get("y")}); };
    const auto targets = {
        "renderTargetMaskBuffer", "renderTargetDepthBuffer", "renderTargetMaskDownSampleBuffer",
        "renderTargetBlurBuffer1", "renderTargetBlurBuffer2", "renderTargetEdgeBuffer1", "renderTargetEdgeBuffer2"
    };
    const auto describeTargets = [&] {
        Args results;
        for (const char* key : targets) {
            const auto t = pass.get(key), texture = t.get("texture");
            results.push_back(array({texture.get("name"), t.get("width"), t.get("height"), texture.get("type"),
                t.get("depthBuffer"), texture.get("generateMipmaps")}));
        }
        return array(results);
    };
    const auto state = [](const JSValue& nodes) {
        Args visible;
        for (int i = 0; i < nodes.get("length").toNumber(); ++i)
            visible.push_back(nodes.get(JSValue(i)).get("visible"));
        return array(visible);
    };
    renderer.set("label", "outline");
    row(rows, {"outline", "initial", pass.get("needsSwap"), pass.get("enabled"),
        pass.get("selectedObjects").strictEquals(selection), !pass.get("resolution").strictEquals(resolution),
        vec2(defaultPass.get("resolution")), defaultPass.get("selectedObjects").get("length"),
        rgb(pass.get("visibleEdgeColor")), rgb(pass.get("hiddenEdgeColor")), pass.get("edgeGlow"),
        pass.get("edgeThickness"), pass.get("edgeStrength"), pass.get("usePatternTexture"),
        pass.get("patternTexture"), pass.get("downSampleRatio"), pass.get("pulsePeriod"), describeTargets()});
    row(rows, {"outline", "depth shaders",
        pass.get("depthMaterial").get("depthPacking"), pass.get("depthMaterial").get("side"),
        pass.get("depthMaterial").get("blending"), pass.get("prepareMaskMaterial").get("side"),
        pass.get("prepareMaskMaterial").get("fragmentShader").string().find("perspectiveDepthToViewZ") != std::string::npos,
        defaultPass.get("prepareMaskMaterial").get("fragmentShader").string().find("orthographicDepthToViewZ") != std::string::npos});
    pass.set("downSampleRatio", 3);
    call(pass, "setSize", {35, 22});
    row(rows, {"outline", "size", vec2(pass.get("resolution")), describeTargets(),
        vec2(uniform(pass.get("separableBlurMaterial1"), "texSize")),
        vec2(uniform(pass.get("separableBlurMaterial2"), "texSize"))});
    pass.set("edgeThickness", 2.5);
    pass.set("edgeStrength", 4);
    pass.set("edgeGlow", 0.5);
    pass.set("usePatternTexture", true);
    pass.set("patternTexture", write.get("texture"));
    pass.set("pulsePeriod", 1);
    pass.set("renderToScreen", true);

    auto stencil = JSValue::object();
    stencil.set("setTest", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        row(captures[0], {"outline", "stencil", args.at(0)});
        return {};
    }, {rows}));
    auto buffers = JSValue::object();
    buffers.set("stencil", stencil);
    auto renderState = JSValue::object();
    renderState.set("buffers", buffers);
    renderer.set("state", renderState);
    renderer.set("render", JSValue::function(+[](const JSValue&, const Args& a, const Args& c) -> JSValue {
        const auto& rows = c[0];
        const auto& pass = c[1];
        const auto& scene = c[2];
        const auto& nodes = c[3];
        const auto& ctor = c[4];
        if (a.at(0).strictEquals(scene)) {
            Args visible;
            for (int i = 0; i < nodes.get("length").toNumber(); ++i)
                visible.push_back(nodes.get(JSValue(i)).get("visible"));
            const auto m = scene.get("overrideMaterial");
            const bool depth = m.strictEquals(pass.get("depthMaterial"));
            row(rows, {"outline", depth ? "depth objects" : "mask objects", scene.get("background").isNull(),
                pass.get("_selectionCache").get("size"), array(visible)});
            if (!depth) {
                const auto nearFar = uniform(m, "cameraNearFar");
                row(rows, {"outline", "compare depth", nearFar.get("x"), nearFar.get("y"),
                    uniform(m, "depthTexture").get("name"),
                    uniform(m, "textureMatrix").strictEquals(pass.get("textureMatrix"))});
            }
        } else {
            const auto m = a.at(0).get("material");
            if (m.strictEquals(pass.get("materialCopy"))) {
                row(rows, {"outline", "copy texture", uniform(m, "tDiffuse").get("name")});
            } else if (m.strictEquals(pass.get("edgeDetectionMaterial"))) {
                row(rows, {"outline", "edges", uniform(m, "maskTexture").get("name"),
                    rgb(uniform(m, "visibleEdgeColor")), rgb(uniform(m, "hiddenEdgeColor"))});
            } else if (m.strictEquals(pass.get("overlayMaterial"))) {
                row(rows, {"outline", "overlay", uniform(m, "maskTexture").get("name"),
                    uniform(m, "edgeTexture1").get("name"), uniform(m, "edgeTexture2").get("name"),
                    uniform(m, "patternTexture").get("name"), uniform(m, "edgeStrength"),
                    uniform(m, "edgeGlow"), uniform(m, "usePatternTexture")});
            } else {
                row(rows, {"outline", "blur", uniform(m, "colorTexture").get("name"),
                    uniform(m, "direction").strictEquals(ctor.get("BlurDirectionX")) ? "X" : "Y",
                    uniform(m, "kernelRadius")});
            }
        }
        return {};
    }, {rows, pass, scene, nodes, ctor}));
    auto performance = nativeGlobalBinding("performance");
    const auto originalNow = performance.get("now");
    performance.set("now", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        return 314.1592653589793;
    }));
    call(pass, "render", {renderer, write, read, 0, true});
    performance.set("now", originalNow);
    row(rows, {"outline", "restored", renderer.get("autoClear"), rgb(renderer.get("clearColor")),
        renderer.get("clearAlpha"), scene.get("background").strictEquals(background),
        scene.get("overrideMaterial").strictEquals(originalMaterial), pass.get("_selectionCache").get("size"),
        pass.get("_visibilityCache").get("size"), state(nodes)});
    pass.set("selectedObjects", JSValue::array());
    call(pass, "render", {renderer, write, read, 0, true});
    for (const char* key : targets) track(pass.get(key), renderer, rows, key);
    for (const char* key : {"depthMaterial", "prepareMaskMaterial", "edgeDetectionMaterial",
            "separableBlurMaterial1", "separableBlurMaterial2", "overlayMaterial", "materialCopy"})
        track(pass.get(key), renderer, rows, key);
    auto quad = pass.get("_fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        row(captures[0], {"outline", "dispose", "quad"});
        return captures[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
}

void traceSsr(const JSValue& rows, const JSValue& write, const JSValue& read) {
    auto scene = nativeSceneConstructor().construct();
    const auto camera = nativePerspectiveCameraConstructor().construct();
    const auto mesh = nativeMeshConstructor();
    const auto selected = mesh.construct(), unselected = mesh.construct();
    auto hidden = mesh.construct();
    const auto background = color(0.125, 0.25, 0.5);
    hidden.set("visible", false);
    scene.set("background", background);
    const auto savedMaterials = array({selected.get("material"), unselected.get("material"), hidden.get("material")});
    call(scene, "add", {selected, unselected, hidden});
    const auto selects = array({selected});
    const auto ownRenderer = JSValue::object();
    auto groundReflector = JSValue::object();
    groundReflector.set("visible", false);
    groundReflector.set("doRender", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) {
        row(captures[0], {"ssr", "ground reflector", args[0].strictEquals(captures[1]), args[1].strictEquals(captures[2]),
            args[2].strictEquals(captures[3]), self.get("visible")});
        return JSValue{};
    }, {rows, ownRenderer, scene, camera}));
    const auto constructor = nativeSSRPassConstructor();
    auto options = JSValue::object();
    options.set("renderer", ownRenderer);
    options.set("scene", scene);
    options.set("camera", camera);
    options.set("width", 11);
    options.set("height", 9);
    options.set("selects", selects);
    options.set("bouncing", true);
    options.set("groundReflector", groundReflector);
    auto pass = constructor.construct({options});
    const auto targets = {"beautyRenderTarget", "prevRenderTarget", "normalRenderTarget", "metalnessRenderTarget",
        "ssrRenderTarget", "blurRenderTarget", "blurRenderTarget2"};
    const auto materials = {"ssrMaterial", "blurMaterial", "blurMaterial2", "copyMaterial", "depthRenderMaterial",
        "normalMaterial", "metalnessOnMaterial", "metalnessOffMaterial"};
    for (const auto* key : targets) pass.get(key).get("texture").set("name", key);
    for (const auto* key : materials) pass.get(key).set("name", key);
    auto depth = pass.get("beautyRenderTarget").get("depthTexture");
    depth.set("name", "beautyDepth");
    const auto ssr = pass.get("ssrMaterial");
    const auto defines = ssr.get("defines");
    const auto textureName = [&] { return uniform(ssr, "tDiffuse").get("name"); };
    Args descriptors;
    for (const auto* key : {"selects", "bouncing", "distanceAttenuation", "fresnel", "infiniteThick"}) {
        const auto d = pass.getOwnPropertyDescriptor(key).value();
        descriptors.push_back(array({d.enumerable.value_or(false), d.configurable.value_or(false),
            d.getter->get("name"), d.setter->get("name")}));
    }
    const auto output = constructor.get("OUTPUT");
    Args entries;
    for (const auto& key : output.ownPropertyKeys()) entries.push_back(array({key, output.get(key)}));
    row(rows, {"ssr", "initial", pass.get("clear"), pass.get("needsSwap"), pass.get("selective"), pass.get("blur"),
        pass.get("bouncing"), pass.get("resolutionScale"), pass.get("distanceAttenuation"), pass.get("fresnel"),
        pass.get("infiniteThick"), pass.get("opacity"), pass.get("maxDistance"), pass.get("thickness"),
        ssr.get("version"), defines.get("MAX_STEP"), textureName(), depth.get("type"), array(descriptors), array(entries)});
    pass.set("bouncing", true);
    row(rows, {"ssr", "same bounce", textureName()});
    pass.set("bouncing", false);
    row(rows, {"ssr", "no bounce", textureName()});
    pass.set("bouncing", true);
    row(rows, {"ssr", "bounce enabled", textureName()});
    pass.set("selects", selects);
    row(rows, {"ssr", "same selects", pass.get("selective"), defines.get("SELECTIVE"), ssr.get("version")});
    pass.set("selects", nullptr);
    row(rows, {"ssr", "no selects", pass.get("selective"), defines.get("SELECTIVE"), ssr.get("version")});
    pass.set("selects", selects);
    pass.set("distanceAttenuation", false);
    pass.set("fresnel", false);
    pass.set("infiniteThick", true);
    pass.set("infiniteThick", true);
    row(rows, {"ssr", "defines", pass.get("selective"), defines.get("SELECTIVE"), defines.get("DISTANCE_ATTENUATION"),
        defines.get("FRESNEL"), defines.get("INFINITE_THICK"), ssr.get("version")});
    pass.set("resolutionScale", 0.5);
    Args sizes, resolutions;
    for (const auto* key : targets) sizes.push_back(array({pass.get(key).get("width"), pass.get(key).get("height")}));
    for (const auto* key : {"ssrMaterial", "blurMaterial", "blurMaterial2"})
        resolutions.push_back(call(uniform(pass.get(key), "resolution"), "toArray"));
    row(rows, {"ssr", "scaled", pass.get("width"), pass.get("height"), pass.get("resolutionScale"),
        defines.get("MAX_STEP"), ssr.get("version"), array(sizes), array(resolutions)});

    auto fake = JSValue::object();
    fake.set("autoClear", true);
    fake.set("color", call(background, "clone"));
    fake.set("alpha", 0.75);
    fake.set("target", nullptr);
    fake.set("setRenderTarget", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) {
        auto receiver = self;
        const auto target = args[0];
        receiver.set("target", target);
        row(captures[0], {"ssr", "target", target.isNull() ? JSValue(nullptr) : target.get("texture").get("name")});
        return JSValue{};
    }, {rows}));
    fake.set("getClearColor", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) {
        return call(args[0], "copy", {self.get("color")});
    }));
    fake.set("getClearAlpha", JSValue::function(+[](const JSValue& self, const Args&, const Args&) {
        return self.get("alpha");
    }));
    fake.set("setClearColor", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) {
        auto receiver = self;
        call(self.get("color"), "set", {args[0]});
        receiver.set("alpha", 1);
        return JSValue{};
    }));
    fake.set("setClearAlpha", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) {
        auto receiver = self;
        receiver.set("alpha", args[0]);
        return JSValue{};
    }));
    fake.set("clear", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) {
        row(captures[0], {"ssr", "clear", self.get("autoClear"), rgb(self.get("color")), self.get("alpha")});
        return JSValue{};
    }, {rows}));
    fake.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) {
        const auto& scene = captures[1];
        if (args[0].strictEquals(scene)) {
            const auto overrideMaterial = scene.get("overrideMaterial");
            row(captures[0], {"ssr", "scene", self.get("target").get("texture").get("name"), self.get("autoClear"),
                args[1].strictEquals(captures[2]), captures[3].get("visible"),
                overrideMaterial.isNull() ? JSValue(nullptr) : overrideMaterial.get("name"),
                scene.get("background").strictEquals(captures[4]),
                captures[5].get("material").strictEquals(captures[8].get("metalnessOnMaterial")),
                captures[6].get("material").strictEquals(captures[8].get("metalnessOffMaterial")),
                captures[7].get("material").strictEquals(captures[9])});
        } else {
            const auto material = args[0].get("material");
            const auto value = material.get("uniforms").has("tDiffuse") ? uniform(material, "tDiffuse") : uniform(material, "tDepth");
            row(captures[0], {"ssr", "quad", self.get("autoClear"), material.get("name"), material.get("blending"), value.get("name")});
        }
        return JSValue{};
    }, {rows, scene, camera, groundReflector, background, selected, unselected, hidden, pass, savedMaterials.get("2")}));
    const auto draw = [&](const char* mode, bool blur, bool renderToScreen) {
        const auto value = output.get(mode);
        pass.set("output", value);
        pass.set("blur", blur);
        pass.set("renderToScreen", renderToScreen);
        row(rows, {"ssr", "output", value, blur, renderToScreen, pass.get("bouncing")});
        call(pass, "render", {fake, write, read});
        row(rows, {"ssr", "restored", fake.get("autoClear"), rgb(fake.get("color")), fake.get("alpha"),
            scene.get("background").strictEquals(background), scene.get("overrideMaterial").isNull(),
            selected.get("material").strictEquals(savedMaterials.get("0")),
            unselected.get("material").strictEquals(savedMaterials.get("1")),
            hidden.get("material").strictEquals(savedMaterials.get("2")), groundReflector.get("visible"),
            uniform(ssr, "opacity"), uniform(ssr, "maxDistance"), uniform(ssr, "thickness")});
    };
    pass.set("opacity", 0.75);
    pass.set("maxDistance", 23);
    pass.set("thickness", 0.25);
    draw("Default", true, false);
    draw("SSR", false, true);
    pass.set("bouncing", false);
    draw("Metalness", false, false);
    pass.set("selects", nullptr);
    draw("Depth", false, false);
    draw("Normal", false, false);
    draw("Beauty", false, false);
    const auto track = [&](const char* key) {
        auto listener = JSValue::function(+[](const JSValue&, const Args&, const Args& captures) {
            row(captures[0], {"ssr", "dispose", captures[1]});
            return JSValue{};
        }, {rows, key});
        call(pass.get(key), "addEventListener", {"dispose", listener});
    };
    for (const auto* key : targets) track(key);
    for (const auto* key : materials) track(key);
    auto quad = pass.get("fsQuad");
    quad.set("dispose", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) {
        row(captures[0], {"ssr", "dispose", "quad"});
        return captures[1].call(self);
    }, {rows, quad.get("dispose")}));
    call(pass, "dispose");
}

} // namespace

int main() {
    const char* stage = "existing passes";
    try {
        auto rows = JSValue::array();
        auto renderer = makeRenderer(rows);
        auto write = nativeWebGLRenderTargetConstructor().construct({2, 3});
        auto read = nativeWebGLRenderTargetConstructor().construct({16, 8});
        write.get("texture").set("name", "write");
        read.get("texture").set("name", "read");
        const Args draw{renderer, write, read};

        renderer.set("label", "output");
        auto output = nativeOutputPassConstructor().construct();
        const auto secondOutput = nativeOutputPassConstructor().construct();
        const auto material = output.get("material");
        row(rows, {"output", "initial", output.get("isPass"), output.get("isOutputPass"), output.get("needsSwap"),
            output.get("uniforms").strictEquals(material.get("uniforms")),
            !output.get("uniforms").strictEquals(secondOutput.get("uniforms"))});
        output.set("clear", true);
        const auto outputState = [&] {
            call(output, "render", draw);
            row(rows, {"output", "state", call(nativeGlobalBinding("Object"), "keys", {material.get("defines")}),
                material.get("version"), uniform(output, "toneMappingExposure")});
        };
        outputState();
        renderer.set("toneMappingExposure", 0.25);
        outputState();
        output.set("renderToScreen", true);
        renderer.set("outputColorSpace", LinearSRGBColorSpace);
        for (const auto mode : {LinearToneMapping, ReinhardToneMapping, CineonToneMapping, ACESFilmicToneMapping,
                AgXToneMapping, NeutralToneMapping, CustomToneMapping, NoToneMapping}) {
            renderer.set("toneMapping", mode);
            outputState();
        }
        trackDispose(output, rows, "output");

        renderer.set("label", "clear");
        auto clear = nativeClearPassConstructor().construct();
        row(rows, {"clear", "initial", clear.get("needsSwap"), clear.get("clearColor"), clear.get("clearAlpha")});
        call(clear, "render", draw);
        clear.set("clearColor", color(0.5, 0.25, 0.125));
        clear.set("clearAlpha", 0.5);
        clear.set("renderToScreen", true);
        call(clear, "render", draw);

        renderer.set("label", "texture");
        auto texture = nativeTexturePassConstructor().construct({read.get("texture"), 0.5});
        const auto textureMaterial = texture.get("material");
        row(rows, {"texture", "initial", texture.get("needsSwap"), textureMaterial.get("depthTest"),
            textureMaterial.get("depthWrite"), textureMaterial.get("premultipliedAlpha")});
        texture.set("clear", true);
        call(texture, "render", draw);
        texture.set("opacity", 1);
        texture.set("renderToScreen", true);
        call(texture, "render", draw);
        row(rows, {"texture", "state", uniform(texture, "opacity"), renderer.get("autoClear")});
        trackDispose(texture, rows, "texture");

        renderer.set("label", "save");
        auto save = nativeSavePassConstructor().construct();
        const auto supplied = nativeSavePassConstructor().construct({write});
        const auto target = save.get("renderTarget");
        row(rows, {"save", "initial", save.get("needsSwap"), target.get("texture").get("type"), target.get("depthBuffer"),
            save.get("material").get("blending"), supplied.get("renderTarget").strictEquals(write)});
        call(save, "setSize", {12, 6});
        row(rows, {"save", "size", target.get("width"), target.get("height")});
        save.set("clear", true);
        call(save, "render", draw);
        trackDispose(save, rows, "save", target);

        renderer.set("label", "fxaa");
        const auto fxaa = nativeFXAAPassConstructor().construct();
        call(fxaa, "setSize", {32, 8});
        const auto resolution = uniform(fxaa, "resolution");
        row(rows, {"fxaa", "state", resolution.get("x"), resolution.get("y")});
        call(fxaa, "render", draw);
        trackDispose(fxaa, rows, "fxaa");

        renderer.set("label", "film");
        auto film = nativeFilmPassConstructor().construct({0.25, true});
        film.set("clear", true);
        call(film, "render", {renderer, write, read, 0.25});
        film.set("renderToScreen", true);
        call(film, "render", {renderer, write, read, 0.5});
        row(rows, {"film", "state", uniform(film, "intensity"), uniform(film, "grayscale"), uniform(film, "time")});
        trackDispose(film, rows, "film");

        renderer.set("label", "dot");
        auto dot = nativeDotScreenPassConstructor().construct({nativeVector2Constructor().construct({0.25, 0.5}), 1, 2});
        dot.set("clear", true);
        call(dot, "render", draw);
        const auto center = uniform(dot, "center");
        const auto size = uniform(dot, "tSize");
        row(rows, {"dot", "state", center.get("x"), center.get("y"), uniform(dot, "angle"), uniform(dot, "scale"),
            size.get("x"), size.get("y")});
        trackDispose(dot, rows, "dot");

        traceExtendedPasses(renderer, rows, write, read);
        traceLut(renderer, rows, write, read);
        traceBokeh(renderer, rows, write, read);
        traceRenderPixelatedPass(renderer, rows, write, read);
        traceGlitchAndCube(renderer, rows, write, read);
        traceSmaa(renderer, rows, write, read);
        traceSsaa(renderer, rows, write, read);
        traceTaa(rows, write, read);
        traceUnrealBloom(renderer, rows, write, read);
        stage = "GTAO";
        traceGtao(rows, write, read);
        stage = "SAO";
        traceSao(rows, write, read);
        stage = "SSAO";
        traceSsao(rows, write, read);
        stage = "Outline";
        traceOutline(renderer, rows, write, read);
        stage = "SSR";
        traceSsr(rows, write, read);
        std::cout << call(nativeGlobalBinding("JSON"), "stringify", {rows}).string() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Postprocessing parity probe failed (" << stage << "): " << error.what() << '\n';
        return 1;
    }
}
