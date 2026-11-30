#include "cameras/OrthographicCamera.h"
#include "geometries/BoxGeometry.h"
#include "geometries/PlaneGeometry.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/MeshPhysicalMaterial.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using Args = std::vector<JSValue>;
using RGB = std::array<double, 3>;
constexpr int screenSize = 64;
constexpr RGB leftColor{.8, .4, .2};
constexpr RGB rightColor{.2, .6, .8};
constexpr RGB tint{.5, .75, .25};
constexpr unsigned framebuffer = 0x8d40;
constexpr unsigned readFramebuffer = 0x8ca8;
constexpr unsigned drawFramebuffer = 0x8ca9;
constexpr unsigned drawFramebufferBinding = 0x8ca6;
constexpr unsigned readFramebufferBinding = 0x8caa;
constexpr unsigned framebufferComplete = 0x8cd5;
constexpr unsigned renderbuffer = 0x8d41;
constexpr unsigned renderbufferSamples = 0x8cab;
constexpr unsigned colorAttachment = 0x8ce0;
constexpr unsigned rgba8 = 0x8058;
constexpr unsigned colorBufferBit = 0x4000;
constexpr unsigned nearest = 0x2600;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> values) {
    auto object = JSValue::object();
    for (const auto& [name, value] : values) object.set(name, value);
    return object;
}

JSValue linearContext(VulkanRenderer& renderer) {
    renderer.srgbOutput = false;
    auto facade = renderer.object();
    facade.set("outputColorSpace", LinearSRGBColorSpace);
    return facade;
}

JSValue camera() {
    const auto view = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    view.get("position").set("z", 3);
    return view;
}

void setColor(const JSValue& material, const RGB& rgb) {
    call(material.get("color"), "setRGB", {rgb[0], rgb[1], rgb[2]});
}

void expectPixel(const VulkanRenderer& renderer, int x, int y, const RGB& expected, const std::string& context) {
    const auto pixels = renderer.readPixels();
    require(pixels.size() == screenSize * screenSize * 4, "The screen produced a complete GPU readback");
    const auto offset = (y * screenSize + x) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        const int value = pixels[offset + channel];
        const int target = std::lround(255 * expected[channel]);
        require(std::abs(value - target) <= 3, context + " channel " + std::to_string(channel) +
            " expected " + std::to_string(target) + ", obtained " + std::to_string(value));
    }
    require(pixels[offset + 3] == 255, context + " stays opaque");
}

void checkNoErrors(const VulkanRenderer& renderer, const JSValue& gl) {
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), "Unexpected GL error " + error.toString());
    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "Transmission emitted Vulkan validation messages");
}

void observeDraw(JSValue mesh, const JSValue& events, const char* name) {
    mesh.set("onBeforeRender", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) {
        call(captures[0], "push", {fields({
            {"name", captures[1]}, {"target", call(args[0], "getRenderTarget")}, {"side", args[4].get("side")}
        })});
        return JSValue{};
    }, {events, name}));
}

void transmission(bool validation, bool twoSided) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    auto facade = linearContext(renderer);
    facade.set("transmissionResolutionScale", .5);
    auto gl = call(facade, "getContext");
    const auto view = camera();
    const auto scene = nativeSceneConstructor().construct();
    const auto events = JSValue::array();

    const auto stripeGeometry = nativePlaneGeometryConstructor().construct({1, 2});
    const auto left = nativeMeshBasicMaterialConstructor().construct();
    const auto right = nativeMeshBasicMaterialConstructor().construct();
    setColor(left, leftColor);
    setColor(right, rightColor);
    const auto leftStripe = nativeMeshConstructor().construct({stripeGeometry, left});
    const auto rightStripe = nativeMeshConstructor().construct({stripeGeometry, right});
    call(leftStripe.get("position"), "set", {-.5, 0, -.75});
    call(rightStripe.get("position"), "set", {.5, 0, -.75});
    observeDraw(leftStripe, events, "left stripe");
    call(scene, "add", {leftStripe, rightStripe});

    const auto glass = nativeMeshPhysicalMaterialConstructor().construct({fields({
        {"transmission", 1}, {"roughness", 0}, {"ior", 1}, {"thickness", 0},
        {"specularIntensity", 0}, {"side", twoSided ? DoubleSide : FrontSide}
    })});
    setColor(glass, tint);
    const auto glassGeometry = twoSided ? nativeBoxGeometryConstructor().construct({1.5, 1.5, .4})
                                        : nativePlaneGeometryConstructor().construct({1.5, 1.5});
    const auto pane = nativeMeshConstructor().construct({glassGeometry, glass});
    observeDraw(pane, events, "glass");
    call(scene, "add", {pane});

    const auto originalBlit = gl.get("blitFramebuffer");
    gl.set("blitFramebuffer", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) {
        call(captures[0], "push", {fields({
            {"name", "resolve"}, {"read", call(receiver, "getParameter", {readFramebufferBinding})},
            {"draw", call(receiver, "getParameter", {drawFramebufferBinding})}, {"mask", args.at(8)}
        })});
        return captures[1].call(receiver, args);
    }, {events, originalBlit}));
    renderer.render(scene, view);
    gl.set("blitFramebuffer", originalBlit);

    require(events.length() == (twoSided ? 6 : 4), "Transmission issued the expected number of draws and resolves");
    const auto event = [&](int index) { return events.get(JSValue(index)); };
    const auto firstDraw = event(0);
    const auto capture = firstDraw.get("target");
    require(firstDraw.get("name").strictEquals("left stripe") && capture.get("isWebGLRenderTarget").strictEquals(true),
        "The opaque stripe first renders into the transmission target");
    require(capture.get("width").strictEquals(screenSize / 2) && capture.get("height").strictEquals(screenSize / 2) &&
        capture.get("samples").toNumber() >= 4, "Transmission allocates a half-resolution multisampled target");
    const auto checkResolve = [&](const JSValue& record) {
        const auto input = record.get("read");
        const auto output = record.get("draw");
        require(record.get("name").strictEquals("resolve") && record.get("mask").strictEquals(colorBufferBit) &&
            input.isObject() && output.isObject() && !input.sameValue(output),
            "Transmission resolves color between distinct native framebuffers");
    };
    checkResolve(event(1));
    if (twoSided) {
        const auto back = event(2);
        require(back.get("name").strictEquals("glass") && back.get("target").sameValue(capture) &&
            back.get("side").strictEquals(BackSide), "Double-sided glass draws its back into the same capture");
        checkResolve(event(3));
        require(event(3).get("read").sameValue(event(1).get("read")) &&
            event(3).get("draw").sameValue(event(1).get("draw")), "Both resolves use the same framebuffer pair");
    }
    const auto rootStripe = event(twoSided ? 4 : 2);
    const auto rootGlass = event(twoSided ? 5 : 3);
    const auto side = twoSided ? DoubleSide : FrontSide;
    require(rootStripe.get("name").strictEquals("left stripe") && rootStripe.get("target").isNull() &&
        rootGlass.get("name").strictEquals("glass") && rootGlass.get("target").isNull() &&
        rootGlass.get("side").strictEquals(side) && glass.get("side").strictEquals(side),
        "Transmission restores the material side and the root render target");
    require(call(facade, "getRenderTarget").isNull() && call(gl, "getParameter", {readFramebufferBinding}).isNull() &&
        call(gl, "getParameter", {drawFramebufferBinding}).isNull(), "Both root framebuffer bindings are restored");

    // With IOR 1, zero thickness and zero specular intensity, each interface multiplies by its tint.
    const auto filtered = [twoSided](RGB rgb) {
        for (std::size_t c = 0; c < rgb.size(); ++c) rgb[c] *= tint[c] * (twoSided ? tint[c] : 1);
        return rgb;
    };
    expectPixel(renderer, 16, 32, filtered(leftColor), "The left stripe transmits through glass");
    expectPixel(renderer, 48, 32, filtered(rightColor), "The right stripe transmits through glass");
    expectPixel(renderer, 3, 32, leftColor, "The stripe outside the glass keeps its original color");
    checkNoErrors(renderer, gl);
    std::cout << (twoSided ? "Double-sided" : "Single-sided") << " transmission pixels and resolves verified\n";
}

void rawColorResolve(bool validation) {
    VulkanRenderer renderer({screenSize, screenSize, validation});
    const auto facade = linearContext(renderer);
    const auto gl = call(facade, "getContext");
    constexpr int extent = 8;
    constexpr int samples = 4;
    constexpr RGB color{.125, .5, .875};
    const auto destination = nativeWebGLRenderTargetConstructor().construct({extent, extent,
        fields({{"depthBuffer", false}})});
    call(facade, "setRenderTarget", {destination});
    const auto draw = call(gl, "getParameter", {drawFramebufferBinding});
    require(draw.isObject(), "The resolved texture has its own native framebuffer");
    call(facade, "setRenderTarget", {nullptr});

    const auto read = call(gl, "createFramebuffer");
    const auto msaa = call(gl, "createRenderbuffer");
    call(gl, "bindFramebuffer", {framebuffer, read});
    call(gl, "bindRenderbuffer", {renderbuffer, msaa});
    call(gl, "renderbufferStorageMultisample", {renderbuffer, samples, rgba8, extent, extent});
    call(gl, "framebufferRenderbuffer", {framebuffer, colorAttachment, renderbuffer, msaa});
    require(call(gl, "getRenderbufferParameter", {renderbuffer, renderbufferSamples}).strictEquals(samples) &&
        call(gl, "checkFramebufferStatus", {framebuffer}).strictEquals(framebufferComplete),
        "The native source has a complete four-sample color attachment");
    require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(samples) &&
        call(gl, "getParameter", {gl.get("SAMPLE_BUFFERS")}).strictEquals(1),
        "Framebuffer sample queries report its allocated multisample storage");
    call(gl, "clearColor", {color[0], color[1], color[2], 1});
    call(gl, "clear", {colorBufferBit});
    call(gl, "bindFramebuffer", {readFramebuffer, read});
    call(gl, "bindFramebuffer", {drawFramebuffer, draw});
    call(gl, "blitFramebuffer", {0, 0, extent, extent, 0, 0, extent, extent, colorBufferBit, nearest});
    require(call(gl, "getParameter", {readFramebufferBinding}).sameValue(read) &&
        call(gl, "getParameter", {drawFramebufferBinding}).sameValue(draw), "A color resolve preserves both bindings");
    require(call(gl, "getParameter", {gl.get("SAMPLES")}).strictEquals(0) &&
        call(gl, "getParameter", {gl.get("SAMPLE_BUFFERS")}).strictEquals(0),
        "Framebuffer sample queries follow the single-sample draw binding");
    require(call(gl, "getError").strictEquals(0), "The native color resolve succeeds");
    call(gl, "bindFramebuffer", {framebuffer, nullptr});
    call(gl, "bindRenderbuffer", {renderbuffer, nullptr});
    call(gl, "deleteFramebuffer", {read});
    call(gl, "deleteRenderbuffer", {msaa});

    // Copy the single-sample texture into the middle of the default framebuffer.
    constexpr int offset = (screenSize - extent) / 2;
    call(gl, "clearColor", {0, 0, 0, 1});
    call(gl, "clear", {colorBufferBit});
    call(gl, "bindFramebuffer", {readFramebuffer, draw});
    call(gl, "blitFramebuffer", {0, 0, extent, extent, offset, offset,
        offset + extent, offset + extent, colorBufferBit, nearest});
    require(call(gl, "getError").strictEquals(0), "The single-sample blit to the default framebuffer succeeds");
    expectPixel(renderer, screenSize / 2, screenSize / 2, color, "The blit is visible in immediate screen readback");
    expectPixel(renderer, 0, 0, {0, 0, 0}, "The blit preserves pixels outside its destination rectangle");
    call(gl, "bindFramebuffer", {readFramebuffer, nullptr});

    // The normal renderer samples the image attached to the raw resolve destination.
    const auto material = nativeMeshBasicMaterialConstructor().construct({fields({{"map", destination.get("texture")}})});
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    renderer.render(scene, camera());
    expectPixel(renderer, 32, 32, color, "The resolved RGBA8 texture retains the multisampled clear color");
    call(destination, "dispose");
    checkNoErrors(renderer, gl);
    std::cout << "Raw multisample resolve and screen blit pixels verified\n";
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        std::string only;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--validation") validation = true;
            else if (argument.starts_with("--only=")) only = argument.substr(7);
            else throw std::invalid_argument("Unknown transmission test option " + argument);
        }
        require(only.empty() || only == "single" || only == "double" || only == "resolve", "Unknown transmission scenario");
        if (only.empty() || only == "single") transmission(validation, false);
        if (only.empty() || only == "double") transmission(validation, true);
        if (only.empty() || only == "resolve") rawColorResolve(validation);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed transmission failed: " << error.what() << '\n';
        return 1;
    }
}
