#include "constants.h"
#include "core/JSGlobal.h"
#include "math/Color.h"
#include "math/Vector2.h"
#include "postprocessing/ClearPass.h"
#include "postprocessing/DotScreenPass.h"
#include "postprocessing/FXAAPass.h"
#include "postprocessing/FilmPass.h"
#include "postprocessing/OutputPass.h"
#include "postprocessing/SavePass.h"
#include "postprocessing/TexturePass.h"
#include "renderers/WebGLRenderTarget.h"

#include <iostream>
#include <string>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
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
} // namespace

int main() {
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

        std::cout << call(nativeGlobalBinding("JSON"), "stringify", {rows}).string() << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Postprocessing parity probe failed: " << error.what() << '\n';
        return 1;
    }
}
