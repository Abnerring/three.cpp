#ifndef THREECPP_VULKAN_RENDERER_H
#define THREECPP_VULKAN_RENDERER_H

#include "../constants.h"
#include "math/Color.h"
#include "core/JSValue.h"
#include "core/TypedArray.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

class RenderTarget;
class Scene;
class Camera;
class Vector4;
struct VkInstance_T;
struct VkPhysicalDevice_T;
struct VkDevice_T;
struct VkQueue_T;
class OpenXRVulkanGraphics;

// Borrowed handles on the render thread, for native providers that use the
// renderer's device (for example, a Vulkan XR graphics binding).
struct VulkanDeviceHandles {
    VkInstance_T* instance = nullptr;
    VkPhysicalDevice_T* physicalDevice = nullptr;
    VkDevice_T* device = nullptr;
    VkQueue_T* queue = nullptr;
    std::uint32_t queueFamilyIndex = 0;
    std::uint32_t queueIndex = 0;
};

struct VulkanRendererParameters {
    std::uint32_t width = 256;
    std::uint32_t height = 256;
    bool validation = false;
    bool alpha = false;
    bool premultipliedAlpha = true;
    // WebGLRenderer creates its own context with alpha enabled. This override
    // also models applications that provide an opaque native context.
    bool contextAlpha = true;
    // Optional Win32 HWND. The caller owns the window and its message loop.
    void* win32Window = nullptr;
    bool stencil = false;
    bool reversedDepthBuffer = false;
    // Requests multiview for XR sessions on the modern renderer.
    bool multiview = false;
    std::shared_ptr<const OpenXRVulkanGraphics> openXR;
};

struct VulkanRendererInfo {
    std::string deviceName;
    double frame = 0;
    double calls = 0;
    double triangles = 0;
    double lines = 0;
    double points = 0;
    std::uint64_t attributeBuffers = 0;
    std::uint64_t attributeUploadBuffers = 0;
    std::uint64_t textureImages = 0, textureUploads = 0;
    std::uint64_t computePipelines = 0;
    // Actual live target allocations (including the screen and internal spare), not cache keys.
    std::uint64_t renderTargets = 0, renderTargetImages = 0;
    bool validationEnabled = false;
};

// Vulkan graphics renderer. Pixel rows are returned from top to bottom.
class Texture;
class VulkanRenderer : public std::enable_shared_from_this<VulkanRenderer> {
  public:
    // Tag modern GPU allocations with the calling common renderer. Nested draws
    // restore the previous caller when their submission returns.
    class ResourceScope {
      public:
        explicit ResourceScope(const void* renderer);
        ~ResourceScope();
        ResourceScope(const ResourceScope&) = delete;
        ResourceScope& operator=(const ResourceScope&) = delete;
      private:
        const void* previous;
    };
    void releaseRendererResources(const void* renderer);
    // Safe to invoke during wrapper destruction even after this backend has gone away.
    std::function<void()> makeRendererResourceCleanup(const void* renderer) const;
    JSValue getDeviceObject() const;
    // Returns empty handles for an expired device or a value from another host.
    static VulkanDeviceHandles deviceHandles(const JSValue& device);

    explicit VulkanRenderer(const VulkanRendererParameters& parameters = {});
    ~VulkanRenderer();
    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;

    bool autoClear = true;
    bool autoClearColor = true;
    bool autoClearDepth = true;
    bool sortObjects = true;
    // Upstream renderers expose the coordinate system they draw with.
    double coordinateSystem = WebGLCoordinateSystem;
    bool srgbOutput = true;
    JSValue clippingPlanes = JSValue::array();
    JSValue localClippingEnabled = false;

    // The same mutable statistics object exposed by WebGLRenderer. GPU draw
    // helpers retain the original object, as upstream closures do.
    JSValue info;

    void setSize(std::uint32_t width, std::uint32_t height);
    std::uint32_t getWidth() const;
    std::uint32_t getHeight() const;
    // Coordinates follow three.js: x/y identify the lower left corner. The
    // renderer currently uses a pixel ratio of one, including for render targets.
    // Negative dimensions update getters but preserve the last valid GPU rectangle.
    void setViewport(HIGH_PRECISION x, HIGH_PRECISION y, HIGH_PRECISION width, HIGH_PRECISION height);
    void setViewport(const Vector4& viewport);
    Vector4& getViewport(Vector4& target) const;
    Vector4& getCurrentViewport(Vector4& target) const;
    void setScissor(HIGH_PRECISION x, HIGH_PRECISION y, HIGH_PRECISION width, HIGH_PRECISION height);
    void setScissor(const Vector4& scissor);
    Vector4& getScissor(Vector4& target) const;
    void setScissorTest(bool enabled);
    bool getScissorTest() const;
    void setClearColor(const Color& color, HIGH_PRECISION alpha = 1);
    const Color& getClearColor() const;
    HIGH_PRECISION getClearAlpha() const;
    void clear(bool color = true, bool depth = true);
    void render(Scene& scene, Camera& camera);
    // Original managed scene graph, including ObjectLoader results. The stable
    // renderer object is passed unchanged to source callbacks. Its properties
    // are the managed API; the typed overload remains a compatibility entry.
    JSValue object();
    JSValue render(JSValue scene, JSValue camera);
    // Present the default framebuffer from the window thread after drawing a frame.
    // Returns true when queued, false when there is no window or frame to present,
    // or while the swapchain is unavailable (for example, during minimization).
    bool present();
    // Rendering into an offscreen target follows WebGL: the renderer temporarily takes
    // the target size, and restoring a null target restores the previous size.
    void setRenderTarget(std::shared_ptr<RenderTarget> target, std::uint32_t activeCubeFace = 0,
                          std::uint32_t activeMipmapLevel = 0);
    // The active face and mip level of the bound target, as upstream exposes them.
    // Upstream _equirectToCubeUV: draws an equirectangular source into all six faces of a
    // cube target through the PMREM program. The convolution passes are not part of this.
    void renderEquirectangularToCube(const std::shared_ptr<Texture>& source,
                                     const std::shared_ptr<RenderTarget>& target);
    // The initial Gaussian blur used by PMREMGenerator.fromScene: clamp sigma to pi,
    // split its variance between source -> temporary and temporary -> source passes.
    // Both targets must be distinct, equally sized cubes; source must contain all faces.
    // This does not perform the subsequent GGX prefilter or allocate a PMREM mip chain.
    void blurCube(const std::shared_ptr<RenderTarget>& source,
                  const std::shared_ptr<RenderTarget>& destination, double sigma);
    std::uint32_t getActiveCubeFace() const;
    std::uint32_t getActiveMipmapLevel() const;
    std::shared_ptr<RenderTarget> getRenderTarget() const;
    // Rows are top to bottom, matching readPixels() on this renderer.
    std::vector<std::uint8_t> readRenderTargetPixels(RenderTarget& target, std::uint32_t x,
                                                  std::uint32_t y, std::uint32_t width,
                                                  std::uint32_t height);
    // HalfFloat values are raw IEEE-754 binary16 component bits, never normalized bytes.
    std::vector<std::uint16_t> readRenderTargetHalfFloatPixels(RenderTarget& target, std::uint32_t x,
                                                            std::uint32_t y, std::uint32_t width,
                                                            std::uint32_t height);
    void readRenderTargetPixels(RenderTarget& target, std::uint32_t x, std::uint32_t y,
                                std::uint32_t width, std::uint32_t height, Uint16Array& buffer);
    std::vector<std::uint8_t> readPixels() const;
    std::vector<std::uint16_t> readPixelsHalfFloat() const;
    const VulkanRendererInfo& getInfo() const;
    std::vector<std::string> getValidationMessages() const;

  private:
    friend struct VulkanCompute;
    friend struct VulkanNodeRender;
    struct Impl;
    std::unique_ptr<Impl> impl;
};

#endif
