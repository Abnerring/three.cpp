#pragma once
#include "core/JSValue.h"

// Remove queued instances of this callback. A task already running is unaffected.
void cancelHostTask(const JSValue& callback);
