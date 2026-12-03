#pragma once

#include "Three.Core.h"
#include "materials/nodes/NodeMaterials.h"
#include "objects/ClippingGroup.h"
#include "renderers/common/BlendMode.h"
#include "renderers/common/Lighting.h"
#include "renderers/common/ReadbackBuffer.h"
#include "renderers/common/Storage3DTexture.h"
#include "renderers/common/StorageArrayTexture.h"
#include "renderers/common/StorageTexture.h"
#ifdef THREECPP_HAS_VULKAN
#include "renderers/webgpu/WebGPURenderer.h"
#endif

// Aggregator port of src/Three.WebGPU.js from the pinned three.js revision (see upstream.json).
//
// The pinned file re-exports the core surface, the node materials aggregator and the WebGPU renderer
// stack. The re-export list tracks the Vulkan renderer port:
//
//   export * from './Three.Core.js';                        -> #include "Three.Core.h"
//   export * from './materials/nodes/NodeMaterials.js';     -> NodeMaterials.h
//   WebGPURenderer           -> Vulkan node compute
//   WebGPUBackend            -> not ported yet
//   WebGLBackend             -> not ported yet
//   Renderer                 -> common compute orchestration
//   Backend                  -> not ported yet
//   WebGLCapabilities        -> not ported yet
//   Lighting                 -> renderers/common/Lighting.h
//   BundleGroup              -> not ported yet
//   QuadMesh                 -> not ported yet
//
// The renderer stack in this port targets Vulkan, so this aggregator stays partial until those
// modules land; it must not pretend to offer them earlier.
