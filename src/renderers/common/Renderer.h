#pragma once

#include "renderers/VulkanRenderer.h"

// Common renderer state and node orchestration. WebGPURenderer selects the
// modern node path while Vulkan owns the device, queues and command buffers.
class Renderer {
  public:
    virtual ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    JSValue init();
    JSValue render(JSValue scene, JSValue camera);
    JSValue compute(JSValue computeNodes, JSValue dispatchSize = nullptr);
    JSValue computeAsync(JSValue computeNodes, JSValue dispatchSize = nullptr);
    JSValue getArrayBufferAsync(JSValue attribute, JSValue target = nullptr,
                                JSValue offset = JSValue(0), JSValue count = JSValue(-1));
    VulkanRenderer& vulkanBackend();
    JSValue object() const { return object_; }
    JSValue info;

  protected:
    explicit Renderer(const VulkanRendererParameters& parameters, bool webgpu);
    explicit Renderer(VulkanRenderer& backend, bool webgpu);

  private:
    struct State;
    Renderer(VulkanRendererParameters parameters, VulkanRenderer* backend, bool webgpu);
    std::shared_ptr<State> state_;
    JSValue object_;
};
