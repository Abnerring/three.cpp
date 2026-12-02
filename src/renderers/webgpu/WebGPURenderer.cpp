#include "renderers/webgpu/WebGPURenderer.h"
#include "renderers/webgpu/nodes/StandardNodeLibrary.h"

WebGPURenderer::WebGPURenderer()
    : WebGPURenderer([] {
          VulkanRendererParameters parameters;
          parameters.alpha = true;
          return parameters;
      }()) {}

WebGPURenderer::WebGPURenderer(const VulkanRendererParameters& parameters)
    : Renderer(parameters, true) {
    object().set("library", nativeStandardNodeLibraryConstructor().construct());
}

WebGPURenderer::WebGPURenderer(VulkanRenderer& backend)
    : Renderer(backend, true) {
    object().set("library", nativeStandardNodeLibraryConstructor().construct());
}
