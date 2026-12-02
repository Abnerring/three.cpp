#pragma once

#include "core/JSValue.h"

// Modern renderer XR state from three.js. Session presentation requires an XR host.
JSValue nativeXRManagerConstructor();

// Native session providers can supply an XRGPUBinding factory on their own
// session. Other sessions continue to use the realm's XRGPUBinding.
inline constexpr char xrSessionWebGPUBindingSlot[] = "XRManager.nativeWebGPUBinding";
