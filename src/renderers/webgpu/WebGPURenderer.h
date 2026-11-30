#pragma once

#include "renderers/common/Renderer.h"

class WebGPURenderer final : public Renderer {
  public:
    WebGPURenderer();
    explicit WebGPURenderer(const VulkanRendererParameters& parameters);
    // The shared backend must outlive this renderer.
    explicit WebGPURenderer(VulkanRenderer& backend);
};
