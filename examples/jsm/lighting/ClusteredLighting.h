#pragma once

#include "renderers/common/Lighting.h"

JSValue nativeClusteredLightingModule();
JSValue nativeClusteredLightingBinding(const std::string& name);
JSValue nativeClusteredLightingConstructor();

class ClusteredLighting : public Lighting {
  public:
    explicit ClusteredLighting(int maxLights = 1024, int tileSize = 32, int zSlices = 24,
                               int maxLightsPerCluster = 64)
        : Lighting(nativeClusteredLightingConstructor().construct({maxLights, tileSize, zSlices, maxLightsPerCluster})) {}
};
