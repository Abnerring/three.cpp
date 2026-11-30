#include "cameras/OrthographicCamera.h"
#include "core/NativeArray.h"
#include "geometries/PlaneGeometry.h"
#include "materials/RawShaderMaterial.h"
#include "math/Box3.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "objects/Mesh.h"
#include "renderers/VulkanRenderer.h"
#include "renderers/WebGL3DRenderTarget.h"
#include "renderers/WebGLRenderTarget.h"
#include "scenes/Scene.h"
#include "textures/Data3DTexture.h"
#include "textures/DataArrayTexture.h"
#include "textures/DataTexture.h"
#include "textures/DepthTexture.h"
#include "textures/FramebufferTexture.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using Args = std::vector<JSValue>;
using Pixel = std::array<int, 4>;

constexpr int screenSize = 64;
constexpr unsigned readFramebuffer = 0x8ca8;
constexpr unsigned drawFramebuffer = 0x8ca9;
constexpr unsigned drawBinding = 0x8ca6;
constexpr unsigned readBinding = 0x8caa;
constexpr unsigned colorAttachment0 = 0x8ce0;
constexpr unsigned texture3D = 0x806f;
constexpr Pixel red{255, 0, 0, 255};
constexpr Pixel green{0, 255, 0, 255};
constexpr Pixel blue{0, 0, 255, 255};
constexpr Pixel yellow{255, 255, 0, 255};
constexpr Pixel magenta{255, 0, 255, 255};

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> values) {
    auto result = JSValue::object();
    for (const auto& [key, value] : values) result.set(key, value);
    return result;
}

JSValue point(int x, int y) {
    return nativeVector2Constructor().construct({x, y});
}

JSValue point3(int x, int y, int z) {
    return nativeVector3Constructor().construct({x, y, z});
}

JSValue region(int x, int y, int width, int height) {
    return fields({{"min", point(x, y)}, {"max", point(x + width, y + height)}});
}

JSValue scene(const char* fragment, JSValue uniforms = JSValue::object()) {
    constexpr auto vertex = R"(
        precision highp float;
        in vec3 position;
        in vec2 uv;
        uniform mat4 projectionMatrix;
        uniform mat4 modelViewMatrix;
        out vec2 vUv;
        void main() {
            vUv = uv;
            gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.);
        }
    )";
    const auto material = nativeRawShaderMaterialConstructor().construct({fields({
        {"glslVersion", GLSL3}, {"vertexShader", vertex}, {"fragmentShader", fragment}, {"uniforms", uniforms}
    })});
    const auto mesh = nativeMeshConstructor().construct({nativePlaneGeometryConstructor().construct({2, 2}), material});
    const auto world = nativeSceneConstructor().construct();
    call(world, "add", {mesh});
    return world;
}

constexpr auto quadrants = R"(
    precision highp float;
    in vec2 vUv;
    out vec4 color;
    void main() {
        if (vUv.y < .5) {
            color = vUv.x < .5 ? vec4(1., 0., 0., 1.) : vec4(0., 1., 0., 1.);
        } else {
            color = vUv.x < .5 ? vec4(0., 0., 1., 1.) : vec4(1., 1., 0., 1.);
        }
    }
)";

JSValue target(int size, int format = RGBAFormat) {
    return nativeWebGLRenderTargetConstructor().construct({size, size, fields({
        {"depthBuffer", false}, {"format", format}, {"magFilter", NearestFilter}, {"minFilter", NearestFilter}
    })});
}

struct Fixture {
    VulkanRenderer renderer;
    JSValue facade;
    JSValue gl;
    JSValue camera;

    explicit Fixture(bool validation, bool contextAlpha = true)
        : renderer({screenSize, screenSize, validation, false, true, contextAlpha}), facade(renderer.object()), gl(call(facade, "getContext")),
          camera(nativeOrthographicCameraConstructor().construct({-1, 1, 1, -1, .1, 10})) {
        renderer.srgbOutput = false;
        facade.set("outputColorSpace", LinearSRGBColorSpace);
        camera.get("position").set("z", 3);
    }

    void bind(JSValue renderTarget = nullptr) {
        call(facade, "setRenderTarget", {renderTarget});
    }

    void draw(const JSValue& world) {
        renderer.render(world, camera);
    }

    void sample(const JSValue& texture) {
        constexpr auto fragment = R"(
            precision highp float;
            uniform highp sampler2D image;
            in vec2 vUv;
            out vec4 color;
            void main() { color = texture(image, vUv); }
        )";
        bind();
        draw(scene(fragment, fields({{"image", fields({{"value", texture}})}})));
    }

    void noError(const std::string& label) const {
        const auto error = call(gl, "getError");
        require(error.strictEquals(0), label + " left GL error " + error.toString());
    }

    void checkValidation() const {
        const auto messages = renderer.getValidationMessages();
        for (const auto& message : messages) std::cerr << message << '\n';
        require(messages.empty(), "Texture copies produce no collected Vulkan validation messages");
    }
};

void expectTexel(const std::vector<std::uint8_t>& image, int textureSize, int x, int y, const Pixel& expected) {
    require(image.size() == screenSize * screenSize * 4, "Sampling produced a complete screen image");
    const int sampleX = (2 * x + 1) * screenSize / (2 * textureSize);
    const int sampleY = screenSize - 1 - (2 * y + 1) * screenSize / (2 * textureSize);
    const int offset = (sampleY * screenSize + sampleX) * 4;
    for (std::size_t channel = 0; channel < expected.size(); ++channel) {
        const int actual = image[offset + channel];
        require(std::abs(actual - expected[channel]) <= 1,
            "Texel (" + std::to_string(x) + ", " + std::to_string(y) + ") channel " + std::to_string(channel) +
            " expected " + std::to_string(expected[channel]) + ", got " + std::to_string(actual));
    }
}

void expectRegion(const Fixture& fixture, int size, int x, int y) {
    const auto image = fixture.renderer.readPixels();
    expectTexel(image, size, x, y, red);
    expectTexel(image, size, x + 1, y, green);
    expectTexel(image, size, x, y + 1, blue);
    expectTexel(image, size, x + 1, y + 1, yellow);
    if (size > 2) {
        expectTexel(image, size, 3, 0, magenta);
        expectTexel(image, size, 3, 3, magenta);
    }
}

void copyFramebuffer(bool validation) {
    Fixture fixture(validation);
    const auto pattern = scene(quadrants);
    const auto destination = nativeFramebufferTextureConstructor().construct({2, 2});
    fixture.draw(pattern);
    call(fixture.facade, "copyFramebufferToTexture", {destination, point(31, 31)});
    fixture.noError("Copying a screen framebuffer region");
    fixture.sample(destination);
    expectRegion(fixture, 2, 0, 0);

    const auto offscreen = target(8);
    fixture.bind(offscreen);
    fixture.draw(pattern);
    const auto framebuffer = call(fixture.gl, "getParameter", {drawBinding});
    fixture.bind();
    const auto state = fixture.facade.get("state");
    call(state, "bindFramebuffer", {readFramebuffer, framebuffer});
    const auto offscreenCopy = nativeFramebufferTextureConstructor().construct({2, 2});
    call(fixture.facade, "copyFramebufferToTexture", {offscreenCopy, point(3, 3)});
    fixture.noError("Copying from an independently bound read framebuffer");
    require(call(fixture.gl, "getParameter", {readBinding}).sameValue(framebuffer) &&
        call(fixture.gl, "getParameter", {drawBinding}).isNull(), "Framebuffer-to-texture copy preserves both bindings");
    call(state, "bindFramebuffer", {readFramebuffer, nullptr});
    fixture.sample(offscreenCopy);
    expectRegion(fixture, 2, 0, 0);
    fixture.checkValidation();
}

void copyRenderedTexture(bool validation) {
    Fixture fixture(validation);
    const auto source = target(8);
    const auto destination = target(4);
    fixture.bind(source);
    fixture.draw(scene(quadrants));
    fixture.bind(destination);
    fixture.draw(scene("precision highp float;out vec4 color;void main(){color=vec4(1.,0.,1.,1.);}"));
    fixture.bind();
    const auto srcTexture = source.get("texture");
    const auto dstTexture = destination.get("texture");
    const auto version = dstTexture.get("version");
    call(fixture.facade, "copyTextureToTexture", {srcTexture, dstTexture, region(3, 3, 2, 2), point(1, 2)});
    fixture.noError("Copying a rendered texture region");
    require(dstTexture.get("version").sameValue(version) && destination.get("texture").sameValue(dstTexture),
        "The copy preserves the application texture identity and version");
    require(call(fixture.gl, "getParameter", {readBinding}).isNull() &&
        call(fixture.gl, "getParameter", {drawBinding}).isNull(), "The copy releases the two temporary framebuffers");
    fixture.sample(dstTexture);
    expectRegion(fixture, 4, 1, 2);
    fixture.checkValidation();
}

void copyDepthTexture(bool validation) {
    Fixture fixture(validation);
    constexpr int size = 4;
    const auto srcDepth = nativeDepthTextureConstructor().construct({size, size, UnsignedShortType});
    const auto dstDepth = nativeDepthTextureConstructor().construct({size, size, UnsignedShortType});
    const auto source = nativeWebGLRenderTargetConstructor().construct({size, size, fields({{"depthTexture", srcDepth}})});
    const auto destination = nativeWebGLRenderTargetConstructor().construct({size, size, fields({{"depthTexture", dstDepth}})});

    const auto clearDepth = [&](const JSValue& renderTarget, double value) {
        fixture.bind(renderTarget);
        call(fixture.gl, "clearDepth", {value});
        call(fixture.facade, "clear", {false, true, false});
        call(fixture.gl, "clearDepth", {1});
    };
    clearDepth(source, .25);
    clearDepth(destination, .75);
    fixture.bind();
    fixture.noError("Initializing both depth targets");

    const auto destinationVersion = dstDepth.get("version");
    // The pinned renderer passes width and height as the upper blit endpoints.
    // Starting both rectangles at zero selects a 2x2 subregion without scaling.
    call(fixture.facade, "copyTextureToTexture", {srcDepth, dstDepth, region(0, 0, 2, 2), point(0, 0)});
    fixture.noError("Copying between single-sample depth textures");
    require(dstDepth.get("version").sameValue(destinationVersion),
        "The copy preserves the destination DepthTexture version");

    constexpr auto fragment = R"(
        precision highp float;
        uniform highp sampler2D depthMap;
        in vec2 vUv;
        out vec4 color;
        void main() { color = vec4(vec3(texture(depthMap, vUv).r), 1.); }
    )";
    fixture.draw(scene(fragment, fields({{"depthMap", fields({{"value", dstDepth}})}})));
    const auto image = fixture.renderer.readPixels();
    const Pixel copied{64, 64, 64, 255};
    const Pixel preserved{191, 191, 191, 255};
    expectTexel(image, size, 0, 0, copied);
    expectTexel(image, size, 1, 1, copied);
    expectTexel(image, size, 2, 0, preserved);
    expectTexel(image, size, 0, 2, preserved);
    expectTexel(image, size, 3, 3, preserved);
    fixture.noError("Sampling the copied depth texture");
    fixture.checkValidation();
}

void setTexel(Uint8Array& data, int x, int y, const Pixel& rgba) {
    for (std::size_t channel = 0; channel < rgba.size(); ++channel)
        data[(y * 4 + x) * 4 + channel] = std::uint8_t(rgba[channel]);
}

void rejectFramebufferCopyWithoutAlpha(bool validation) {
    Fixture fixture(validation, false);
    Uint8Array pixels(4 * 4 * 4);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) setTexel(pixels, x, y, magenta);
    auto destination = nativeDataTextureConstructor().construct({NativeArray_detail::wrap(pixels), 4, 4});
    destination.set("needsUpdate", true);
    call(fixture.facade, "initTexture", {destination});
    fixture.draw(scene(quadrants));
    fixture.noError("Preparing the default framebuffer and RGBA8 texture");
    call(fixture.facade, "copyFramebufferToTexture", {destination, point(30, 30)});
    require(call(fixture.gl, "getError").strictEquals(fixture.gl.get("INVALID_OPERATION")),
        "An RGB default framebuffer cannot be copied into RGBA8");
    fixture.sample(destination);
    expectTexel(fixture.renderer.readPixels(), 4, 2, 0, magenta);
    fixture.noError("Sampling the texture after rejecting the framebuffer copy");
    fixture.checkValidation();
}

void copyUnuploadedDataTexture(bool validation) {
    Fixture fixture(validation);
    Uint8Array destinationBytes(4 * 4 * 4);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) setTexel(destinationBytes, x, y, magenta);
    auto destination = nativeDataTextureConstructor().construct({NativeArray_detail::wrap(destinationBytes), 4, 4});
    destination.set("needsUpdate", true);
    fixture.sample(destination);

    Uint8Array sourceBytes(4 * 4 * 4);
    setTexel(sourceBytes, 1, 1, red);
    setTexel(sourceBytes, 2, 1, green);
    setTexel(sourceBytes, 1, 2, blue);
    setTexel(sourceBytes, 2, 2, yellow);
    const auto source = nativeDataTextureConstructor().construct({NativeArray_detail::wrap(sourceBytes), 4, 4});

    const auto state = fixture.facade.get("state");
    constexpr std::array<std::pair<unsigned, int>, 5> unpack{{
        {0x0cf2, 5}, {0x806e, 6}, {0x0cf4, 1}, {0x0cf3, 2}, {0x806d, 1}
    }};
    for (const auto& [parameter, value] : unpack) call(state, "pixelStorei", {parameter, value});
    call(fixture.facade, "copyTextureToTexture", {source, destination, region(1, 1, 2, 2), point(0, 1)});
    fixture.noError("Copying CPU DataTexture pixels");
    for (const auto& [parameter, value] : unpack) {
        require(call(fixture.gl, "getParameter", {parameter}).strictEquals(value),
            "The DataTexture copy restores the caller's unpack state");
        call(state, "pixelStorei", {parameter, 0});
    }
    const auto cpuPixels = destination.get("image").get("data");
    require(cpuPixels.get(JSValue(18)).strictEquals(255), "A GPU texture copy leaves the destination CPU blue byte intact");
    fixture.sample(destination);
    expectRegion(fixture, 4, 0, 1);
    fixture.checkValidation();
}

Uint8Array volumeBytes(int size, int depth, std::initializer_list<Pixel> colors, int channels = 4) {
    require(colors.size() == 1 || colors.size() == std::size_t(depth), "Volume palette covers every slice");
    const auto sliceBytes = std::size_t(size * size * channels);
    Uint8Array data(sliceBytes * std::size_t(depth));
    for (int z = 0; z < depth; ++z) {
        const auto& color = colors.begin()[colors.size() == 1 ? 0 : z];
        for (std::size_t i = 0; i < sliceBytes; ++i)
            data[std::size_t(z) * sliceBytes + i] = std::uint8_t(color[i % std::size_t(channels)]);
    }
    return data;
}

constexpr int volumeSize = 8;
constexpr int volumeMip = 1;
constexpr int volumeMipSize = volumeSize >> volumeMip;

JSValue initializedVolume(const Fixture& fixture, const Pixel& base,
                          std::initializer_list<Pixel> mipSlices) {
    auto volume = nativeData3DTextureConstructor().construct({
        NativeArray_detail::wrap(volumeBytes(volumeSize, volumeSize, {base})), volumeSize, volumeSize, volumeSize
    });
    volume.set("minFilter", NearestMipmapNearestFilter);
    volume.set("generateMipmaps", true);
    volume.set("mipmapsAutoUpdate", false);
    volume.set("needsUpdate", true);
    call(fixture.facade, "initTexture", {volume});

    const auto state = fixture.facade.get("state");
    const auto handle = call(fixture.facade.get("properties"), "get", {volume}).get("__webglTexture");
    require(handle.isObject(), "The classic renderer initialized the volume");
    call(state, "bindTexture", {texture3D, handle, fixture.gl.get("TEXTURE0")});
    call(fixture.gl, "texSubImage3D", {texture3D, volumeMip, 0, 0, 0, volumeMipSize, volumeMipSize, volumeMipSize,
        fixture.gl.get("RGBA"), fixture.gl.get("UNSIGNED_BYTE"),
        NativeArray_detail::wrap(volumeBytes(volumeMipSize, volumeMipSize, mipSlices))});
    call(state, "unbindTexture");
    fixture.noError("Seeding the volume mip with distinct slices");
    return volume;
}

std::vector<std::uint8_t> sampleTextureLayer(Fixture& fixture, const JSValue& texture, int level, int layer) {
    const std::string sampler = texture.get("isDataArrayTexture").toBoolean() ? "sampler2DArray" : "sampler3D";
    const std::string fragment = R"(
        precision highp float;
        precision highp int;
        uniform highp )" + sampler + R"( image;
        uniform int mip;
        uniform int slice;
        in vec2 vUv;
        out vec4 color;
        void main() {
            ivec2 cell = ivec2(vUv * vec2(textureSize(image, mip).xy));
            color = texelFetch(image, ivec3(cell, slice), mip);
        }
    )";
    fixture.bind();
    fixture.draw(scene(fragment.c_str(), fields({
        {"image", fields({{"value", texture}})}, {"mip", fields({{"value", level}})}, {"slice", fields({{"value", layer}})}
    })));
    fixture.noError("Sampling a specific texture mip and layer");
    return fixture.renderer.readPixels();
}

void copySubImageFormats(bool validation, bool volume) {
    Fixture fixture(validation);
    constexpr int size = 4;
    constexpr int depth = 2;
    constexpr int slice = 1;
    const auto pattern = scene(
        "precision highp float;out vec4 color;void main(){color=vec4(.25,.75,.5,.5);}");
    const auto rgbaSource = target(size);
    const auto rgSource = target(size, RGFormat);
    const auto drawSource = [&](const JSValue& source) {
        fixture.bind(source);
        fixture.draw(pattern);
        fixture.noError("Rendering the CopyTexSubImage source");
        const auto framebuffer = call(fixture.gl, "getParameter", {drawBinding});
        require(framebuffer.isObject(), "The copy source has an offscreen framebuffer");
        fixture.bind();
        return framebuffer;
    };
    const auto rgbaFramebuffer = drawSource(rgbaSource);
    const auto rgFramebuffer = drawSource(rgSource);
    const auto state = fixture.facade.get("state");
    const auto textureTarget = fixture.gl.get(volume ? "TEXTURE_3D" : "TEXTURE_2D");
    const std::string method = volume ? "copyTexSubImage3D" : "copyTexSubImage2D";
    struct Case {
        JSValue source;
        int format;
        const char* internalFormat;
        bool valid;
        Pixel before;
        Pixel after;
    };
    const std::array cases{
        Case{rgbaFramebuffer, RGFormat, "RG8", true, red, {64, 191, 0, 255}},
        Case{rgFramebuffer, RGBAFormat, "RGBA8", false, magenta, magenta},
        Case{rgbaFramebuffer, RGBAFormat, "SRGB8_ALPHA8", false, magenta, magenta},
    };
    for (const auto& test : cases) {
        const int channels = test.format == RGFormat ? 2 : 4;
        Uint8Array pixels(size * size * channels * (volume ? depth : 1));
        for (std::size_t i = 0; i < pixels.size(); ++i)
            pixels[i] = std::uint8_t(test.before[i % channels]);
        const auto bytes = NativeArray_detail::wrap(pixels);
        auto destination = volume
            ? nativeData3DTextureConstructor().construct({bytes, size, size, depth})
            : nativeDataTextureConstructor().construct({bytes, size, size});
        destination.set("format", test.format);
        destination.set("internalFormat", test.internalFormat);
        destination.set("needsUpdate", true);
        call(fixture.facade, "initTexture", {destination});
        const auto handle = call(fixture.facade.get("properties"), "get", {destination}).get("__webglTexture");
        require(handle.isObject(), "The copy destination has allocated texture storage");

        call(state, "bindFramebuffer", {readFramebuffer, test.source});
        require(call(fixture.gl, "checkFramebufferStatus", {readFramebuffer})
            .strictEquals(fixture.gl.get("FRAMEBUFFER_COMPLETE")), "The read framebuffer is complete");
        call(state, "bindTexture", {textureTarget, handle, fixture.gl.get("TEXTURE0")});
        fixture.noError("Preparing framebuffer copy");
        if (volume) {
            call(fixture.gl, method.c_str(), {textureTarget, 0, 1, 1, slice, 0, 0, 2, 2});
        } else {
            call(fixture.gl, method.c_str(), {textureTarget, 0, 1, 1, 0, 0, 2, 2});
        }
        const auto error = call(fixture.gl, "getError");
        const auto expectedError = test.valid ? JSValue(0) : fixture.gl.get("INVALID_OPERATION");
        require(error.strictEquals(expectedError),
            method + " into " + test.internalFormat + " expected GL error " + expectedError.toString() +
            ", got " + error.toString());
        call(state, "unbindTexture");
        call(state, "bindFramebuffer", {readFramebuffer, nullptr});

        std::vector<std::uint8_t> image;
        if (volume) {
            image = sampleTextureLayer(fixture, destination, 0, slice);
            expectTexel(sampleTextureLayer(fixture, destination, 0, 0), size, 1, 1, test.before);
        } else {
            fixture.sample(destination);
            image = fixture.renderer.readPixels();
        }
        expectTexel(image, size, 1, 1, test.after);
        expectTexel(image, size, 2, 2, test.after);
        expectTexel(image, size, 0, 0, test.before);
        fixture.noError("Sampling the copy destination");
    }
    fixture.checkValidation();
}

void blitBetweenVolumeAndArray(bool validation) {
    Fixture fixture(validation, true);
    constexpr int mip = 1;
    constexpr int size = volumeMipSize;
    constexpr int layers = 3;
    constexpr int volumeSourceSlice = 1;
    constexpr int volumeDestinationSlice = 2;
    constexpr int arraySourceLayer = 2;
    constexpr int arrayDestinationLayer = 1;
    constexpr Pixel fromVolume{61, 117, 0, 255};
    constexpr Pixel fromArray{197, 72, 239, 41};
    constexpr Pixel fromArrayRG{197, 72, 0, 255};
    constexpr Pixel volumeBase{29, 33, 0, 255};

    auto voxelBytes = volumeBytes(size, layers, {yellow, fromVolume, green}, 2);
    voxelBytes[(volumeSourceSlice * size * size + 1) * 2] = 0;
    voxelBytes[(volumeSourceSlice * size * size + 1) * 2 + 1] = 255;
    auto layerBytes = volumeBytes(size, layers, {blue, magenta, fromArray});
    const auto arrayRedOffset = (arraySourceLayer * size * size + 1) * 4;
    for (std::size_t channel = 0; channel < red.size(); ++channel)
        layerBytes[arrayRedOffset + channel] = std::uint8_t(red[channel]);

    auto volume = nativeData3DTextureConstructor().construct({
        NativeArray_detail::wrap(volumeBytes(volumeSize, volumeSize, {volumeBase}, 2)),
        volumeSize, volumeSize, volumeSize
    });
    volume.set("format", RGFormat);
    auto array = nativeDataArrayTextureConstructor().construct({
        NativeArray_detail::wrap(volumeBytes(volumeSize, layers, {yellow})), volumeSize, volumeSize, layers
    });
    const auto state = fixture.facade.get("state");
    const auto texture2DArray = fixture.gl.get("TEXTURE_2D_ARRAY");
    const auto initTexture = [&](JSValue texture, const JSValue& target, const JSValue& format,
                                 int depth, const Uint8Array& bytes) {
        texture.set("minFilter", NearestMipmapNearestFilter);
        texture.set("generateMipmaps", true);
        texture.set("mipmapsAutoUpdate", false);
        texture.set("needsUpdate", true);
        call(fixture.facade, "initTexture", {texture});
        const auto handle = call(fixture.facade.get("properties"), "get", {texture}).get("__webglTexture");
        require(handle.isObject(), "The texture has allocated storage");
        call(state, "bindTexture", {target, handle, fixture.gl.get("TEXTURE0")});
        call(fixture.gl, "texSubImage3D", {target, mip, 0, 0, 0, size, size, depth, format,
            fixture.gl.get("UNSIGNED_BYTE"), NativeArray_detail::wrap(bytes)});
        call(state, "unbindTexture");
        fixture.noError("Initializing a layered copy texture mip");
        return handle;
    };
    const auto volumeHandle = initTexture(volume, texture3D, fixture.gl.get("RG"), layers, voxelBytes);
    const auto arrayHandle = initTexture(array, texture2DArray, fixture.gl.get("RGBA"), layers, layerBytes);

    const auto read = call(fixture.gl, "createFramebuffer");
    const auto draw = call(fixture.gl, "createFramebuffer");
    call(state, "bindFramebuffer", {readFramebuffer, read});
    call(state, "bindFramebuffer", {drawFramebuffer, draw});
    const auto attach = [&](unsigned target, const JSValue& handle, int layer) {
        call(fixture.gl, "framebufferTextureLayer", {target, colorAttachment0, handle, mip, layer});
        require(call(fixture.gl, "checkFramebufferStatus", {target})
            .strictEquals(fixture.gl.get("FRAMEBUFFER_COMPLETE")), "The layered framebuffer is complete");
        fixture.noError("Attaching a texture layer for a framebuffer transfer");
    };
    const Args scaleBlit{0, 0, 2, 1, 0, 1, 4, 3, fixture.gl.get("COLOR_BUFFER_BIT"), fixture.gl.get("NEAREST")};
    attach(readFramebuffer, volumeHandle, volumeSourceSlice);
    attach(drawFramebuffer, arrayHandle, arrayDestinationLayer);
    call(fixture.gl, "blitFramebuffer", {0, 0, 2, 1, 4, 1, 0, 3,
        fixture.gl.get("COLOR_BUFFER_BIT"), fixture.gl.get("NEAREST")});
    fixture.noError("Scaling and flipping an RG8 3D slice into an RGBA8 array layer");

    attach(readFramebuffer, arrayHandle, arraySourceLayer);
    attach(drawFramebuffer, volumeHandle, volumeDestinationSlice);
    call(fixture.gl, "blitFramebuffer", scaleBlit);
    fixture.noError("Scaling an RGBA8 array layer into an RG8 3D slice");

    call(state, "bindFramebuffer", {drawFramebuffer, nullptr});
    call(state, "bindTexture", {texture3D, volumeHandle, fixture.gl.get("TEXTURE0")});
    call(fixture.gl, "copyTexSubImage3D", {texture3D, mip, 1, 3, volumeSourceSlice, 0, 0, 2, 1});
    fixture.noError("Copying from an RGBA8 array layer into an RG8 3D slice");
    call(state, "unbindTexture");
    call(state, "bindFramebuffer", {readFramebuffer, nullptr});
    call(fixture.gl, "deleteFramebuffer", {read});
    call(fixture.gl, "deleteFramebuffer", {draw});

    const auto expectScaled = [&](const std::vector<std::uint8_t>& image,
                                  const Pixel& left, const Pixel& right, const Pixel& untouched) {
        expectTexel(image, size, 0, 1, left);
        expectTexel(image, size, 1, 2, left);
        expectTexel(image, size, 2, 1, right);
        expectTexel(image, size, 3, 2, right);
        expectTexel(image, size, 1, 0, untouched);
        expectTexel(image, size, 2, 3, untouched);
    };
    expectScaled(sampleTextureLayer(fixture, array, mip, arrayDestinationLayer), green, fromVolume, magenta);
    expectScaled(sampleTextureLayer(fixture, volume, mip, volumeDestinationSlice), fromArrayRG, red, green);

    const auto copied = sampleTextureLayer(fixture, volume, mip, volumeSourceSlice);
    expectTexel(copied, size, 1, 3, fromArrayRG);
    expectTexel(copied, size, 2, 3, red);
    expectTexel(copied, size, 0, 3, fromVolume);
    expectTexel(copied, size, 1, 0, green);
    expectTexel(sampleTextureLayer(fixture, volume, mip, 0), size, 1, 3, yellow);
    expectTexel(sampleTextureLayer(fixture, volume, 0, volumeSourceSlice), volumeSize, 1, 3, volumeBase);
    expectTexel(sampleTextureLayer(fixture, array, mip, 0), size, 1, 1, blue);
    expectTexel(sampleTextureLayer(fixture, array, mip, arraySourceLayer), size, 0, 0, fromArray);
    expectTexel(sampleTextureLayer(fixture, array, 0, arrayDestinationLayer), volumeSize, 1, 1, yellow);
    fixture.checkValidation();
}

void blitWithinVolumeMip(bool validation) {
    Fixture fixture(validation);
    const auto volume = initializedVolume(fixture, green, {green, blue, magenta, yellow});
    const auto state = fixture.facade.get("state");
    const auto handle = call(fixture.facade.get("properties"), "get", {volume}).get("__webglTexture");
    const auto read = call(fixture.gl, "createFramebuffer");
    const auto draw = call(fixture.gl, "createFramebuffer");
    call(state, "bindFramebuffer", {readFramebuffer, read});
    call(state, "bindFramebuffer", {drawFramebuffer, draw});
    call(fixture.gl, "framebufferTextureLayer", {readFramebuffer, colorAttachment0, handle, volumeMip, 1});
    call(fixture.gl, "framebufferTextureLayer", {drawFramebuffer, colorAttachment0, handle, volumeMip, 2});
    const Args blit{0, 0, 2, 2, 1, 1, 3, 3, fixture.gl.get("COLOR_BUFFER_BIT"), fixture.gl.get("NEAREST")};
    call(fixture.gl, "blitFramebuffer", blit);
    fixture.noError("Blitting from slice 1 to slice 2 of the same volume mip");

    call(fixture.gl, "framebufferTextureLayer", {drawFramebuffer, colorAttachment0, handle, volumeMip, 1});
    call(fixture.gl, "blitFramebuffer", blit);
    require(call(fixture.gl, "getError").strictEquals(fixture.gl.get("INVALID_OPERATION")),
        "The same 3D mip and slice cannot be both the blit source and destination");
    call(state, "bindFramebuffer", {readFramebuffer, nullptr});
    call(state, "bindFramebuffer", {drawFramebuffer, nullptr});
    call(fixture.gl, "deleteFramebuffer", {read});
    call(fixture.gl, "deleteFramebuffer", {draw});

    const auto copied = sampleTextureLayer(fixture, volume, volumeMip, 2);
    expectTexel(copied, volumeMipSize, 1, 1, blue);
    expectTexel(copied, volumeMipSize, 2, 2, blue);
    expectTexel(copied, volumeMipSize, 0, 0, magenta);
    expectTexel(copied, volumeMipSize, 3, 3, magenta);
    expectTexel(sampleTextureLayer(fixture, volume, volumeMip, 1), volumeMipSize, 1, 1, blue);
    expectTexel(sampleTextureLayer(fixture, volume, volumeMip, 3), volumeMipSize, 1, 1, yellow);
    fixture.checkValidation();
}

void drawToVolumeMip(bool validation) {
    Fixture fixture(validation);
    constexpr int slice = 2;
    auto volumeTarget = nativeWebGL3DRenderTargetConstructor().construct({volumeSize, volumeSize, volumeSize,
        fields({{"depthBuffer", false}, {"magFilter", NearestFilter}, {"minFilter", NearestMipmapNearestFilter}})});
    const auto texture = volumeTarget.get("texture");
    call(fixture.facade, "setRenderTarget", {volumeTarget, slice, 0});

    const auto state = fixture.facade.get("state");
    const auto handle = call(fixture.facade.get("properties"), "get", {texture}).get("__webglTexture");
    require(handle.isObject(), "The renderer allocates 3D storage for the render target");
    call(state, "bindTexture", {texture3D, handle, fixture.gl.get("TEXTURE0")});
    call(fixture.gl, "texStorage3D", {texture3D, 2, fixture.gl.get("RGBA8"), volumeSize, volumeSize, volumeSize});
    const auto seedMip = [&](int level, int size, std::initializer_list<Pixel> colors) {
        call(fixture.gl, "texSubImage3D", {texture3D, level, 0, 0, 0, size, size, size,
            fixture.gl.get("RGBA"), fixture.gl.get("UNSIGNED_BYTE"), NativeArray_detail::wrap(volumeBytes(size, size, colors))});
    };
    seedMip(0, volumeSize, {blue});
    seedMip(volumeMip, volumeMipSize, {green, blue, magenta, yellow});
    call(state, "unbindTexture");
    fixture.noError("Seeding the volume render target mip levels");

    call(volumeTarget.get("viewport"), "set", {0, 0, volumeMipSize, volumeMipSize});
    call(volumeTarget.get("scissor"), "set", {0, 0, 2, volumeMipSize});
    volumeTarget.set("scissorTest", true);
    call(fixture.facade, "setRenderTarget", {volumeTarget, slice, volumeMip});
    require(call(fixture.gl, "checkFramebufferStatus", {drawFramebuffer}).strictEquals(fixture.gl.get("FRAMEBUFFER_COMPLETE")),
        "The selected 3D framebuffer mip is complete");
    require(call(fixture.gl, "getFramebufferAttachmentParameter", {drawFramebuffer, colorAttachment0,
        fixture.gl.get("FRAMEBUFFER_ATTACHMENT_TEXTURE_LAYER")}).strictEquals(slice), "The renderer attaches the requested 3D slice");
    fixture.facade.set("autoClear", false);
    call(fixture.facade, "setClearColor", {0x00ff00, 1});
    call(fixture.facade, "clear", {true, false, false});
    call(fixture.gl, "scissor", {0, 0, 2, 2});
    fixture.draw(scene(quadrants));
    fixture.noError("Clearing and drawing to the selected 3D slice at mip 1");

    const auto expectRead = [&](int x, int y, const Pixel& expected) {
        const auto read = NativeArray_detail::wrap(Uint8Array(4));
        call(fixture.gl, "readPixels", {x, y, 1, 1, fixture.gl.get("RGBA"), fixture.gl.get("UNSIGNED_BYTE"), read});
        fixture.noError("Reading back the selected 3D framebuffer slice");
        for (std::size_t channel = 0; channel < expected.size(); ++channel) {
            const auto actual = read.get(JSValue(channel));
            require(actual.strictEquals(expected[channel]),
                "Slice pixel (" + std::to_string(x) + ", " + std::to_string(y) + ") channel " + std::to_string(channel) +
                " expected " + std::to_string(expected[channel]) + ", got " + actual.toString());
        }
    };
    expectRead(0, 0, red);
    expectRead(0, 3, green);
    expectRead(3, 0, magenta);
    fixture.checkValidation();

    fixture.facade.set("autoClear", true);
    const auto expectSlice = [&](int level, int layer, const Pixel& expected) {
        try {
            expectTexel(sampleTextureLayer(fixture, texture, level, layer), volumeSize >> level, 0, 0, expected);
        } catch (const std::exception& error) {
            throw std::runtime_error("Volume mip " + std::to_string(level) + " slice " + std::to_string(layer) + " " + error.what());
        }
    };
    const auto drawn = sampleTextureLayer(fixture, texture, volumeMip, slice);
    expectTexel(drawn, volumeMipSize, 0, 0, red);
    expectTexel(drawn, volumeMipSize, 0, 3, green);
    expectTexel(drawn, volumeMipSize, 3, 0, magenta);
    expectSlice(volumeMip, slice - 1, blue);
    expectSlice(volumeMip, slice + 1, yellow);
    expectSlice(0, slice, blue);

    const auto mrt = call(fixture.gl, "createFramebuffer");
    call(state, "bindFramebuffer", {drawFramebuffer, mrt});
    call(fixture.gl, "framebufferTextureLayer", {drawFramebuffer, colorAttachment0, handle, volumeMip, slice});
    call(fixture.gl, "framebufferTextureLayer", {drawFramebuffer, colorAttachment0 + 1, handle, volumeMip, slice + 1});
    auto outputs = JSValue::array(2);
    outputs.set(JSValue(0), colorAttachment0);
    outputs.set(JSValue(1), colorAttachment0 + 1);
    call(fixture.gl, "drawBuffers", {outputs});
    require(call(fixture.gl, "checkFramebufferStatus", {drawFramebuffer}).strictEquals(fixture.gl.get("FRAMEBUFFER_COMPLETE")),
        "Two distinct slices of the same mip are complete MRT attachments");
    call(state, "viewport", {volumeTarget.get("viewport")});
    fixture.facade.set("autoClear", false);
    fixture.draw(scene(R"(
        precision highp float;
        layout(location = 0) out vec4 first;
        layout(location = 1) out vec4 second;
        void main() {
            first = vec4(0., 1., 1., 1.);
            second = vec4(1., 0., 0., 1.);
        }
    )"));
    fixture.noError("Drawing distinct outputs into two slices of one volume mip");
    call(state, "bindFramebuffer", {drawFramebuffer, nullptr});
    call(fixture.gl, "deleteFramebuffer", {mrt});
    fixture.facade.set("autoClear", true);
    expectSlice(volumeMip, slice, {0, 255, 255, 255});
    expectSlice(volumeMip, slice + 1, red);
    expectSlice(volumeMip, slice - 1, blue);
    fixture.checkValidation();
}

void copyVolumeMipWithRenderer(bool validation) {
    Fixture fixture(validation);
    const auto source = initializedVolume(fixture, yellow, {yellow, red, green, blue});
    const auto destination = initializedVolume(fixture, blue, {magenta});
    const auto version = destination.get("version");
    const auto sourceBox = nativeBox3Constructor().construct({point3(0, 0, 1), point3(2, 2, 3)});
    call(fixture.facade, "copyTextureToTexture", {source, destination, sourceBox, point3(0, 0, 2), volumeMip, volumeMip});
    fixture.noError("Copying two slices through the classic renderer blit at mip 1");
    require(destination.get("version").sameValue(version), "The volume copy preserves destination texture version");
    require(call(fixture.gl, "getParameter", {readBinding}).isNull() &&
        call(fixture.gl, "getParameter", {drawBinding}).isNull(), "The classic volume copy releases both framebuffer bindings");

    const auto first = sampleTextureLayer(fixture, destination, volumeMip, 2);
    expectTexel(first, volumeMipSize, 0, 0, red);
    expectTexel(first, volumeMipSize, 1, 1, red);
    expectTexel(first, volumeMipSize, 2, 0, magenta);
    const auto second = sampleTextureLayer(fixture, destination, volumeMip, 3);
    expectTexel(second, volumeMipSize, 0, 0, green);
    expectTexel(second, volumeMipSize, 1, 1, green);
    expectTexel(second, volumeMipSize, 0, 2, magenta);
    expectTexel(sampleTextureLayer(fixture, destination, volumeMip, 1), volumeMipSize, 0, 0, magenta);
    expectTexel(sampleTextureLayer(fixture, destination, 0, 2), volumeSize, 0, 0, blue);
    fixture.checkValidation();
}
}

int main(int argc, char** argv) {
    try {
        bool validation = false;
        std::string only;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg == "--validation") validation = true;
            else if (arg.starts_with("--only=")) only = arg.substr(7);
            else throw std::runtime_error("Unknown option " + arg);
        }
        require(only.empty() || only == "framebuffer" || only == "rendered" || only == "data" || only == "depth" ||
            only == "volume-self-blit" || only == "volume-mip" || only == "formats-2d" || only == "formats-3d" ||
            only == "volume-array" || only == "volume-draw",
            "--only expects framebuffer, rendered, data, depth, volume-self-blit, volume-mip, formats-2d, formats-3d, volume-array or volume-draw");
        if (only.empty() || only == "framebuffer") {
            copyFramebuffer(validation);
            rejectFramebufferCopyWithoutAlpha(validation);
        }
        if (only.empty() || only == "rendered") copyRenderedTexture(validation);
        if (only.empty() || only == "data") copyUnuploadedDataTexture(validation);
        if (only.empty() || only == "depth") copyDepthTexture(validation);
        if (only.empty() || only == "volume-self-blit") blitWithinVolumeMip(validation);
        if (only.empty() || only == "volume-mip") copyVolumeMipWithRenderer(validation);
        if (only.empty() || only == "formats-2d") copySubImageFormats(validation, false);
        if (only.empty() || only == "formats-3d") copySubImageFormats(validation, true);
        if (only.empty() || only == "volume-array") blitBetweenVolumeAndArray(validation);
        if (only.empty() || only == "volume-draw") drawToVolumeMip(validation);
        std::cout << "Managed Vulkan texture copies passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Managed Vulkan texture copies failed: " << error.what() << '\n';
        return 1;
    }
}
