#pragma once

#include "core/JSValue.h"

JSValue xrOnSessionEnd(const JSValue& receiver, const std::vector<JSValue>& args,
                       const std::vector<JSValue>& captures);
JSValue xrCreateLayer(const JSValue& receiver, const std::vector<JSValue>& args,
                      const std::vector<JSValue>& captures);
JSValue xrCreateQuadLayer(const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&);
JSValue xrCreateCylinderLayer(const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&);
JSValue xrRenderLayers(const JSValue&, const std::vector<JSValue>&, const std::vector<JSValue>&);
