#include "core/JSPromise.h"
#include "core/RenderTarget.h"
#include "renderers/common/CanvasTarget.h"
#include "renderers/webgpu/WebGPURenderer.h"

#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using Args = std::vector<JSValue>;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

void settle(const JSValue& promise) {
    auto status = JSValue::object();
    const auto record = +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto result = captures[0];
        result.set(captures[1], args.at(0));
        return {};
    };
    awaitNativePromise(promise, JSValue::function(record, {status, "value"}), JSValue::function(record, {status, "error"}));
    drainMicrotasks();
    if (status.has("error")) {
        const auto error = status.get("error");
        throw std::runtime_error((error.isObject() ? error.get("message") : error).toString());
    }
    check(status.has("value"), "Expected renderer operation to settle at the microtask checkpoint");
}

JSValue trackedResource() {
    auto resource = JSValue::object();
    resource.set("destroys", 0);
    resource.set("destroy", JSValue::function(+[](const JSValue& receiver, const Args&, const Args&) -> JSValue {
        auto resource = receiver;
        resource.set("destroys", resource.get("destroys").number() + 1);
        return {};
    }));
    return resource;
}

void externalTextures(const JSValue& backend) {
    const auto target = nativeRenderTargetConstructor().construct({16, 12});
    const auto texture = target.get("texture"), data = call(backend, "get", {texture});
    const auto msaa = trackedResource(), left = trackedResource(), right = trackedResource();
    auto attachments = JSValue::array();
    call(attachments, "push", {left, right});
    auto cached = data;
    cached.set("msaaTexture", msaa);
    cached.set("msaaTextures", attachments);

    auto first = trackedResource(), second = trackedResource();
    first.set("format", "rgba8unorm");
    second.set("format", "bgra8unorm");
    auto descriptors = JSValue::array();
    for (int i : {1, 0}) {
        auto descriptor = JSValue::object();
        descriptor.set("baseArrayLayer", i);
        call(descriptors, "push", {descriptor});
    }
    call(backend, "setXRRenderTargetTextures", {target, first, descriptors});
    check(call(backend, "get", {texture}).strictEquals(data) && data.get("texture").strictEquals(first) &&
          data.get("format").strictEquals("rgba8unorm") && data.get("externalTexture").strictEquals(true) &&
          data.get("initialized").strictEquals(true), "External image registration lost the view state");
    check(data.get("xrViewDescriptors").strictEquals(descriptors) &&
          data.get("xrViewDescriptors").get("0").get("baseArrayLayer").strictEquals(1), "Per-eye view descriptors were lost or reordered");

    call(backend, "setXRRenderTargetTextures", {target, second});
    check(call(backend, "get", {texture}).strictEquals(data) && data.get("texture").strictEquals(second) &&
          data.get("format").strictEquals("bgra8unorm") && data.get("xrViewDescriptors").isNull(),
          "Replacing the image retained stale descriptors or format");
    check(data.get("msaaTexture").strictEquals(msaa) && data.get("msaaTextures").strictEquals(attachments),
          "Replacing the external image replaced the owned MSAA attachments");
    call(backend, "destroyTexture", {texture});
    check(first.get("destroys").strictEquals(0) && second.get("destroys").strictEquals(0), "Renderer destroyed a provider's image");
    check(msaa.get("destroys").strictEquals(1) && left.get("destroys").strictEquals(1) &&
          right.get("destroys").strictEquals(1), "Renderer did not release all its MSAA attachments");
    check(!call(backend, "has", {texture}).toBoolean(), "Deleted texture is still registered");
    auto owned = trackedResource();
    call(backend, "get", {texture}).set("texture", owned);
    call(backend, "destroyTexture", {texture});
    check(owned.get("destroys").strictEquals(1), "A new owned registration inherited external ownership");
}

JSValue configuredCanvas() {
    auto context = JSValue::object();
    context.set("count", 0);
    context.set("configure", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args&) -> JSValue {
        auto context = receiver;
        context.set("count", context.get("count").number() + 1);
        context.set("configuration", args.at(0));
        return {};
    }));
    return context;
}

void contexts(WebGPURenderer& renderer, const JSValue& backend, const JSValue& nativeDevice) {
    const auto defaultTarget = renderer.getCanvasTarget();
    const auto element = defaultTarget.get("domElement");
    const auto nativeContext = renderer.getContext();
    check(nativeContext.get("canvas").strictEquals(element) && call(element, "getContext", {"webgpu"}).strictEquals(nativeContext),
          "Default canvas context is not stable");
    check(call(element, "getContext", {"2d"}).isNull(), "An unsupported context type returned a Vulkan canvas context");
    auto options = backend.get("parameters");
    auto supplied = configuredCanvas();
    options.set("context", supplied);
    options.set("outputType", HalfFloatType);
    options.set("alpha", true);
    check(renderer.getContext().strictEquals(nativeContext), "Cached context unexpectedly changed after a parameter update");
    renderer.setSize(9, 11, false);
    check(renderer.getContext().strictEquals(supplied) && backend.get("context").strictEquals(supplied) &&
          supplied.get("count").strictEquals(1), "Resizing did not reconfigure the supplied default context exactly once");
    const auto configuration = supplied.get("configuration");
    check(configuration.get("device").strictEquals(nativeDevice) && configuration.get("alphaMode").strictEquals("premultiplied") &&
          configuration.get("format").strictEquals("rgba16float") && configuration.get("usage").strictEquals(17) &&
          configuration.get("toneMapping").get("mode").strictEquals("extended"), "Supplied context received the wrong configuration");

    auto customElement = JSValue::object(), customContext = configuredCanvas();
    customElement.set("width", 4);
    customElement.set("height", 3);
    customElement.set("getContext", JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& c) -> JSValue {
        check(receiver.strictEquals(c[0]) && args.at(0).strictEquals("webgpu"), "Wrong custom canvas context request");
        return c[1];
    }, {customElement, customContext}));
    const auto customTarget = nativeCanvasTargetConstructor().construct({customElement});
    options.set("outputType", UnsignedByteType);
    options.set("alpha", false);
    renderer.setCanvasTarget(customTarget);
    check(renderer.getContext().strictEquals(customContext), "An alternate canvas used the default context override");
    const auto customConfiguration = customContext.get("configuration");
    check(customConfiguration.get("format").strictEquals("bgra8unorm") && customConfiguration.get("alphaMode").strictEquals("opaque") &&
          customConfiguration.get("toneMapping").get("mode").strictEquals("standard"), "Alternate canvas used stale configuration");
    renderer.setCanvasTarget(defaultTarget);
    check(renderer.getContext().strictEquals(supplied) && supplied.get("count").strictEquals(1), "Returning to the default canvas lost its context");
    renderer.setCanvasTarget(customTarget);
    check(renderer.getContext().strictEquals(customContext) && customContext.get("count").strictEquals(1), "Alternate canvas context was configured twice");
    renderer.setCanvasTarget(defaultTarget);
}

bool emptyHandles(const JSValue& handle) {
    const auto values = VulkanRenderer::deviceHandles(handle);
    return !values.instance && !values.physicalDevice && !values.device && !values.queue;
}

void run(bool validation) {
    check(emptyHandles(nullptr) && emptyHandles(JSValue::object()), "An unrelated value was accepted as a native device");
    JSValue retained;
    {
        VulkanRenderer owner({8, 8, validation});
        WebGPURenderer first(owner), second(owner);
        const auto backend = first.object().get("backend");
        check(backend.get("device").isNull(), "Modern backend exported a device before initialization");
        settle(first.init());
        settle(second.init());
        retained = backend.get("device");
        const auto handles = VulkanRenderer::deviceHandles(retained);
        check(retained.strictEquals(owner.getDeviceObject()) && retained.strictEquals(second.object().get("backend").get("device")),
              "Renderers on the same Vulkan device exported different identities");
        check(handles.instance && handles.physicalDevice && handles.device && handles.queue && handles.queueIndex == 0,
              "Device identity omitted the Vulkan device, instance, physical device, or queue");
        contexts(first, backend, retained);
        externalTextures(backend);
        settle(first.dispose());
        check(VulkanRenderer::deviceHandles(retained).device == handles.device, "Disposing one renderer invalidated the shared device");
        settle(second.dispose());
        check(!validation || owner.getInfo().validationEnabled, "Vulkan validation was requested but unavailable");
        for (const auto& message : owner.getValidationMessages()) throw std::runtime_error(message);
    }
    check(emptyHandles(retained), "A retained host token exposed handles after Vulkan device destruction");
}
}

int main(int argc, char** argv) {
    try {
        run(argc > 1 && std::string_view(argv[1]) == "--validation");
        std::cout << "Canvas configurations, shared Vulkan device lifetime and XR texture ownership passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
