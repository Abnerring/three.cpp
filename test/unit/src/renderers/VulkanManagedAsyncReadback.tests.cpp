#include "cameras/OrthographicCamera.h"
#include "core/JSPromise.h"
#include "core/NativeArray.h"
#include "geometries/PlaneGeometry.h"
#include "materials/RawShaderMaterial.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using Args = std::vector<JSValue>;
using Pixel = std::array<int, 4>;

constexpr int size = 8;
constexpr unsigned framebuffer = 0x8d40;
constexpr unsigned drawBinding = 0x8ca6;
constexpr unsigned readBinding = 0x8caa;
constexpr unsigned color0 = 0x8ce0;
constexpr unsigned packTarget = 0x88eb;
constexpr unsigned packBinding = 0x88ed;
constexpr int sentinel = 0x5a;
constexpr Pixel red{255, 0, 0, 255};
constexpr Pixel green{0, 255, 0, 255};
constexpr Pixel blue{0, 0, 255, 255};
constexpr Pixel yellow{255, 255, 0, 255};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> values) {
    auto result = JSValue::object();
    for (const auto& [key, value] : values) result.set(key, value);
    return result;
}

JSValue readbackArray(int length) {
    Uint8Array bytes(length);
    for (int i = 0; i < length; ++i) bytes[i] = sentinel;
    return NativeArray_detail::wrap(bytes);
}

void expectByte(const JSValue& bytes, std::size_t index, int expected) {
    const auto actual = bytes.get(JSValue(index));
    require(actual.strictEquals(expected), "Byte " + std::to_string(index) + " expected " +
        std::to_string(expected) + ", got " + actual.toString());
}

void expectPixel(const JSValue& bytes, std::size_t index, const Pixel& pixel) {
    for (std::size_t channel = 0; channel < pixel.size(); ++channel)
        expectByte(bytes, index + channel, pixel[channel]);
}

void expectSentinels(const JSValue& bytes) {
    const auto length = std::size_t(bytes.get("length").toNumber());
    for (std::size_t i = 0; i < length; ++i) expectByte(bytes, i, sentinel);
}

JSValue observe(const JSValue& promise) {
    require(isNativePromise(promise), "Asynchronous readback returns a native Promise");
    const auto result = fields({{"status", "pending"}});
    awaitNativePromise(promise,
        JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto outcome = captures.at(0);
            outcome.set("status", "fulfilled");
            outcome.set("value", args.at(0));
            return {};
        }, {result}),
        JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
            auto outcome = captures.at(0);
            outcome.set("status", "rejected");
            outcome.set("value", args.at(0));
            return {};
        }, {result}));
    return result;
}

void settle(std::initializer_list<JSValue> outcomes) {
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    for (;;) {
        bool pending = false;
        for (const auto& outcome : outcomes) pending |= outcome.get("status").strictEquals("pending");
        if (!pending) return;
        if (std::chrono::steady_clock::now() >= deadline)
            throw std::runtime_error("Timed out waiting for asynchronous pixel reads");
        if (hasPendingMicrotasks() && drainMicrotasks() != 0) continue;
        if (hasPendingHostTasks() && drainHostTasks() != 0) continue;
        std::this_thread::sleep_for(1ms);
    }
}

std::string message(const JSValue& value) {
    const auto reason = value.get("message");
    return reason.isUndefined() ? value.toString() : reason.toString();
}

void expectFulfilled(const JSValue& outcome, const JSValue& bytes) {
    require(outcome.get("status").strictEquals("fulfilled") && outcome.get("value").sameValue(bytes),
        "The request resolves to its original array. Actual status is " + outcome.get("status").toString() +
        " with value " + message(outcome.get("value")));
}

void expectRejected(const JSValue& outcome, const char* clue) {
    require(outcome.get("status").strictEquals("rejected"), "Invalid asynchronous read rejects its Promise");
    const auto error = message(outcome.get("value"));
    require(error.find(clue) != std::string::npos, "Unexpected rejection reason " + error);
}

JSValue scene(const char* fragment) {
    constexpr auto vertex = R"(
        precision highp float;
        in vec3 position;
        in vec2 uv;
        out vec2 vUv;
        void main() {
            vUv = uv;
            gl_Position = vec4(position, 1.);
        }
    )";
    const auto material = nativeRawShaderMaterialConstructor().construct({fields({
        {"glslVersion", GLSL3}, {"vertexShader", vertex}, {"fragmentShader", fragment},
        {"depthWrite", false}, {"depthTest", false}
    })});
    auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    mesh.set("frustumCulled", false);
    const auto world = nativeSceneConstructor().construct();
    call(world, "add", {mesh});
    return world;
}

struct Fixture {
    VulkanRenderer renderer;
    JSValue facade;
    JSValue gl;
    JSValue camera;
    JSValue mrt;

    explicit Fixture(bool validation)
        : renderer({size, size, validation}), facade(renderer.object()), gl(call(facade, "getContext")),
          camera(nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10})),
          mrt(target(2)) {
        camera.get("position").set("z", 3);
        bind(mrt);
        const auto outputs = scene(R"(
            precision highp float;
            in vec2 vUv;
            layout(location = 0) out vec4 first;
            layout(location = 1) out vec4 second;
            void main() {
                bool left = vUv.x < .5;
                first = left ? vec4(1., 0., 0., 1.) : vec4(0., 1., 0., 1.);
                second = left ? vec4(0., 0., 1., 1.) : vec4(1., 1., 0., 1.);
            }
        )");
        renderer.render(outputs, camera);
        noError("Drawing the MRT test pattern");
    }

    static JSValue target(int count) {
        return nativeWebGLRenderTargetConstructor().construct({size, size, fields({
            {"count", count}, {"depthBuffer", false}
        })});
    }

    void bind(JSValue target = nullptr) const {
        call(facade, "setRenderTarget", {target});
    }

    JSValue get(unsigned parameter) const {
        return call(gl, "getParameter", {parameter});
    }

    void noError(const std::string& label) const {
        const auto error = call(gl, "getError");
        require(error.strictEquals(0), label + " left GL error " + error.toString());
    }

    void checkValidation() const {
        const auto messages = renderer.getValidationMessages();
        for (const auto& error : messages) std::cerr << error << '\n';
        require(messages.empty(), "Pixel readback produced no collected Vulkan validation messages");
    }
};

void asyncReads(bool validation) {
    Fixture fixture(validation);
    const auto otherTarget = Fixture::target(1);
    fixture.bind(otherTarget);
    const auto currentFramebuffer = fixture.get(drawBinding);
    require(currentFramebuffer.isObject(), "Another canonical target is bound for drawing");

    const auto verifyBindings = [&] {
        require(fixture.get(drawBinding).sameValue(currentFramebuffer) &&
            fixture.get(readBinding).sameValue(currentFramebuffer), "Both framebuffer bindings return to the current target");
        require(fixture.get(packBinding).isNull(), "The temporary pixel pack buffer is unbound");
    };

    const auto first = readbackArray(8);
    const auto second = readbackArray(8);
    const auto issue = [&](int x, int attachment, const JSValue& output) {
        return observe(call(fixture.facade, "readRenderTargetPixelsAsync", {
            fixture.mrt, x, 1, 2, 1, output, JSValue{}, attachment
        }));
    };
    const auto firstOutcome = issue(0, 1, first);
    verifyBindings();
    const auto secondOutcome = issue(3, 0, second);
    verifyBindings();
    require(firstOutcome.get("status").strictEquals("pending") &&
        secondOutcome.get("status").strictEquals("pending"), "Two asynchronous requests can be pending at once");
    expectSentinels(first);
    expectSentinels(second);

    // Modify the source attachments while both transfer results are pending.
    fixture.bind(fixture.mrt);
    call(fixture.facade, "setClearColor", {0x000000, 1});
    call(fixture.facade, "clear", {true, false, false});
    fixture.bind(otherTarget);

    settle({firstOutcome, secondOutcome});
    expectFulfilled(firstOutcome, first);
    expectFulfilled(secondOutcome, second);
    expectPixel(first, 0, blue);
    expectPixel(first, 4, blue);
    expectPixel(second, 0, red);
    expectPixel(second, 4, green);
    verifyBindings();
    fixture.noError("Concurrent async reads");

    const auto failedOutput = readbackArray(8);
    const auto invalidTarget = observe(call(fixture.facade, "readRenderTargetPixelsAsync", {
        nullptr, 0, 0, 1, 1, failedOutput
    }));
    const auto invalidBounds = observe(call(fixture.facade, "readRenderTargetPixelsAsync", {
        fixture.mrt, size - 1, 0, 2, 1, failedOutput
    }));
    settle({invalidTarget, invalidBounds});
    expectRejected(invalidTarget, "WebGLRenderTarget");
    expectRejected(invalidBounds, "out of range");
    expectSentinels(failedOutput);
    verifyBindings();
    fixture.noError("Rejected asynchronous readbacks");

    const auto disposedOutput = readbackArray(8);
    const auto disposedOutcome = issue(0, 1, disposedOutput);
    call(fixture.mrt, "dispose");
    expectSentinels(disposedOutput);
    verifyBindings();
    settle({disposedOutcome});
    expectFulfilled(disposedOutcome, disposedOutput);
    expectPixel(disposedOutput, 0, {0, 0, 0, 255});
    expectPixel(disposedOutput, 4, {0, 0, 0, 255});
    fixture.noError("Finishing an asynchronous read after disposing its source target");
    fixture.bind();
    fixture.checkValidation();
}

void defaultFramebufferReads(bool validation, bool alpha) {
    VulkanRenderer renderer({size, size, validation, alpha, true, alpha});
    auto facade = renderer.object();
    facade.set("autoClear", false);
    const auto gl = call(facade, "getContext");
    require(call(gl, "getContextAttributes").get("alpha").strictEquals(alpha),
        "The default framebuffer has the requested alpha mode");

    const auto issueRead = [&] {
        const auto pbo = call(gl, "createBuffer");
        call(gl, "bindBuffer", {packTarget, pbo});
        call(gl, "bufferData", {packTarget, 8, 0x88e1});
        call(gl, "readPixels", {size / 2 - 1, 1, 2, 1, gl.get("RGBA"), gl.get("UNSIGNED_BYTE"), 0});
        call(gl, "bindBuffer", {packTarget, nullptr});
        const auto error = call(gl, "getError");
        require(error.strictEquals(0), "Issuing a default framebuffer PBO read left GL error " + error.toString());
        return pbo;
    };
    const auto collect = [&](const JSValue& pbo) {
        const auto output = readbackArray(8);
        call(gl, "bindBuffer", {packTarget, pbo});
        call(gl, "getBufferSubData", {packTarget, 0, output});
        call(gl, "deleteBuffer", {pbo});
        const auto error = call(gl, "getError");
        require(error.strictEquals(0), "Collecting a default framebuffer PBO read left GL error " + error.toString());
        return output;
    };

    const auto first = issueRead();
    const auto second = issueRead();
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    renderer.render(scene(R"(
        precision highp float;
        in vec2 vUv;
        out vec4 color;
        void main() {
            if (vUv.x < .5) discard;
            color = vec4(1., 0., 0., 1.);
        }
    )"), camera);

    const Pixel initial{0, 0, 0, alpha ? 0 : 255};
    for (const auto& pending : {first, second}) {
        const auto pixels = collect(pending);
        expectPixel(pixels, 0, initial);
        expectPixel(pixels, 4, initial);
    }
    const auto current = collect(issueRead());
    expectPixel(current, 0, initial);
    expectPixel(current, 4, red);

    const auto messages = renderer.getValidationMessages();
    for (const auto& diagnostic : messages) std::cerr << diagnostic << '\n';
    require(messages.empty(), "Default framebuffer async reads produced no collected Vulkan validation messages");
}

void packedBufferRead(bool validation) {
    Fixture fixture(validation);
    const auto gl = fixture.gl;
    const auto pbo = call(gl, "createBuffer");
    call(gl, "bindBuffer", {packTarget, pbo});
    require(fixture.get(packBinding).sameValue(pbo), "PIXEL_PACK_BUFFER_BINDING reports the bound buffer");
    call(gl, "bufferData", {packTarget, readbackArray(64), 0x88e1});
    call(gl, "readBuffer", {color0 + 1});
    call(gl, "pixelStorei", {0x0d05, 8}); // PACK_ALIGNMENT
    call(gl, "pixelStorei", {0x0d02, 3}); // PACK_ROW_LENGTH
    call(gl, "pixelStorei", {0x0d03, 1}); // PACK_SKIP_ROWS
    call(gl, "pixelStorei", {0x0d04, 1}); // PACK_SKIP_PIXELS
    const Args read{3, 1, 2, 2, gl.get("RGBA"), gl.get("UNSIGNED_BYTE"), 4};
    call(gl, "readPixels", read);
    fixture.noError("PBO read with byte offset and non-default pack state");

    auto overflow = read;
    overflow.back() = 32;
    call(gl, "readPixels", overflow);
    require(call(gl, "getError").strictEquals(gl.get("INVALID_OPERATION")),
        "A PBO read whose packed rows do not fit is rejected");

    const auto output = readbackArray(64);
    call(gl, "getBufferSubData", {packTarget, 0, output});
    fixture.noError("Fetching bytes from the pack buffer");
    // The byte offset plus one skipped row and pixel place the two rows at 24 and 40.
    for (const int start : {24, 40}) {
        expectPixel(output, start, blue);
        expectPixel(output, start + 4, yellow);
    }
    for (std::size_t i = 0; i < 64; ++i) {
        if ((i < 24 || i >= 32) && (i < 40 || i >= 48)) expectByte(output, i, sentinel);
    }

    call(gl, "pixelStorei", {0x0d05, 4});
    call(gl, "pixelStorei", {0x0d02, 0});
    call(gl, "pixelStorei", {0x0d03, 0});
    call(gl, "pixelStorei", {0x0d04, 0});
    const auto requireClipped = [](const JSValue& bytes) {
        for (std::size_t i = 0; i < 12; ++i) expectByte(bytes, i, sentinel);
        expectPixel(bytes, 12, blue);
    };
    const auto checkInvalidRow = [&](const JSValue& destination) {
        call(gl, "pixelStorei", {0x0d04, 1});
        call(gl, "readPixels", {4, 1, 2, 1, gl.get("RGBA"), gl.get("UNSIGNED_BYTE"), destination});
        require(call(gl, "getError").strictEquals(gl.get("INVALID_OPERATION")),
            "Skipping a pixel with default PACK_ROW_LENGTH exceeds the effective row width");
        call(gl, "pixelStorei", {0x0d04, 0});
    };

    // Only the last pixel of the requested rectangle is inside the framebuffer.
    call(gl, "bufferData", {packTarget, readbackArray(16), 0x88e1});
    call(gl, "readPixels", {-1, -1, 2, 2, gl.get("RGBA"), gl.get("UNSIGNED_BYTE"), 0});
    fixture.noError("Clipped PBO read");
    checkInvalidRow(0);
    const auto clippedPbo = readbackArray(16);
    call(gl, "getBufferSubData", {packTarget, 0, clippedPbo});
    fixture.noError("Fetching clipped PBO bytes");
    requireClipped(clippedPbo);

    call(gl, "bindBuffer", {packTarget, nullptr});
    const auto clippedArray = readbackArray(16);
    call(gl, "readPixels", {-1, -1, 2, 2, gl.get("RGBA"), gl.get("UNSIGNED_BYTE"), clippedArray});
    fixture.noError("Clipped TypedArray read");
    checkInvalidRow(clippedArray);
    requireClipped(clippedArray);

    call(gl, "bindBuffer", {packTarget, pbo});
    call(gl, "deleteBuffer", {pbo});
    require(fixture.get(packBinding).isNull(), "Deleting the PBO clears its binding");
    fixture.bind();
    fixture.noError("Releasing the pack buffer and framebuffer");
    fixture.checkValidation();
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        std::string only;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--validation") validation = true;
            else if (arg.starts_with("--only=")) only = arg.substr(7);
            else throw std::runtime_error("Unknown option " + arg);
        }
        require(only.empty() || only == "async" || only == "pbo" || only == "default", "--only expects async, pbo or default");
        if (only.empty() || only == "async") asyncReads(validation);
        if (only.empty() || only == "pbo") packedBufferRead(validation);
        if (only.empty() || only == "default") {
            defaultFramebufferReads(validation, false);
            defaultFramebufferReads(validation, true);
        }
        std::cout << "Managed Vulkan async readback passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed Vulkan async readback failed: " << error.what() << '\n';
        return 1;
    }
}
