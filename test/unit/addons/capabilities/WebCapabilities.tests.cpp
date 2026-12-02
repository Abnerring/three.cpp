#include "capabilities/WebGL.h"
#include "capabilities/WebGPU.h"

#include "catch.hpp"

TEST_CASE("WebGL capability utility has the pinned static API") {
    const auto webgl = nativeWebGLConstructor();
    REQUIRE(webgl.get("isWebGL2Available").isCallable());
    REQUIRE(webgl.get("isColorSpaceAvailable").isCallable());
    REQUIRE(webgl.get("getWebGL2ErrorMessage").isCallable());

    // No browser host is installed in the native unit process.
    REQUIRE(webgl.get("isWebGL2Available").call(webgl, {}).strictEquals(false));
    REQUIRE(webgl.get("isColorSpaceAvailable").call(webgl, {"srgb"}).strictEquals(false));
    const auto message = webgl.get("getWebGL2ErrorMessage").call(webgl, {});
    REQUIRE(message.get("id").strictEquals("webglmessage"));
    REQUIRE(message.get("innerHTML").toString().find("WebGL 2") != std::string::npos);
}

TEST_CASE("WebGPU capability utility has the pinned static API") {
    const auto webgpu = nativeWebGPUConstructor();
    REQUIRE(webgpu.get("isAvailable").isCallable());
    REQUIRE(webgpu.get("getErrorMessage").isCallable());
    REQUIRE(webgpu.get("isAvailable").call(webgpu, {}).strictEquals(false));
    const auto message = webgpu.get("getErrorMessage").call(webgpu, {});
    REQUIRE(message.get("id").strictEquals("webgpumessage"));
    REQUIRE(message.get("innerHTML").toString().find("WebGPU") != std::string::npos);
}
