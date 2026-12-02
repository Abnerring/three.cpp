#pragma once
#include "loaders/HDRLoader.h"
#include "textures/CubeTexture.h"

#include <memory>

// Native HDR cube assembly for the pinned examples/jsm/loaders/HDRCubeTextureLoader.js.
// Callers supply the six decoded faces through setFace in cube map order (+X, -X, +Y, -Y, +Z, -Z).
class HDRCubeTextureLoader {
  public:
    HDRCubeTextureLoader() = default;
    HDRCubeTextureLoader(const HDRCubeTextureLoader& other);
    HDRCubeTextureLoader& operator=(const HDRCubeTextureLoader& other);

    // Upstream defaults to half floats, which is what the cube variant wants.
    double type() const { return _type; }

    // Forwards to the owned HDR loader so both agree on the target type.
    HDRCubeTextureLoader& setDataType(double value) {
        _type = value;
        _hdrLoader.setDataType(value);
        return *this;
    }

    const HDRLoader& hdrLoader() const { return _hdrLoader; }

    // Builds the cube texture upstream creates at the top of load: the type is recorded and,
    // for the two float types only, the colour space and filtering are pinned to linear with
    // no mipmaps. Any other type leaves the defaults alone, matching the switch with two
    // identical cases and no default.
    std::shared_ptr<CubeTexture> createTexture() const;

    // Stores the decoded pixels in a DataTexture using the parser's numeric type and copies
    // the cube's texture settings onto that face. Once all six faces exist the cube needs upload.
    bool setFace(CubeTexture& texture, int index, const HDRLoader::Result& result) const;

  private:
    HDRLoader _hdrLoader;
    double _type = HDRLoader::kHalfFloatType;
};
