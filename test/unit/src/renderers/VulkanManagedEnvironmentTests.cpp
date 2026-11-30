#include "renderers/VulkanRenderer.h"
#include "cameras/PerspectiveCamera.h"
#include "core/NativeArray.h"
#include "scenes/Scene.h"
#include "textures/DataTexture.h"

#include <array>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>

namespace {
constexpr int screenSize = 64;
constexpr int panoramaWidth = 64;
constexpr int panoramaHeight = 32;
using Pixel = std::array<int, 4>;

JSValue longitudeBands(const Pixel& negativeZ, const Pixel& positiveZ) {
    Uint8Array data(panoramaWidth * panoramaHeight * 4);
    for (int y = 0; y < panoramaHeight; ++y) {
        for (int x = 0; x < panoramaWidth; ++x) {
            const auto& color = x < panoramaWidth / 2 ? negativeZ : positiveZ;
            const int offset = (y * panoramaWidth + x) * 4;
            for (int channel = 0; channel < 4; ++channel) {
                data[offset + channel] = static_cast<std::uint8_t>(color[channel]);
            }
        }
    }
    return NativeArray_detail::wrap(data);
}

void expectCenterPixel(const VulkanRenderer& renderer, const Pixel& expected, const char* message) {
    const auto bytes = renderer.readPixels();
    if (bytes.size() != screenSize * screenSize * 4) {
        throw std::runtime_error("Invalid screen readback size");
    }

    constexpr int offset = (screenSize / 2 * screenSize + screenSize / 2) * 4;
    for (int channel = 0; channel < 4; ++channel) {
        if (std::abs(int(bytes[offset + channel]) - expected[channel]) > 2) {
            std::cerr << message << ": RGBA ";
            for (int component = 0; component < 4; ++component) {
                std::cerr << int(bytes[offset + component]) << ' ';
            }
            std::cerr << '\n';
            throw std::runtime_error(message);
        }
    }
}

void equirectangularBackground(bool validation) {
    constexpr Pixel initialNegativeZ{224, 48, 96, 255};
    constexpr Pixel initialPositiveZ{32, 112, 208, 255};
    constexpr Pixel updatedNegativeZ{40, 200, 72, 255};
    constexpr Pixel updatedPositiveZ{192, 136, 24, 255};

    VulkanRenderer renderer({screenSize, screenSize, validation});
    renderer.srgbOutput = false;
    renderer.object().set("outputColorSpace", LinearSRGBColorSpace);

    auto texture = nativeDataTextureConstructor().construct({
        longitudeBands(initialNegativeZ, initialPositiveZ), panoramaWidth, panoramaHeight
    });
    texture.set("mapping", EquirectangularReflectionMapping);
    texture.set("needsUpdate", true);

    auto scene = nativeSceneConstructor().construct();
    scene.set("background", texture);
    scene.set("backgroundBlurriness", 0);

    auto camera = nativePerspectiveCameraConstructor().construct({50, 1, 0.1, 10});
    auto rotation = camera.get("rotation");
    renderer.render(scene, camera);
    expectCenterPixel(renderer, initialNegativeZ, "Background samples the -Z longitude band");

    rotation.set("y", std::numbers::pi_v<double>);
    renderer.render(scene, camera);
    expectCenterPixel(renderer, initialPositiveZ, "Rotating the camera samples the +Z longitude band");

    // getCube keeps the first conversion for this texture identity until disposal.
    texture.get("image").set("data", longitudeBands(updatedNegativeZ, updatedPositiveZ));
    texture.set("needsUpdate", true);
    renderer.render(scene, camera);
    expectCenterPixel(renderer, initialPositiveZ, "A source version change preserves the cached cubemap");

    texture.get("dispose").call(texture);
    renderer.render(scene, camera);
    expectCenterPixel(renderer, updatedPositiveZ, "Source disposal rebuilds the cubemap from the new pixels");

    rotation.set("y", 0);
    renderer.render(scene, camera);
    expectCenterPixel(renderer, updatedNegativeZ, "The rebuilt cubemap also contains the new -Z pixels");

    const auto messages = renderer.getValidationMessages();
    for (const auto& message : messages) std::cerr << message << '\n';
    if (!messages.empty()) throw std::runtime_error("Vulkan validation reported an environment rendering error");
    std::cout << "Managed environment verified 5 GPU readbacks, validation_enabled="
              << renderer.getInfo().validationEnabled << '\n';
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        for (int i = 1; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--validation") validation = true;
        }
        equirectangularBackground(validation);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed environment failed: " << error.what() << '\n';
        return 1;
    }
}
