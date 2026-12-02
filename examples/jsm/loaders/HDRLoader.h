#pragma once
#include "loaders/DataTextureLoader.h"
#include <cstdint>
#include <string>
#include <vector>

// The typed byte overload exposes decoded RGBE values. The DataTextureLoader API
// supplies Float32Array or half-float texels to textures and LoadingManager handlers.
class HDRLoader : public DataTextureLoader {
  public:
    explicit HDRLoader(JSValue manager = {});
    // HalfFloatType upstream, which is what the HDR cube loader defaults to.
    static constexpr double kHalfFloatType = 1016;
    static constexpr double kFloatType = 1015;
    struct Header {
        bool hasProgramType = false;
        bool hasFormat = false;
        bool hasDimensions = false;
        std::string programtype = "RGBE";
        std::string format;
        std::string comments;
        std::string string;
        double gamma = 1.0;
        double exposure = 1.0;
        int width = 0;
        int height = 0;
    };

    struct Result {
        Header header;
        // RGBA floats, four per pixel, from top to bottom as the file stores them.
        std::vector<float> data;
    };

    HDRLoader& setDataType(double value) {
        object_.set("type", value);
        return *this;
    }
    double dataType() const { return object_.get("type").toNumber(); }

    // Throws std::runtime_error with the upstream messages when the header or the scanlines
    // do not parse.
    Result parse(const std::vector<std::uint8_t>& buffer) const;
    JSValue parse(JSValue buffer) override;

    // Decodes one RGBE quadruple into RGBA floats. Exposed because it is the whole colour
    // maths of the format.
    static void rgbeToFloat(const std::uint8_t* source, std::size_t offset, float* dest,
                            std::size_t destOffset);

  private:
    HDRLoader(JSValue object, Existing existing) : DataTextureLoader(std::move(object), existing) {}
};
