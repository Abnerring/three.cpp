#pragma once

#include "core/JSMember.h"
#include "renderers/VulkanRenderer.h"

// Common renderer state and node orchestration. WebGPURenderer selects the
// modern node path while Vulkan owns the device, queues and command buffers.
class Renderer {
  public:
    virtual ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    JSValue init();
    JSValue dispose();
    JSValue setAnimationLoop(JSValue callback);
    JSValue getAnimationLoop() const;
    void setOpaqueSort(JSValue method);
    void setTransparentSort(JSValue method);
    void setRenderObjectFunction(JSValue method);
    JSValue getRenderObjectFunction() const;
    void renderObject(JSValue object, JSValue scene, JSValue camera, JSValue geometry, JSValue material,
                      JSValue group, JSValue lights, JSValue clippingContext = nullptr, JSValue passId = nullptr);
    JSValue render(JSValue scene, JSValue camera);
    JSValue compute(JSValue computeNodes, JSValue dispatchSize = nullptr);
    JSValue computeAsync(JSValue computeNodes, JSValue dispatchSize = nullptr);
    JSValue getArrayBufferAsync(JSValue attribute, JSValue target = nullptr,
                                JSValue offset = JSValue(0), JSValue count = JSValue(-1));
    Color& getClearColor(Color& target) const;
    void setClearColor(JSValue color, double alpha = 1);
    void setClearColor(const Color& color, double alpha = 1);
    double getClearAlpha() const;
    void setClearAlpha(double alpha);
    double getClearDepth() const;
    void setClearDepth(double depth);
    std::uint32_t getClearStencil() const;
    void setClearStencil(std::uint32_t stencil);
    void clear(bool color = true, bool depth = true, bool stencil = true);
    void clearColor();
    void clearDepth();
    void clearStencil();
    JSValue clearAsync(bool color = true, bool depth = true, bool stencil = true);
    JSValue clearColorAsync();
    JSValue clearDepthAsync();
    JSValue clearStencilAsync();
    void setRenderTarget(JSValue target, std::uint32_t activeCubeFace = 0, std::uint32_t activeMipmapLevel = 0);
    JSValue getRenderTarget() const;
    void setOutputRenderTarget(JSValue target);
    JSValue getOutputRenderTarget() const;
    bool isOutputTarget() const;
    bool needsFrameBufferTarget() const;
    JSValue getCanvasTarget() const;
    JSValue getContext() const;
    void setCanvasTarget(JSValue target);
    void setSize(double width, double height, bool updateStyle = true);
    void setPixelRatio(double value = 1);
    double getPixelRatio() const;
    std::uint32_t getActiveCubeFace() const;
    std::uint32_t getActiveMipmapLevel() const;
    Renderer& setMRT(JSValue mrt);
    JSValue getMRT() const;
    void initRenderTarget(JSValue target);
    void copyFramebufferToTexture(JSValue framebufferTexture, JSValue rectangle = nullptr);
    JSValue readRenderTargetPixelsAsync(JSValue target, std::uint32_t x, std::uint32_t y,
                                        std::uint32_t width, std::uint32_t height,
                                        std::uint32_t textureIndex = 0, std::uint32_t faceIndex = 0);
    VulkanRenderer& vulkanBackend();
    JSValue object() const { return object_; }
    JSValue info;
    JSValue xr;
    JSMember lighting{&object_, "lighting"};

  protected:
    explicit Renderer(const VulkanRendererParameters& parameters, bool webgpu);
    explicit Renderer(VulkanRenderer& backend, bool webgpu);

  private:
    struct State;
    Renderer(VulkanRendererParameters parameters, VulkanRenderer* backend, bool webgpu);
    std::shared_ptr<State> state_;
    JSValue object_;
};
