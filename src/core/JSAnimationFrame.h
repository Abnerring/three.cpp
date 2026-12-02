#pragma once
#include "core/JSValue.h"

// A native frame provider for a headless renderer. Pending callbacks run on
// the owning thread when its event loop calls drainHostTasks().
JSValue createNativeAnimationFrameContext();
// Cancels every request owned by this context, including any already selected
// for the current frame. The renderer calls this when its C++ wrapper dies.
void closeNativeAnimationFrameContext(const JSValue& context);
