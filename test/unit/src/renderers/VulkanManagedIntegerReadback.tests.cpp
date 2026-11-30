#include "cameras/OrthographicCamera.h"
#include "core/NativeArray.h"
#include "geometries/PlaneGeometry.h"
#include "materials/RawShaderMaterial.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "scenes/Scene.h"
#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& object, const char* method, const Args& arguments = {}) {
    return object.get(method).call(object, arguments);
}

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void noError(const JSValue& gl, const char* message) {
    const auto error = call(gl, "getError");
    require(error.strictEquals(0), std::string(message) + " left GL error " + error.toString());
}

template <class Array>
void expectRead(const JSValue& gl, const JSValue& format, const JSValue& type,
                std::initializer_list<typename Array::value_type> expected) {
    auto output = NativeArray_detail::wrap(Array(expected.size()));
    call(gl, "readPixels", {4, 4, 1, 1, format, type, output});
    noError(gl, "Integer pixel read");
    std::size_t index = 0;
    for (const auto value : expected) {
        require(output.get(JSValue(index)).strictEquals(double(value)),
            "Wrong integer component at " + std::to_string(index) + ": " + output.get(JSValue(index)).toString());
        ++index;
    }
}

void integerReadback(bool validation) {
    constexpr int size = 8;
    VulkanRenderer renderer({size, size, validation});
    auto facade = renderer.object();
    facade.set("autoClear", false);
    const auto gl = call(facade, "getContext");

    const auto framebuffer = call(gl, "createFramebuffer");
    call(gl, "bindFramebuffer", {gl.get("FRAMEBUFFER"), framebuffer});
    const std::array formats{gl.get("R8I"), gl.get("RG16UI"), gl.get("RGBA32UI"), gl.get("RGB10_A2UI")};
    auto outputs = JSValue::array();
    for (unsigned index = 0; index < formats.size(); ++index) {
        const auto attachment = 0x8ce0u + index;
        const auto colorBuffer = call(gl, "createRenderbuffer");
        call(gl, "bindRenderbuffer", {gl.get("RENDERBUFFER"), colorBuffer});
        call(gl, "renderbufferStorage", {gl.get("RENDERBUFFER"), formats[index], size, size});
        call(gl, "framebufferRenderbuffer", {gl.get("FRAMEBUFFER"), attachment, gl.get("RENDERBUFFER"), colorBuffer});
        outputs.set(JSValue(index), attachment);
    }
    call(gl, "drawBuffers", {outputs});
    require(call(gl, "checkFramebufferStatus", {gl.get("FRAMEBUFFER")}).strictEquals(gl.get("FRAMEBUFFER_COMPLETE")),
        "Integer renderbuffers form a complete MRT framebuffer");
    noError(gl, "Integer framebuffer creation");

    auto materialOptions = JSValue::object();
    materialOptions.set("glslVersion", GLSL3);
    materialOptions.set("depthTest", false);
    materialOptions.set("depthWrite", false);
    materialOptions.set("vertexShader", R"(
        precision highp float;
        in vec3 position;
        void main() { gl_Position = vec4(position, 1.0); }
    )");
    materialOptions.set("fragmentShader", R"(
        precision highp float;
        precision highp int;
        layout(location = 0) out ivec4 signed8;
        layout(location = 1) out uvec4 unsigned16;
        layout(location = 2) out uvec4 unsigned32;
        layout(location = 3) out uvec4 packed10;
        void main() {
            signed8 = ivec4(-113, 22, 44, 66);
            unsigned16 = uvec4(65201u, 12345u, 42u, 12u);
            unsigned32 = uvec4(0xfedcba98u, 0x80000000u, 1u, 0xffffffffu);
            packed10 = uvec4(171u, 682u, 997u, 3u);
        }
    )");
    const auto material = nativeRawShaderMaterialConstructor().construct({materialOptions});
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    const auto scene = nativeSceneConstructor().construct();
    call(scene, "add", {mesh});
    const auto camera = nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10});
    camera.get("position").set("z", 3);
    renderer.render(scene, camera);
    noError(gl, "Integer framebuffer draw");

    // READ selection remains independent of the DRAW framebuffer.
    call(gl, "bindFramebuffer", {gl.get("DRAW_FRAMEBUFFER"), nullptr});
    const auto rgba = gl.get("RGBA_INTEGER");
    const auto intType = gl.get("INT");
    const auto uintType = gl.get("UNSIGNED_INT");
    const auto selectRead = [&](unsigned slot, const char* format, const char* type) {
        call(gl, "readBuffer", {0x8ce0u + slot});
        require(call(gl, "getParameter", {gl.get("IMPLEMENTATION_COLOR_READ_FORMAT")}).strictEquals(gl.get(format)),
            "Implementation read format follows the selected integer attachment");
        require(call(gl, "getParameter", {gl.get("IMPLEMENTATION_COLOR_READ_TYPE")}).strictEquals(gl.get(type)),
            "Implementation read type follows the selected integer attachment");
    };

    selectRead(0, "RED_INTEGER", "BYTE");
    expectRead<Int8Array>(gl, gl.get("RED_INTEGER"), gl.get("BYTE"), {-113});
    expectRead<Int32Array>(gl, rgba, intType, {-113, 0, 0, 1});
    const auto unsignedOutput = NativeArray_detail::wrap(Uint32Array{11u, 12u, 13u, 14u});
    call(gl, "readPixels", {4, 4, 1, 1, rgba, uintType, unsignedOutput});
    require(call(gl, "getError").strictEquals(gl.get("INVALID_OPERATION")), "Signed integer read rejects unsigned RGBA");
    require(unsignedOutput.get(JSValue(0)).strictEquals(11) && unsignedOutput.get(JSValue(3)).strictEquals(14),
        "Rejected integer read preserves the destination array");

    selectRead(1, "RG_INTEGER", "UNSIGNED_SHORT");
    expectRead<Uint16Array>(gl, gl.get("RG_INTEGER"), gl.get("UNSIGNED_SHORT"), {65201u, 12345u});
    expectRead<Uint32Array>(gl, rgba, uintType, {65201u, 12345u, 0u, 1u});

    selectRead(2, "RGBA_INTEGER", "UNSIGNED_INT");
    expectRead<Uint32Array>(gl, rgba, uintType, {0xfedcba98u, 0x80000000u, 1u, 0xffffffffu});

    selectRead(3, "RGBA_INTEGER", "UNSIGNED_INT_2_10_10_10_REV");
    constexpr std::uint32_t packed = 171u | (682u << 10) | (997u << 20) | (3u << 30);
    expectRead<Uint32Array>(gl, rgba, gl.get("UNSIGNED_INT_2_10_10_10_REV"), {packed});
    expectRead<Uint32Array>(gl, rgba, uintType, {171u, 682u, 997u, 3u});

    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    require(messages.empty(), "Integer reads produce no collected Vulkan validation messages");
}
}

int main(int argc, char** argv) {
    try {
        const bool validation = argc == 2 && std::string(argv[1]) == "--validation";
        require(argc == 1 || validation, "Expected an optional --validation argument");
        integerReadback(validation);
        std::cout << "Managed Vulkan integer readback passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed Vulkan integer readback failed: " << error.what() << '\n';
        return 1;
    }
}
