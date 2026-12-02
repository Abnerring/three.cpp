#pragma once

#include "core/JSModuleObject.h"
#include "textures/TextureSource.h"

#include <functional>

// Native port of examples/jsm/textures/FlakesTexture.js at the pinned three.js revision.
//
// The browser version returns an HTMLCanvasElement from its constructor. Native hosts use
// the same { width, height, data } image descriptor consumed by CanvasTexture instead. The
// module facade exposes that descriptor so callers can pass it to CanvasTexture unchanged.
namespace FlakesTexture {

using RandomSource = std::function<double()>;

TextureImage::Ptr create(double width = 512, double height = 512, RandomSource random = {});
JSValue nativeFlakesTextureModule();
JSValue nativeFlakesTextureBinding(const std::string& name);
JSValue nativeFlakesTextureConstructor();

} // namespace FlakesTexture

inline constexpr JSModuleObject FlakesTextureModule(FlakesTexture::nativeFlakesTextureModule);
