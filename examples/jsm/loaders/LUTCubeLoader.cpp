#include "loaders/LUTCubeLoader.h"

#include "constants.h"
#include "math/JSNumberMath.h"

#include <regex>
#include <stdexcept>
#include <variant>

namespace {

template <class Array>
void parseTexels(const std::string& input, Array& data, double scale) {
    static const std::regex lineEnd("\r\n?|\n|\xe2\x80[\xa8\xa9]");
    static const std::regex row(R"(^([\d.e+-]+) +([\d.e+-]+) +([\d.e+-]+) *$)");
    std::size_t offset = 0;
    std::smatch match;
    for (std::sregex_token_iterator line(input.begin(), input.end(), lineEnd, -1), end;
         line != end && offset < data.size(); ++line) {
        if (!std::regex_match(line->first, line->second, match, row)) continue;
        for (int channel = 1; channel <= 3; ++channel)
            data[offset++] = JSValue(match[channel].str()).toNumber() * scale;
        data[offset++] = scale;
    }
}

}

LUTCubeLoader::Result LUTCubeLoader::parse(const std::string& input) const {
    static const std::regex regExpTitle("TITLE +\"([^\"]*)\"");
    static const std::regex regExpSize(R"(LUT_3D_SIZE +(\d+))");
    static const std::regex regExpDomainMin(R"(DOMAIN_MIN +([\d.e+-]+) +([\d.e+-]+) +([\d.e+-]+))");
    static const std::regex regExpDomainMax(R"(DOMAIN_MAX +([\d.e+-]+) +([\d.e+-]+) +([\d.e+-]+))");

    Result result;
    std::smatch match;
    if (std::regex_search(input, match, regExpTitle)) result.title = match[1].str();

    if (!std::regex_search(input, match, regExpSize))
        throw std::runtime_error("THREE.LUTCubeLoader: Missing LUT_3D_SIZE information");
    result.size = JSValue(match[1].str()).toNumber();
    const auto length = JSNumberMath::pow(result.size, 3) * 4;
    const bool isByteType = _type == UnsignedByteType;
    using Texels = std::variant<Uint8Array, Float32Array>;
    auto data = isByteType ? Texels(std::in_place_type<Uint8Array>, length)
                           : Texels(std::in_place_type<Float32Array>, length);

    if (std::regex_search(input, match, regExpDomainMin))
        result.domainMin.set(JSValue(match[1].str()).toNumber(), JSValue(match[2].str()).toNumber(),
                             JSValue(match[3].str()).toNumber());
    if (std::regex_search(input, match, regExpDomainMax))
        result.domainMax.set(JSValue(match[1].str()).toNumber(), JSValue(match[2].str()).toNumber(),
                             JSValue(match[3].str()).toNumber());

    if (result.domainMin.x > result.domainMax.x || result.domainMin.y > result.domainMax.y ||
        result.domainMin.z > result.domainMax.z)
        throw std::runtime_error("THREE.LUTCubeLoader: Invalid input domain");

    result.texture3D = std::visit([&](auto& texels) {
        parseTexels(input, texels, isByteType ? 255 : 1);
        return std::make_shared<Data3DTexture>(std::move(texels), result.size, result.size, result.size);
    }, data);
    auto& texture = *result.texture3D;
    texture.type = _type;
    texture.magFilter = LinearFilter;
    texture.minFilter = LinearFilter;
    texture.wrapS = ClampToEdgeWrapping;
    texture.wrapT = ClampToEdgeWrapping;
    texture.wrapR = ClampToEdgeWrapping;
    texture.generateMipmaps = false;
    texture.needsUpdate = true;
    return result;
}
