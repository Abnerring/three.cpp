#include "loaders/HDRCubeTextureLoader.h"

#include "extras/DataUtils.h"
#include "textures/DataTexture.h"

#include <algorithm>

namespace {
HDRLoader copyHDRLoader(const HDRLoader& loader) {
    // HDRLoader facades normally share their JavaScript object. A cube loader owns its parser.
    HDRLoader copy;
    const auto source = loader.object();
    auto target = copy.object();
    for (const auto& key : source.ownPropertyKeys())
        target.defineProperty(key, *source.getOwnPropertyDescriptor(key));
    return copy;
}
}

HDRCubeTextureLoader::HDRCubeTextureLoader(const HDRCubeTextureLoader& other)
    : _hdrLoader(copyHDRLoader(other._hdrLoader)), _type(other._type) {}

HDRCubeTextureLoader& HDRCubeTextureLoader::operator=(const HDRCubeTextureLoader& other) {
    if (this != &other) {
        _hdrLoader = copyHDRLoader(other._hdrLoader);
        _type = other._type;
    }
    return *this;
}

std::shared_ptr<CubeTexture> HDRCubeTextureLoader::createTexture() const {
    auto texture = std::make_shared<CubeTexture>();
    texture->type = _type;

    // Both float cases do the same four assignments, and a type that is neither falls through
    // without touching anything.
    if (_type == HDRLoader::kFloatType || _type == HDRLoader::kHalfFloatType) {
        texture->colorSpace = LinearSRGBColorSpace;
        texture->minFilter = LinearFilter;
        texture->magFilter = LinearFilter;
        texture->generateMipmaps = false;
    }
    return texture;
}

bool HDRCubeTextureLoader::setFace(CubeTexture& texture, int index,
                                   const HDRLoader::Result& result) const {
    if (index < 0 || index > 5) return false;
    TextureImage::Data pixels;
    const auto type = _hdrLoader.dataType();
    if (type == FloatType) {
        pixels = Float32Array(result.data);
    } else if (type == HalfFloatType) {
        Uint16Array half(result.data.size());
        for (std::size_t i = 0; i < result.data.size(); ++i)
            half[i] = toHalfFloat(std::min(result.data[i], 65504.0f));
        pixels = std::move(half);
    } else {
        throw JSTypeError("THREE.HDRLoader: Unsupported type: " + JSValue(type).toString());
    }

    auto face = std::make_shared<DataTexture>(std::move(pixels), result.header.width, result.header.height);
    face->type = texture.type;
    face->colorSpace = texture.colorSpace;
    face->format = texture.format;
    face->minFilter = texture.minFilter;
    face->magFilter = texture.magFilter;
    face->generateMipmaps = texture.generateMipmaps;
    // The typed face descriptor and its DataTexture share the same pixel view.
    auto image = std::make_shared<TextureImage>(*face->image.get());
    image->texture = std::move(face);
    if (texture.images.get() == nullptr) texture.images = TextureImage::array();
    auto& faces = texture.images->faces;
    const auto slot = static_cast<std::size_t>(index);
    if (slot >= faces.size()) faces.resize(slot + 1);
    faces[slot] = std::move(image);
    if (faces.size() == 6 && std::all_of(faces.begin(), faces.end(), [](const auto& entry) { return bool(entry); }))
        texture.needsUpdate = true;
    return true;
}
