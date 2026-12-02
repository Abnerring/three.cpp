#pragma once

#include "core/JSValue.h"

JSValue nativeRNoiseModule();
JSValue nativeRNoiseBinding(const std::string& name);
JSValue bindAnalyticNoise(const JSValue& resolution, const JSValue& seed = {});
