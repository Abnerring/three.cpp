#include "renderers/webgpu/WebGPURenderer.h"

WebGPURenderer::WebGPURenderer()
    : WebGPURenderer([] {
          VulkanRendererParameters parameters;
          parameters.alpha = true;
          return parameters;
      }()) {}

WebGPURenderer::WebGPURenderer(const VulkanRendererParameters& parameters)
    : Renderer(parameters, true) {}

WebGPURenderer::WebGPURenderer(VulkanRenderer& backend)
    : Renderer(backend, true) {}
