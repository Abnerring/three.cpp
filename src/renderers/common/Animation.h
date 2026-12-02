#pragma once

#include "core/JSValue.h"

JSValue nativeAnimationConstructor();

// Lifetime of requests made by the native renderer's own Animation instance.
void trackRendererAnimationRequests(JSValue animation);
void closeRendererAnimationRequests(const JSValue& animation);
