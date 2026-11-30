#pragma once

#include "core/JSValue.h"

class VulkanRenderer;

// The managed result retains the builder's node lists, storage attributes, and
// uniform values in the renderer's WeakMap keyed by the compute node.
JSValue buildRendererComputeProgram(const JSValue& computeNode, const JSValue& renderer);
void dispatchRendererComputeProgram(VulkanRenderer& backend, const JSValue& program, const JSValue& dispatchSize);
