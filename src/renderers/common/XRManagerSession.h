#pragma once

#include "core/JSValue.h"

JSValue xrSetSession(const JSValue& receiver, const std::vector<JSValue>& args,
                     const std::vector<JSValue>& captures);
