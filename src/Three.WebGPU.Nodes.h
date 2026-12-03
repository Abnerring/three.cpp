#pragma once

#include "Three.Core.h"
#include "materials/nodes/NodeMaterials.h"
#include "objects/ClippingGroup.h"
#include "renderers/common/BlendMode.h"
#include "renderers/common/Lighting.h"
#include "renderers/common/ReadbackBuffer.h"
#include "renderers/common/StorageTexture.h"
#ifdef THREECPP_HAS_VULKAN
#include "renderers/webgpu/WebGPURenderer.h"
#endif

// Aggregator port of src/Three.WebGPU.Nodes.js from the pinned three.js revision (see upstream.json).
//
// The pinned file re-exports the core surface, the node materials aggregator and a set of renderer
// classes. Only the aggregators that are ported can be included here; the rest are listed so the gap
// is explicit instead of silently missing:
//
//   export * from './Three.Core.js';                        -> #include "Three.Core.h"
//   export * from './materials/nodes/NodeMaterials.js';     -> NodeMaterials.h
//   WebGPURenderer           -> Vulkan node compute
//   WebGPUBackend            -> not ported yet
//   WebGLBackend             -> not ported yet
//   Lighting                 -> renderers/common/Lighting.h
//   BundleGroup              -> not ported yet
//   QuadMesh                 -> not ported yet
//   PMREMGenerator           -> not ported yet
//   RenderPipeline           -> not ported yet
//   DirectRenderPipeline     -> not ported yet
//
// Partial aggregator for the pinned WebGPU nodes entry.
