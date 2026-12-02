#include "XRHostImages.h"
#include "core/JSPromise.h"
#include "core/RenderTarget.h"
#include "renderers/vulkan/VulkanNodeRender.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include "textures/FramebufferTexture.h"

#include <chrono>
#include <iostream>
#include <string_view>
#include <thread>

namespace {
JSValue settle(const JSValue& promise) {
    auto result = JSValue::object();
    const auto store = +[](const JSValue&, const std::vector<JSValue>& args, const std::vector<JSValue>& captures) -> JSValue {
        auto state = captures[0];
        state.set(captures[1], args.at(0));
        return {};
    };
    awaitNativePromise(promise, JSValue::function(store, {result, "value"}), JSValue::function(store, {result, "error"}));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    while (!result.has("value") && !result.has("error")) {
        if (std::chrono::steady_clock::now() >= deadline) throw std::runtime_error("GPU promise timed out");
        if (!drainMicrotasks() && !drainHostTasks()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (result.has("error")) throw std::runtime_error(result.get("error").get("message").toString());
    return result.get("value");
}

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void expectDenied(auto action, std::string_view usage) {
    try {
        action();
    } catch (const std::exception& error) {
        if (std::string_view(error.what()).find(usage) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Operation accepted an image without " + std::string(usage));
}

void run(bool validation) {
    constexpr auto size = XRHostImages::size;
    VulkanRenderer vulkan({size, size, validation});
    const auto device = vulkan.getDeviceObject();
    XRHostImages host(VulkanRenderer::deviceHandles(device));
    WebGPURenderer renderer(vulkan);
    settle(renderer.init());
    const auto backend = renderer.object().get("backend");
    auto options = JSValue::object();
    options.set("depthBuffer", false);
    const auto source = nativeRenderTargetConstructor().construct({size, size, options});
    auto dest = nativeRenderTargetConstructor().construct({size, size, options});
    auto texture = nativeFramebufferTextureConstructor().construct({size, size});
    texture.set("isRenderTargetTexture", true);
    dest.set("texture", texture);
    const auto bind = [&](const JSValue& target, unsigned index, VkImageUsageFlags usage) {
        auto description = host.description(index);
        description.usage = usage;
        const auto wrapped = wrapVulkanXRImage(device, description);
        backend.get("setXRRenderTargetTextures").call(backend, {target, wrapped});
        renderer.initRenderTarget(target);
        return wrapped;
    };
    constexpr auto color = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const auto drawOnly = bind(source, 0, color);
    auto eye = JSValue::object();
    eye.set("baseArrayLayer", 1);
    VulkanNodeRender::setRenderTarget(vulkan, source, 0, 0, false, drawOnly, eye);
    VulkanNodeRender::clear(vulkan, source, true, false, false, {0, 1, 0, 1}, 1, 0);
    renderer.setRenderTarget(source);
    renderer.setClearColor(Color(1, 0, 0), 1);
    renderer.clear(true, false, false);

    const auto sourceBytes = host.read(0);
    constexpr auto layerBytes = size * size * 4;
    require(sourceBytes[0] == 255 && sourceBytes[layerBytes + 1] == 255, "Host did not receive distinct eye colors");
    const auto unchanged = host.read(1);
    bind(dest, 1, color);
    expectDenied([&] { settle(renderer.readRenderTargetPixelsAsync(source, 0, 0, 1, 1)); }, "TRANSFER_SRC");
    expectDenied([&] { renderer.copyFramebufferToTexture(texture); }, "TRANSFER_SRC");
    bind(source, 0, color | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    expectDenied([&] { renderer.copyFramebufferToTexture(texture); }, "TRANSFER_DST");
    require(host.read(1) == unchanged, "Denied copy modified the destination image");

    // Compare every byte of the other eye against an independent host read.
    const auto pixels = settle(renderer.readRenderTargetPixelsAsync(source, 0, 0, size, size, 0, 1));
    require(pixels.get("length").toNumber() == layerBytes, "Wrong readback length");
    for (unsigned i = 0; i < layerBytes; ++i)
        require(pixels.get(JSValue(i)).toNumber() == sourceBytes[layerBytes + i], "Wrong XR layer or pixel value");
    bind(dest, 1, color | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    texture.set("needsUpdate", true);
    renderer.copyFramebufferToTexture(texture);
    const auto actual = host.read(1);
    for (unsigned i = 0; i < layerBytes; ++i) {
        require(actual[i] == sourceBytes[i], "Copy did not reach the host image");
        require(actual[layerBytes + i] == unchanged[layerBytes + i], "Copy overwrote the other eye");
    }
    require(host.read(0) == sourceBytes, "Source changed after readback and framebuffer copy");
    renderer.setRenderTarget(nullptr);
    for (const auto& target : {source, dest}) target.get("dispose").call(target);
    settle(renderer.dispose());
    require(!validation || vulkan.getInfo().validationEnabled, "Vulkan validation unavailable");
    for (const auto& message : vulkan.getValidationMessages()) throw std::runtime_error(message);
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "XR host usage, readback, and framebuffer copy passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
