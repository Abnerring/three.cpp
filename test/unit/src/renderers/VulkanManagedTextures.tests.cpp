#include "renderers/VulkanRenderer.h"
#include "textures/DataTexture.h"
#include "textures/Texture.h"
#include "scenes/Scene.h"
#include "cameras/OrthographicCamera.h"
#include "materials/MeshBasicMaterial.h"
#include "materials/RawShaderMaterial.h"
#include "objects/Mesh.h"
#include "geometries/PlaneGeometry.h"
#include "loaders/DataTextureLoader.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/ImageLoader.h"
#include "loaders/MaterialLoader.h"
#include "core/NativeArray.h"
#include "core/JSJobs.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using Args=std::vector<JSValue>;
int assertions=0;
void require(bool value,const char* text){++assertions;if(!value)throw std::runtime_error(text);}
JSValue call(JSValue self,const char* name,const Args& args={}){return self.get(name).call(self,args);}
JSValue bytes(std::initializer_list<std::uint8_t> values){return NativeArray_detail::wrap(Uint8Array(values));}
JSValue texture(JSValue data,int width=1,int height=1,int format=RGBAFormat,int type=UnsignedByteType){
    auto t=nativeDataTextureConstructor().construct({data,width,height,format,type});t.set("needsUpdate",true);return t;
}
JSValue paint(JSValue map={}){auto p=JSValue::object();p.set("color",0xffffff);if(!map.isUndefined())p.set("map",map);return nativeMeshBasicMaterialConstructor().construct({p});}
JSValue camera(){auto c=nativeOrthographicCameraConstructor().construct({-1,1,1,-1,.1,10});c.get("position").set("z",3);return c;}
struct World {
    JSValue scene=nativeSceneConstructor().construct(),view=camera(),geometry=nativePlaneGeometryConstructor().construct({1.8,1.8}),material,mesh;
    explicit World(JSValue map):material(paint(map)),mesh(nativeMeshConstructor().construct({geometry,material})){call(scene,"add",{mesh});}
};
std::array<int,4> pixel(const VulkanRenderer& r,unsigned x=32,unsigned y=32){const auto data=r.readPixels();require(data.size()==r.getWidth()*r.getHeight()*4,"complete raw texture GPU readback");const auto i=(y*r.getWidth()+x)*4;return {data.at(i),data.at(i+1),data.at(i+2),data.at(i+3)};}
void expect(const VulkanRenderer& r,std::array<int,3> wanted,const char* text,unsigned x=32,unsigned y=32){
    const auto actual=pixel(r,x,y);if(std::abs(actual[0]-wanted[0])>2||std::abs(actual[1]-wanted[1])>2||std::abs(actual[2]-wanted[2])>2){std::cerr<<text<<": "<<actual[0]<<','<<actual[1]<<','<<actual[2]<<'\n';require(false,text);}require(true,text);
}
void linear(VulkanRenderer& r){r.srgbOutput=false;r.object().set("outputColorSpace",LinearSRGBColorSpace);}
void validation(const VulkanRenderer& r){const auto errors=r.getValidationMessages();for(const auto& error:errors)std::cerr<<error<<'\n';require(errors.empty(),"raw texture GPU operations emit no collected validation errors");}
void versionAndDisposal(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);auto t=nativeDataTextureConstructor().construct({bytes({255,0,0,255}),1,1});World w(t);auto state=JSValue::object();state.set("count",0);
    t.set("onUpdate",JSValue::function(+[](const JSValue& self,const Args& a,const Args& c)->JSValue{auto s=c[0];s.set("count",s.get("count").toNumber()+1);s.set("identity",self.sameValue(c[1])&&a.at(0).sameValue(c[1]));return {};},{state,t}));
    r.render(w.scene,w.view);expect(r,{0,0,0},"unuploaded source texture samples the actual WebGLState startup empty texture");require(state.get("count").strictEquals(0),"version zero does not upload or invoke onUpdate");
    require(r.getInfo().textureImages>=4,"WebGLState startup allocates real 2D cube 3D and array images");t.set("needsUpdate",true);
    r.render(w.scene,w.view);expect(r,{255,0,0},"canonical DataTexture and Source upload into a real sampled VkImage");
    require(state.get("count").strictEquals(1)&&state.get("identity").toBoolean(),"source onUpdate preserves receiver and argument identity");
    require(!t.isHostObject("three.Texture"),"raw texture remains a canonical source object");
    auto data=t.get("image").get("data");data.set("0",0);data.set("2",255);r.render(w.scene,w.view);expect(r,{255,0,0},"unversioned CPU pixel edits preserve existing GPU image");
    t.set("needsUpdate",true);r.render(w.scene,w.view);expect(r,{0,0,255},"needsUpdate uploads actual current native pixel bytes");require(state.get("count").strictEquals(2),"source issues one callback for each committed version");
    const auto live=r.getInfo().textureImages;call(t,"dispose");require(r.getInfo().textureImages<live,"raw disposal releases unreferenced actual VkImage storage");
    r.render(w.scene,w.view);expect(r,{0,0,255},"disposed raw texture uploads again through its source resource cache");require(state.get("count").strictEquals(3),"resource reallocation triggers the source upload callback");
    validation(r);
}
void partialRowsAndFlip(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);auto t=texture(bytes({255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255}),2,2);World w(t);
    r.render(w.scene,w.view);expect(r,{0,0,255},"source row one maps to the top left UV quadrant",16,16);expect(r,{255,255,255},"top right texture quadrant",48,16);
    expect(r,{255,0,0},"source row zero maps to the bottom left UV quadrant",16,48);expect(r,{0,255,0},"bottom right texture quadrant",48,48);
    auto data=t.get("image").get("data");data.set("1",255);call(t,"addUpdateRange",{0,4});const auto ranges=t.get("updateRanges");t.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{255,255,0},"first partial source range updates the actual lower left texel",16,48);expect(r,{0,0,255},"partial upload preserves untouched VkImage rows",16,16);
    require(t.get("updateRanges").sameValue(ranges)&&ranges.get("length").strictEquals(0),"source clears the original updateRanges object");
    data.set("4",255);data.set("5",0);data.set("6",255);call(t,"addUpdateRange",{4,4});t.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{255,0,255},"partial upload preserves the nonzero VkBufferImageCopy x offset",48,48);expect(r,{255,255,0},"second partial upload preserves the adjacent texel",16,48);
    t.set("flipY",true);t.set("needsUpdate",true);r.render(w.scene,w.view);expect(r,{255,255,0},"raw UNPACK_FLIP_Y_WEBGL reverses complete source rows",16,16);expect(r,{0,0,255},"flipped upload preserves the other row",16,48);
    validation(r);
}
void formatsAndUnpack(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);
    auto red=texture(bytes({32,128,255,99,255,128,32}),3,2,RedFormat);red.set("unpackAlignment",4);World w(red);r.render(w.scene,w.view);
    expect(r,{255,0,0},"R8 upload honors the alignment padding before source row one",16,16);expect(r,{32,0,0},"R8 sampling supplies zero green and blue components",16,48);
    auto floating=texture(NativeArray_detail::wrap(Float32Array{0.25f,0.5f,1.f,1.f}),1,1,RGBAFormat,FloatType);w.material.set("map",floating);w.material.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{64,128,255},"raw RGBA32F bytes retain their floating point sampled values");
    auto half=texture(NativeArray_detail::wrap(Uint16Array{0x3400,0x3800,0x3c00,0x3c00}),1,1,RGBAFormat,HalfFloatType);w.material.set("map",half);w.material.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{64,128,255},"raw RGBA16F upload preserves binary16 components");
    auto srgb=texture(bytes({128,128,128,255}));srgb.set("colorSpace",SRGBColorSpace);w.material.set("map",srgb);w.material.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{55,55,55},"SRGB8_ALPHA8 decoding happens in the Vulkan sampled image format");validation(r);
}
void alphaAndPremultiply(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);auto white=texture(bytes({255,255,255,255})),alpha=texture(bytes({255,128,255,255}));World w(white);
    w.material.set("alphaMap",alpha);w.material.set("transparent",true);r.render(w.scene,w.view);expect(r,{128,128,128},"source alphaMap samples its green component and blends on the GPU");
    w.material.set("alphaTest",.6);r.render(w.scene,w.view);expect(r,{0,0,0},"source alphaTest discards below the sampled alphaMap threshold");
    w.material.set("alphaTest",.2);r.render(w.scene,w.view);expect(r,{128,128,128},"alphaTest uniform updates retain the actual sampled texture");
    auto premult=texture(bytes({255,0,0,128}));premult.set("premultiplyAlpha",true);w.material.set("map",premult);w.material.set("alphaMap",nullptr);w.material.set("alphaTest",0);w.material.set("transparent",false);w.material.set("needsUpdate",true);
    r.render(w.scene,w.view);expect(r,{128,0,0},"UNPACK_PREMULTIPLY_ALPHA_WEBGL transforms real uploaded bytes before opaque shading");validation(r);
}
void decodedImagePixelStore(bool enabled) {
    // Two RGBA rows: (201,101,51,128) and (42,162,242,64). The upload bytes
    // below were read from a WebGL2 framebuffer using the pinned loaders in Edge.
    constexpr auto png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAACCAYAAACZgbYn"
                         "AAAAEklEQVR4nGM4mWrcwKC16JMDABNaA+C0XAVBAAAAAElFTkSuQmCC";
    const auto image = ImageLoader().load(png);
    ImageBitmapLoader loader;
    const auto straightBitmap = loader.load(png);
    auto options = JSValue::object();
    options.set("imageOrientation", "flipY");
    options.set("premultiplyAlpha", "premultiply");
    loader.setOptions(options);
    const auto flippedPremultipliedBitmap = loader.load(png);

    using Rows = std::array<std::uint8_t, 8>;
    constexpr Rows straight{201,101,51,128, 42,162,242,64};
    constexpr Rows flipped{42,162,242,64, 201,101,51,128};
    constexpr Rows premultiplied{101,51,26,128, 11,41,61,64};
    constexpr Rows both{11,41,61,64, 101,51,26,128};
    VulkanRenderer renderer({8, 8, enabled});
    const auto gl = call(renderer.object(), "getContext");
    const auto framebuffer = call(gl, "createFramebuffer");
    call(gl, "bindFramebuffer", {0x8d40, framebuffer});
    const auto verify = [&](const JSValue& source, bool flip, bool premultiply, const Rows& expected) {
        call(gl, "pixelStorei", {0x9240, flip});
        call(gl, "pixelStorei", {0x9241, premultiply});
        for (const bool subImage : {false, true}) {
            const auto texture = call(gl, "createTexture");
            call(gl, "bindTexture", {0x0de1, texture});
            if (subImage) {
                call(gl, "texStorage2D", {0x0de1, 1, 0x8058, 1, 2});
                call(gl, "texSubImage2D", {0x0de1, 0, 0, 0, 0x1908, 0x1401, source});
            } else {
                call(gl, "texImage2D", {0x0de1, 0, 0x8058, 0x1908, 0x1401, source});
            }
            call(gl, "framebufferTexture2D", {0x8d40, 0x8ce0, 0x0de1, texture, 0});
            Uint8Array read(expected.size());
            call(gl, "readPixels", {0, 0, 1, 2, 0x1908, 0x1401, NativeArray_detail::wrap(read)});
            require(call(gl, "getError").strictEquals(0), "decoded image upload and readback succeed");
            require(std::equal(expected.begin(), expected.end(), read.begin()), "uploaded RGBA rows match WebGL2");
            call(gl, "deleteTexture", {texture});
        }
    };
    verify(image, true, false, flipped);
    verify(image, false, true, premultiplied);
    for (const bool flags : {true, false}) {
        verify(image, flags, flags, flags ? both : straight);
        verify(straightBitmap, flags, flags, straight);
        verify(flippedPremultipliedBitmap, flags, flags, both);
    }
    call(straightBitmap, "close");
    const auto retained = call(gl, "createTexture");
    call(gl, "bindTexture", {0x0de1, retained});
    call(gl, "texImage2D", {0x0de1, 0, 0x8058, 0x1908, 0x1401, straightBitmap});
    require(call(gl, "getError").strictEquals(0x0501), "texImage2D rejects a closed bitmap with INVALID_VALUE");
    call(gl, "texStorage2D", {0x0de1, 1, 0x8058, 1, 2});
    call(gl, "texSubImage2D", {0x0de1, 0, 0, 0, 0x1908, 0x1401, straightBitmap});
    require(call(gl, "getError").strictEquals(0x0501), "texSubImage2D rejects a closed bitmap with INVALID_VALUE");
    call(gl, "deleteTexture", {retained});
    call(gl, "deleteFramebuffer", {framebuffer});
    validation(renderer);
}
void generatedMipmaps(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);auto t=texture(bytes({255,0,0,255,0,0,255,255,0,0,255,255,255,0,0,255}),2,2);
    t.set("generateMipmaps",true);t.set("minFilter",LinearMipmapLinearFilter);t.set("wrapS",RepeatWrapping);t.set("wrapT",RepeatWrapping);call(t.get("repeat"),"set",{128,128});World w(t);
    r.render(w.scene,w.view);expect(r,{128,0,128},"actual Vulkan mip generation averages the source image under minification");
    auto data=t.get("image").get("data");for(int i=0;i<16;i+=4){data.set(JSValue(i),0);data.set(JSValue(i+1),255);data.set(JSValue(i+2),0);}t.set("needsUpdate",true);r.render(w.scene,w.view);
    expect(r,{0,255,0},"new source version regenerates lower mip levels from the new GPU base image");validation(r);
}
JSValue solidMip(int side, const std::array<std::uint8_t, 3>& color) {
    Uint8Array pixels(side * side * 4);
    for (std::size_t index = 0; index < pixels.size(); index += 4) {
        pixels[index] = color[0];
        pixels[index + 1] = color[1];
        pixels[index + 2] = color[2];
        pixels[index + 3] = 255;
    }
    auto mip = JSValue::object();
    mip.set("width", side);
    mip.set("height", side);
    mip.set("data", NativeArray_detail::wrap(pixels));
    return mip;
}
void loaderMipmaps(bool enabled) {
    VulkanRenderer renderer({64, 64, enabled});
    linear(renderer);

    auto mipmaps = JSValue::array();
    mipmaps.set("0", solidMip(4, {255, 0, 0}));
    mipmaps.set("1", solidMip(2, {0, 255, 0}));
    mipmaps.set("2", solidMip(1, {0, 0, 255}));
    // The input image differs from level zero, and mip generation would erase levels one and two.
    auto parsed = solidMip(4, {255, 255, 255});
    parsed.set("mipmaps", mipmaps);
    parsed.set("mipmapCount", 3);
    parsed.set("generateMipmaps", true);
    DataTextureLoader loader;
    auto facade = loader.object();
    facade.set("parse", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {parsed}));
    auto loaded = call(facade, "createDataTexture", {bytes({0}).get("buffer")});

    auto sampler = JSValue::object();
    sampler.set("value", loaded);
    auto uniforms = JSValue::object();
    uniforms.set("source", sampler);
    auto options = JSValue::object();
    options.set("uniforms", uniforms);
    options.set("glslVersion", "300 es");
    options.set("vertexShader", R"(
        precision highp float;
        in vec3 position;
        in vec2 uv;
        out vec2 vUv;
        void main() {
            vUv = uv;
            gl_Position = vec4(position, 1.0);
        }
    )");
    options.set("fragmentShader", R"(
        precision highp float;
        precision highp sampler2D;
        uniform sampler2D source;
        in vec2 vUv;
        out vec4 result;
        void main() {
            result = textureLod(source, vec2(0.5), floor(3.0 * vUv.x));
        }
    )");
    const auto material = nativeRawShaderMaterialConstructor().construct({options});
    const auto geometry = nativePlaneGeometryConstructor().construct({1.8, 1.8});
    const auto mesh = nativeMeshConstructor().construct({geometry, material});
    const auto scene = nativeSceneConstructor().construct(), view = camera();
    call(scene, "add", {mesh});

    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "DataTextureLoader uses manual mip zero instead of the input image", 16);
    expect(renderer, {0, 255, 0}, "DataTextureLoader uploads independent manual mip one", 32);
    expect(renderer, {0, 0, 255}, "DataTextureLoader uploads independent manual mip two", 48);
    require(loaded.get("generateMipmaps").strictEquals(false), "upload disables generation for a manual mip chain");

    auto secondMip = loaded.get("mipmaps").get("1").get("data");
    const auto pixelBytes = static_cast<std::uint32_t>(secondMip.get("length").toNumber());
    for (std::uint32_t index = 0; index < pixelBytes; index += 4) secondMip.set(JSValue(index), 255);
    renderer.render(scene, view);
    expect(renderer, {0, 255, 0}, "unversioned manual mip edits preserve the uploaded pixels", 32);
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {255, 255, 0}, "DataTextureLoader wrapper needsUpdate uploads the edited manual mip", 32);
    expect(renderer, {0, 0, 255}, "versioned upload preserves the untouched manual mip", 48);
    require(call(call(renderer.object(), "getContext"), "getError").strictEquals(0),
        "DataTextureLoader mip uploads finish without GL command errors");
    validation(renderer);
}
JSValue loadTestDataTexture(const JSValue& parsed) {
    DataTextureLoader loader;
    auto facade = loader.object();
    facade.set("parse", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures.at(0); }, {parsed}));
    return loader.createDataTexture(bytes({0}).get("buffer"));
}
std::shared_ptr<Mesh> meshWithLoadedDataTexture(const JSValue& loaded) {
    auto textures = JSValue::object();
    textures.set("loaded", loaded);
    auto materialJson = JSValue::object();
    materialJson.set("type", "MeshBasicMaterial");
    materialJson.set("map", "loaded");
    MaterialLoader materials;
    materials.setTextures(textures);
    return std::make_shared<Mesh>(std::make_shared<PlaneGeometry>(1.8, 1.8), materials.parseMaterial(materialJson));
}
void loaderTextureInTypedMaterial(bool enabled) {
    VulkanRenderer renderer({64, 64, enabled});
    linear(renderer);

    auto loaded = loadTestDataTexture(solidMip(1, {255, 0, 0}));
    Scene scene;
    scene.add(meshWithLoadedDataTexture(loaded));
    OrthographicCamera view(-1, 1, 1, -1, .1, 10);
    view.position.z = 3;
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "typed material samples the loaded texture");

    auto data = loaded.get("image").get("data");
    data.set("0", 0);
    data.set("1", 255);
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "typed material keeps its uploaded pixels until needsUpdate");
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {0, 255, 0}, "public needsUpdate refreshes a texture held by a typed material");

    const auto priorVersion = loaded.get("source").get("version");
    auto replacementSource = nativeTextureSourceConstructor().construct({solidMip(1, {0, 0, 255})});
    replacementSource.set("version", priorVersion.toNumber() - 1);
    loaded.set("source", replacementSource);
    loaded.set("needsUpdate", true);
    require(replacementSource.get("version").strictEquals(priorVersion),
            "replacement source has the same version as the previous source");
    renderer.render(scene, view);
    expect(renderer, {0, 0, 255}, "typed material uploads a new source even when its version matches");

    loaded.set("image", solidMip(1, {255, 255, 0}));
    renderer.render(scene, view);
    expect(renderer, {0, 0, 255}, "an unversioned replacement image does not upload yet");
    const auto live = renderer.getInfo().textureImages;
    call(loaded, "dispose");
    require(renderer.getInfo().textureImages < live, "public dispose releases the typed VkImage");
    renderer.render(scene, view);
    expect(renderer, {255, 255, 0}, "typed material uploads the replacement image after public dispose");

    const auto replaceOnDispose = JSValue::function(
        +[](const JSValue& receiver, const Args&, const Args&) -> JSValue {
            auto texture = receiver;
            texture.set("image", solidMip(1, {255, 0, 255}));
            return {};
        });
    call(loaded, "addEventListener", {"dispose", replaceOnDispose});
    const auto beforeEvent = renderer.getInfo().textureImages;
    auto event = JSValue::object();
    event.set("type", "dispose");
    call(loaded, "dispatchEvent", {event});
    require(renderer.getInfo().textureImages < beforeEvent, "the public dispose event releases the typed VkImage");
    renderer.render(scene, view);
    expect(renderer, {255, 0, 255}, "typed material uploads the image selected by the dispose listener");
    call(loaded, "removeEventListener", {"dispose", replaceOnDispose});

    loaded.set("needsUpdate", true);
    loaded.set("image", solidMip(1, {0, 255, 255}));
    renderer.render(scene, view);
    expect(renderer, {0, 255, 255}, "typed material reads the current image at upload time");
    validation(renderer);
}
void loaderTextureUpdateRanges(bool enabled) {
    VulkanRenderer renderer({64, 64, enabled});
    linear(renderer);

    auto loaded = loadTestDataTexture(solidMip(2, {255, 0, 0}));
    Scene scene;
    scene.add(meshWithLoadedDataTexture(loaded));
    OrthographicCamera view(-1, 1, 1, -1, .1, 10);
    view.position.z = 3;
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "typed loader fixture uploads its initial red image", 16, 16);

    const auto ranges = loaded.get("updateRanges");
    auto state = JSValue::object();
    state.set("calls", 0);
    state.set("staleCalled", false);
    state.set("clearCalls", 0);
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("staleCalled", true);
            return {};
        }, {state}));

    auto data = loaded.get("image").get("data");
    const std::array<int, 16> replacement{255, 255, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 0, 255, 255};
    for (std::uint32_t index = 0; index < replacement.size(); ++index) data.set(JSValue(index), replacement[index]);
    loaded.set("needsUpdate", true);
    call(loaded, "addUpdateRange", {4, 4});
    call(loaded, "addUpdateRange", {0, 4});
    const auto firstRange = ranges.get("1");
    const auto secondRange = ranges.get("0");
    const auto clear = loaded.get("clearUpdateRanges");
    loaded.set("clearUpdateRanges", JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("clearCalls", observed.get("clearCalls").toNumber() + 1);
            observed.set("clearIdentity", receiver.sameValue(captures.at(1)));
            observed.set("rangeCountBeforeClear", receiver.get("updateRanges").get("length"));
            return captures.at(2).call(receiver, args);
        }, {state, loaded, clear}));
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("calls", observed.get("calls").toNumber() + 1);
            observed.set("identity", receiver.sameValue(captures.at(1)) && args.size() == 1 && args[0].sameValue(receiver));
            observed.set("rangeCountOnUpdate", receiver.get("updateRanges").get("length"));
            if (observed.get("markAgain").toBoolean()) {
                auto current = receiver;
                current.set("needsUpdate", true);
            }
            return {};
        }, {state, loaded}));

    renderer.render(scene, view);
    expect(renderer, {255, 255, 0}, "late first range updates its GPU texel", 16, 48);
    expect(renderer, {0, 255, 0}, "late adjacent range updates its GPU texel", 48, 48);
    expect(renderer, {255, 0, 0}, "partial typed upload preserves the first texel outside the range", 16, 16);
    expect(renderer, {255, 0, 0}, "partial typed upload preserves the second texel outside the range", 48, 16);
    require(loaded.get("updateRanges").sameValue(ranges) && ranges.get("length").strictEquals(0),
        "partial typed upload clears the original public updateRanges array");
    require(firstRange.get("count").strictEquals(8) && secondRange.get("count").strictEquals(4),
        "adjacent update ranges merge into the original first range object");
    require(state.get("clearCalls").strictEquals(1) && state.get("clearIdentity").toBoolean() &&
        state.get("rangeCountBeforeClear").strictEquals(1), "the public clearUpdateRanges sees the compacted array");
    require(!state.get("staleCalled").toBoolean() && state.get("calls").strictEquals(1) &&
        state.get("identity").toBoolean() && state.get("rangeCountOnUpdate").strictEquals(0),
        "typed upload invokes the current callback with public identity after clearing ranges");

    call(loaded, "addUpdateRange", {8, 4});
    const auto pending = ranges.get("0");
    const auto uploads = renderer.getInfo().textureUploads;
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "a cache hit leaves pending pixels untouched", 16, 16);
    require(state.get("calls").strictEquals(1) && ranges.get("0").sameValue(pending) &&
        renderer.getInfo().textureUploads == uploads, "a cache hit preserves ranges and skips onUpdate");

    auto source = loaded.get("source");
    loaded.set("needsUpdate", true);
    source.set("dataReady", false);
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "a not-ready source version preserves previously uploaded pixels", 16, 16);
    require(ranges.get("0").sameValue(pending) && renderer.getInfo().textureUploads == uploads &&
        state.get("calls").strictEquals(2) && state.get("rangeCountOnUpdate").strictEquals(1),
        "a not-ready source invokes onUpdate and preserves pending ranges without a pixel upload");

    source.set("dataReady", true);
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {0, 0, 255}, "a ready source uploads the deferred range", 16, 16);
    expect(renderer, {255, 0, 0}, "the ready upload still preserves the adjacent texel", 48, 16);
    require(ranges.get("length").strictEquals(0) && state.get("calls").strictEquals(3),
        "a ready source clears the deferred range and invokes onUpdate once");

    const auto onUpdate = loaded.get("onUpdate");
    state.set("throwCalls", 0);
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("throwCalls", observed.get("throwCalls").toNumber() + 1);
            auto pixels = receiver.get("image").get("data");
            pixels.set("12", 0);
            throw JSTypeError("typed loader onUpdate");
        }, {state}));
    call(loaded, "addUpdateRange", {12, 4});
    loaded.set("needsUpdate", true);
    const auto beforeThrow = renderer.getInfo().textureUploads;
    bool callbackThrew = false;
    try {
        renderer.render(scene, view);
    } catch (const JSTypeError&) {
        callbackThrew = true;
    }
    require(callbackThrew && state.get("throwCalls").strictEquals(1) && ranges.get("length").strictEquals(0) &&
        renderer.getInfo().textureUploads == beforeThrow + 1,
        "a throwing public onUpdate propagates after uploading once and consuming the range");
    renderer.render(scene, view);
    expect(renderer, {255, 0, 255}, "same-version retry samples the pixels uploaded before onUpdate threw", 48, 16);
    require(state.get("throwCalls").strictEquals(1) && renderer.getInfo().textureUploads == beforeThrow + 1,
        "same-version retry neither uploads again nor repeats the throwing onUpdate");
    loaded.set("onUpdate", onUpdate);

    auto mipmaps = JSValue::array();
    mipmaps.set("0", solidMip(2, {0, 255, 255}));
    loaded.set("mipmaps", mipmaps);
    loaded.set("generateMipmaps", true);
    call(loaded, "addUpdateRange", {12, 4});
    const auto manualRange = ranges.get("0");
    state.set("markAgain", true);
    loaded.set("needsUpdate", true);
    const auto manualVersion = loaded.get("version").toNumber();
    renderer.render(scene, view);
    expect(renderer, {0, 255, 255}, "typed manual mip upload ignores the partial base-image range", 16, 48);
    require(loaded.get("generateMipmaps").strictEquals(false) && ranges.get("0").sameValue(manualRange) &&
        state.get("rangeCountOnUpdate").strictEquals(1), "manual mip upload disables generation and preserves the public range");
    require(loaded.get("version").strictEquals(manualVersion + 1) && state.get("calls").strictEquals(4),
        "the public onUpdate can increment the texture version after the manual mip upload");
    renderer.render(scene, view);
    require(state.get("calls").strictEquals(4) && ranges.get("0").sameValue(manualRange),
        "the callback's version increment is recorded without scheduling a second upload");
    validation(renderer);
}
void loaderTextureShortView(bool enabled) {
    VulkanRenderer renderer({64, 64, enabled});
    linear(renderer);

    auto parsed = JSValue::object();
    parsed.set("width", 3);
    parsed.set("height", 2);
    parsed.set("data", bytes({
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
        17, 19, 23, 29,
        255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255
    }));
    auto loaded = loadTestDataTexture(parsed);
    loaded.set("magFilter", NearestFilter);
    loaded.set("minFilter", NearestFilter);
    loaded.set("unpackAlignment", 8);
    loaded.set("flipY", true);
    loaded.set("premultiplyAlpha", true);
    Scene scene;
    scene.add(meshWithLoadedDataTexture(loaded));
    OrthographicCamera view(-1, 1, 1, -1, .1, 10);
    view.position.z = 3;
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "initial typed upload reads both padded rows", 32, 16);

    Uint8Array backing{
        0, 0, 255, 255,
        0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255,
        17, 19, 23, 29,
        0, 0, 255, 255, 0, 255, 0, 128,
        0, 0, 255, 255
    };
    // The 24-byte view covers the selected texel at bytes 20 through 23.
    // The last texel of the 3x2 image is outside the view.
    loaded.get("image").set("data", NativeArray_detail::wrap(backing.subarray(4, 28)));
    auto state = JSValue::object();
    state.set("calls", 0);
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("calls", observed.get("calls").toNumber() + 1);
            observed.set("rangesOnUpdate", receiver.get("updateRanges").get("length"));
            return {};
        }, {state}));
    const auto uploads = renderer.getInfo().textureUploads;
    const auto ranges = loaded.get("updateRanges");
    call(loaded, "addUpdateRange", {16, 4});
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {0, 128, 0}, "short padded view uploads the premultiplied texel on the selected row", 32, 16);
    expect(renderer, {255, 0, 0}, "short view upload preserves the left neighbor", 16, 16);
    expect(renderer, {255, 0, 0}, "short view upload preserves the right neighbor beyond the view", 48, 16);
    expect(renderer, {255, 0, 0}, "flipY leaves a height-one upload on its destination row", 32, 48);
    require(loaded.get("updateRanges").sameValue(ranges) && ranges.length() == 0 &&
        state.get("rangesOnUpdate").strictEquals(0), "the short view upload consumes ranges before onUpdate");
    renderer.render(scene, view);
    require(state.get("calls").strictEquals(1) && renderer.getInfo().textureUploads == uploads + 1,
        "the short view uploads and calls onUpdate once across two draws");
    validation(renderer);
}
void loaderTextureImageReadiness(bool enabled) {
    VulkanRenderer renderer({64, 64, enabled});
    linear(renderer);

    auto loaded = loadTestDataTexture(solidMip(2, {255, 0, 0}));
    loaded.set("magFilter", NearestFilter);
    loaded.set("minFilter", NearestFilter);
    auto image = loaded.get("image");
    image.set("complete", false);
    auto state = JSValue::object();
    state.set("calls", 0);
    loaded.set("onUpdate", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            auto observed = captures.at(0);
            observed.set("calls", observed.get("calls").toNumber() + 1);
            return {};
        }, {state}));
    Scene scene;
    scene.add(meshWithLoadedDataTexture(loaded));
    OrthographicCamera view(-1, 1, 1, -1, .1, 10);
    view.position.z = 3;
    const auto uploads = renderer.getInfo().textureUploads;
    const auto ranges = loaded.get("updateRanges");

    renderer.render(scene, view);
    expect(renderer, {0, 0, 0}, "the first incomplete image uses the fallback texture");
    require(state.get("calls").strictEquals(0) && renderer.getInfo().textureUploads == uploads,
        "initial incomplete image leaves the upload pending");
    image.set("complete", true);
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "the first image uploads when it becomes complete", 16, 48);
    require(state.get("calls").strictEquals(1) && renderer.getInfo().textureUploads == uploads + 1,
        "completing the first image commits its pending version");

    auto data = image.get("data");
    data.set("0", 0);
    data.set("1", 255);
    image.set("complete", false);
    call(loaded, "addUpdateRange", {0, 4});
    const auto incompleteRange = ranges.get("0");
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {255, 0, 0}, "an incomplete dirty image keeps the previous GPU pixel", 16, 48);
    require(ranges.length() == 1 && ranges.get("0").sameValue(incompleteRange) &&
        state.get("calls").strictEquals(1) && renderer.getInfo().textureUploads == uploads + 1,
        "an incomplete dirty image leaves its range and callback pending");
    image.set("complete", true);
    renderer.render(scene, view);
    expect(renderer, {0, 255, 0}, "completing the dirty image uploads its pending range", 16, 48);
    require(ranges.length() == 0 && state.get("calls").strictEquals(2) &&
        renderer.getInfo().textureUploads == uploads + 2, "the pending range uploads once when the image becomes complete");

    data.set("1", 0);
    data.set("2", 255);
    loaded.set("image", nullptr);
    call(loaded, "addUpdateRange", {0, 4});
    const auto missingRange = ranges.get("0");
    loaded.set("needsUpdate", true);
    renderer.render(scene, view);
    expect(renderer, {0, 255, 0}, "a null dirty image keeps the previous GPU pixel", 16, 48);
    require(ranges.length() == 1 && ranges.get("0").sameValue(missingRange) &&
        state.get("calls").strictEquals(2) && renderer.getInfo().textureUploads == uploads + 2,
        "a null dirty image leaves its range and callback pending");
    loaded.set("image", JSValue{});
    bool threw = false;
    try {
        renderer.render(scene, view);
    } catch (const JSTypeError&) {
        threw = true;
    }
    require(threw && ranges.length() == 1 && ranges.get("0").sameValue(missingRange) &&
        state.get("calls").strictEquals(2) && renderer.getInfo().textureUploads == uploads + 2,
        "an undefined dirty image throws before consuming its pending update");
    loaded.set("image", image);
    renderer.render(scene, view);
    expect(renderer, {0, 0, 255}, "restoring the image uploads its pending range", 16, 48);
    expect(renderer, {255, 0, 0}, "restoring the image preserves pixels outside its pending range", 48, 48);
    require(ranges.length() == 0 && state.get("calls").strictEquals(3) &&
        renderer.getInfo().textureUploads == uploads + 3, "restoring the image commits the pending range once");
    validation(renderer);
}
void loaderTextureDisposalDuringUpdate(bool enabled) {
    const auto geometry = std::make_shared<PlaneGeometry>(0.58, 1.6);
    const auto panel = [&](Scene& scene, const JSValue& texture, double x, double order) {
        auto mesh = meshWithLoadedDataTexture(texture);
        mesh->geometry = geometry;
        mesh->material->alphaTest = 0.5;
        mesh->position.x = x;
        mesh->renderOrder = order;
        scene.add(mesh);
        return mesh;
    };
    const auto paintGreen = [](const JSValue& texture) {
        auto data = texture.get("image").get("data");
        data.set("0", 0);
        data.set("1", 255);
    };
    OrthographicCamera view(-1, 1, 1, -1, .1, 10);
    view.position.z = 3;

    {
        VulkanRenderer renderer({64, 64, enabled});
        linear(renderer);
        renderer.setClearColor(Color(0x0000ff));
        Scene scene;
        auto loaded = loadTestDataTexture(solidMip(1, {255, 0, 0}));
        const auto version = loaded.get("version");
        auto observed = JSValue::object();
        observed.set("calls", 0);
        loaded.set("onUpdate", JSValue::function(
            +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
                auto observed = captures.at(0);
                require(args.size() == 1 && args[0].sameValue(receiver),
                    "loader onUpdate receives the public texture during disposal");
                const auto calls = observed.get("calls").toNumber() + 1;
                observed.set("calls", calls);
                require(receiver.get("version").sameValue(captures.at(1)),
                    "each reallocation uploads the same texture version");
                if (calls == 2) call(receiver, "dispose");
                return {};
            }, {observed, version}));

        auto left = panel(scene, loaded, -.65, 0);
        panel(scene, loaded, 0, 1);
        panel(scene, loaded, .65, 2);
        left->onAfterRender = [loaded, paintGreen](VulkanRenderer&, Scene&, Camera&, BufferGeometry*,
                                                  Material*, BufferGeometry::Group*) {
            call(loaded, "dispose");
            paintGreen(loaded);
        };
        const auto uploads = renderer.getInfo().textureUploads;
        renderer.render(scene, view);

        expect(renderer, {255, 0, 0}, "an earlier recorded draw retains its retired red image", 11, 32);
        expect(renderer, {0, 0, 255}, "uncovered pixels retain the blue clear color", 1, 32);
        require(pixel(renderer) == std::array<int, 4>{0, 0, 0, 255},
            "disposing the last reference in onUpdate draws opaque black through alphaTest");
        expect(renderer, {0, 255, 0}, "the next draw reacquires the disposed texture in the same frame", 53, 32);
        require(observed.get("calls").strictEquals(3) &&
                renderer.getInfo().textureUploads == uploads + 3 && loaded.get("version").sameValue(version),
            "each acquisition uploads exactly once without requiring another version");
        validation(renderer);
    }

    {
        VulkanRenderer renderer({64, 64, enabled});
        linear(renderer);
        renderer.setClearColor(Color(0x0000ff));
        Scene scene;
        auto loaded = loadTestDataTexture(solidMip(1, {255, 0, 0}));
        auto alias = loadTestDataTexture(solidMip(1, {255, 0, 0}));
        alias.set("source", loaded.get("source"));
        panel(scene, loaded, -.65, 0);
        panel(scene, alias, .65, 1);
        const auto uploads = renderer.getInfo().textureUploads;
        renderer.render(scene, view);
        expect(renderer, {255, 0, 0}, "the first loader texture draws its shared red source", 11, 32);
        expect(renderer, {255, 0, 0}, "the second loader texture draws the same red source", 53, 32);
        require(renderer.getInfo().textureUploads == uploads + 1,
            "the two loader textures share one source upload");

        auto observed = JSValue::object();
        observed.set("calls", 0);
        loaded.set("onUpdate", JSValue::function(
            +[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
                auto observed = captures.at(0);
                observed.set("calls", observed.get("calls").toNumber() + 1);
                call(receiver, "dispose");
                return {};
            }, {observed}));
        paintGreen(loaded);
        loaded.set("needsUpdate", true);
        renderer.render(scene, view);
        expect(renderer, {0, 255, 0}, "onUpdate disposal leaves the current shared texture bound", 11, 32);
        expect(renderer, {0, 255, 0}, "the alias samples the same updated resource", 53, 32);
        require(observed.get("calls").strictEquals(1) && renderer.getInfo().textureUploads == uploads + 2,
            "the shared source uploads exactly once after needsUpdate");

        renderer.render(scene, view);
        expect(renderer, {0, 255, 0}, "the disposed loader texture reattaches to the surviving source", 11, 32);
        expect(renderer, {0, 255, 0}, "the alias remains bound after reattachment", 53, 32);
        require(observed.get("calls").strictEquals(1) && renderer.getInfo().textureUploads == uploads + 2,
            "reattaching to surviving storage skips upload and callback");
        validation(renderer);
    }
}
void recordedImageLifetime(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);auto t=texture(bytes({255,0,0,255})),scene=nativeSceneConstructor().construct(),view=camera();
    auto geometry=nativePlaneGeometryConstructor().construct({.8,1.5});auto left=nativeMeshConstructor().construct({geometry,paint(t)}),right=nativeMeshConstructor().construct({geometry,paint(t)});
    left.get("position").set("x",-.5);right.get("position").set("x",.5);left.set("renderOrder",0);right.set("renderOrder",1);call(scene,"add",{left,right});
    left.set("onAfterRender",JSValue::function(+[](const JSValue&,const Args&,const Args& c)->JSValue{
        auto data=c[0].get("image").get("data");data.set("0",0);data.set("2",255);auto t=c[0];t.set("needsUpdate",true);return {};
    },{t}));
    r.render(scene,view);expect(r,{255,0,0},"an earlier recorded draw keeps its old sampled image until the frame fence",16,32);expect(r,{0,0,255},"a later source upload uses a new actual VkImage in the same recording",48,32);
    left.set("onAfterRender",JSValue::function(+[](const JSValue&,const Args&,const Args& c)->JSValue{call(c[0],"dispose");return {};},{t}));
    r.render(scene,view);expect(r,{0,0,255},"dispose after a recorded draw retains its image until submission completes",16,32);expect(r,{0,0,255},"the later draw reallocates disposed source storage in the same frame",48,32);validation(r);
}
void mutableOddMipGpu(bool enabled){
    VulkanRenderer r({64,64,enabled});linear(r);const auto gl=call(r.object(),"getContext");auto handle=call(gl,"createTexture");call(gl,"activeTexture",{0x84c0});call(gl,"bindTexture",{0x0de1,handle});
    call(gl,"texParameteri",{0x0de1,0x2801,0x2600});call(gl,"texParameteri",{0x0de1,0x2800,0x2600});
    Uint8Array red(36);for(unsigned i=0;i<36;i+=4){red[i]=255;red[i+3]=255;}
    call(gl,"texImage2D",{0x0de1,0,0x8058,3,3,0,0x1908,0x1401,NativeArray_detail::wrap(red)});
    call(gl,"texImage2D",{0x0de1,1,0x8058,1,1,0,0x1908,0x1401,bytes({0,0,255,255})});
    // Use the original source ExternalTexture protocol over a canonical Texture:
    // sourceTexture is the real gl.createTexture handle allocated above.
    auto external=nativeTextureConstructor().construct();external.set("isExternalTexture",true);external.set("sourceTexture",handle);World w(external);
    r.render(w.scene,w.view);expect(r,{255,0,0},"allocating a 1x1 mip preserves the existing odd 3x3 base image");
    call(gl,"activeTexture",{0x84c0});call(gl,"bindTexture",{0x0de1,handle});call(gl,"texParameteri",{0x0de1,0x2801,0x2700});call(external.get("repeat"),"set",{128,128});
    r.render(w.scene,w.view);expect(r,{0,0,255},"manual mutable mip contents reach the actual Vulkan sampler");
    call(gl,"generateMipmap",{0x0de1});r.render(w.scene,w.view);expect(r,{255,0,0},"GPU mip generation derives the odd-size base image");
    call(gl,"texSubImage2D",{0x0de1,1,0,0,1,1,0x1908,0x1401,bytes({0,255,0,255})});r.render(w.scene,w.view);
    expect(r,{0,255,0},"generated mutable mip storage accepts a later real GPU subimage upload");require(call(gl,"getError").strictEquals(0),"mutable mip GL commands finish without API errors");
    call(gl,"deleteTexture",{handle});validation(r);
}
}
int main(int argc,char** argv){
    bool enabled=false;for(int i=1;i<argc;++i)if(std::string(argv[i])=="--validation")enabled=true;
    try{versionAndDisposal(enabled);partialRowsAndFlip(enabled);formatsAndUnpack(enabled);alphaAndPremultiply(enabled);decodedImagePixelStore(enabled);generatedMipmaps(enabled);loaderMipmaps(enabled);loaderTextureInTypedMaterial(enabled);loaderTextureUpdateRanges(enabled);loaderTextureShortView(enabled);loaderTextureImageReadiness(enabled);loaderTextureDisposalDuringUpdate(enabled);recordedImageLifetime(enabled);mutableOddMipGpu(enabled);endJSJob();
        std::cout<<"Vulkan managed textures: "<<assertions<<" assertions passed"<<'\n';return 0;
    }catch(const std::exception& error){std::cerr<<"Vulkan managed textures failure: "<<error.what()<<'\n';return 1;}
}
