#include "catch.hpp"
#include "../../utils/parity/LoaderSemanticsFixtures.h"

TEST_CASE("MaterialLoader performs dynamic material and texture lookup in source order", "[loaders][material-loader]") {
    namespace F=LoaderSemanticsFixtures;
    const auto success=F::run(F::request("parse"));REQUIRE(success.get("result").strictEquals(true));REQUIRE(success.get("trace").toJSON()->dump()==R"(["get:create","get:type",["create",true,"T"],"get:fromJSON","get:textures",["fromJSON",true,true,true]])");
    const auto missing=F::run(F::request("parse","missing"));REQUIRE(missing.get("result").strictEquals("TypeError"));REQUIRE(missing.get("trace").toJSON()->dump()==R"(["get:create","get:type",["create",true,"T"],"get:textures"])");
    REQUIRE(F::run(F::request("parse","throw")).get("result").strictEquals("reason"));
    const auto dynamic=F::run(F::request("factory","static"));REQUIRE(dynamic.get("same").toBoolean());REQUIRE(dynamic.get("trace").toJSON()->dump()==R"([["get:static",true],["call:static",true,"custom"]])");
    const auto symbol=F::run(F::request("factory","symbol"));REQUIRE(symbol.get("registerUndefined").toBoolean());REQUIRE(symbol.get("same").toBoolean());
}
TEST_CASE("Material and node loaders configure real FileLoader calls and preserve callback errors", "[loaders][material-loader][node-loader]") {
    namespace F=LoaderSemanticsFixtures;
    for(const auto* module:{"MaterialLoader","NodeLoader","NodeMaterialLoader"})for(const auto* variant:{"","parseThrow","onLoadThrow","onErrorThrow","reenter"}){
        CAPTURE(module,variant);const auto result=F::run(F::request("load",variant,module));
        REQUIRE(result.get("result").strictEquals(std::string(variant)=="onErrorThrow"?JSValue("reason"):JSValue(true)));
        const auto trace=result.get("trace");REQUIRE(trace.get("0").toJSON()->dump()==R"(["file.load","asset.json","base/",true,true,true,true])");
        REQUIRE(result.get("callback").get("callbackName").strictEquals(""));REQUIRE(result.get("callback").get("callbackLength").strictEquals(1));
        unsigned errors=0,nested=0;for(unsigned i=0;i<trace.length();++i){const auto row=trace.get(std::to_string(i));if(row.type()!=JSValue::Type::Array)continue;if(row.get("0").strictEquals("onError")){++errors;REQUIRE(row.get("1").strictEquals(true));REQUIRE(row.get("2").strictEquals(true));}if(row.get("0").strictEquals("file.load")&&row.get("1").strictEquals("nested.json"))++nested;}
        REQUIRE(errors==((std::string(variant)==""||std::string(variant)=="reenter")?0:1));REQUIRE(nested==(std::string(variant)=="reenter"?1:0));
        if(std::string(variant)=="onErrorThrow")REQUIRE(trace.toJSON()->dump().find("itemError")==std::string::npos);
    }
}

#include "core/NativeArray.h"
#include "loaders/Cache.h"
#include "loaders/DataTextureLoader.h"
#include "loaders/FileLoader.h"
#include "materials/MeshBasicMaterial.h"

TEST_CASE("MaterialLoader loads real managed materials through the configured native transport", "[loaders][material-loader][fileloader]") {
    namespace F=LoaderSemanticsFixtures;using Args=std::vector<JSValue>;
    const auto previousTransport=FileLoader::transport(),previousEnabled=Cache.enabled.value(),previousFiles=Cache.files.value();
    struct RestoreTransport{JSValue transport,enabled,files;~RestoreTransport(){FileLoader::setTransport(transport);Cache.enabled=enabled;Cache.files=files;}}restore{previousTransport,previousEnabled,previousFiles};
    Cache.clear();Cache.enabled=false;
    auto state=F::object();state.set("loads",0);
    FileLoader::setTransport(JSValue::function(+[](const JSValue&,const Args& args,const Args& c)->JSValue{
        auto state=c[0];state.set("request",args[0]);auto response=F::object();response.set("status",200);response.set("body",R"({"type":"MeshBasicMaterial","uuid":"loaded-material","opacity":0.25,"color":16711680})");return response;
    },{state}));
    const auto loaded=JSValue::function(+[](const JSValue& self,const Args& args,const Args& c)->JSValue{
        auto state=c[0];state.set("receiverUndefined",self.isUndefined());state.set("material",args[0]);state.set("loads",state.get("loads").toNumber()+1);return {};
    },{state});
    MaterialLoader loader;loader.setPath("materials/").setWithCredentials(true);
    REQUIRE(loader.load("basic.json",loaded).isUndefined());
    REQUIRE(state.get("loads").strictEquals(1));REQUIRE(state.get("receiverUndefined").toBoolean());
    REQUIRE(state.get("request").get("url").strictEquals("materials/basic.json"));REQUIRE(state.get("request").get("credentials").strictEquals("include"));
    const auto material=state.get("material");REQUIRE(material.get("isMeshBasicMaterial").strictEquals(true));REQUIRE(material.get("uuid").strictEquals("loaded-material"));REQUIRE(material.get("opacity").strictEquals(.25));REQUIRE(material.get("color").get("r").strictEquals(1));REQUIRE(material.get("color").get("g").strictEquals(0));
}

TEST_CASE("MaterialLoader keeps a DataTextureLoader texture current in typed materials", "[loaders][material-loader][datatextureloader]") {
    using Args = std::vector<JSValue>;
    auto filePrototype = FileLoader::prototype();
    struct RestoreLoad {
        JSValue prototype, load;
        ~RestoreLoad() { prototype.set("load", load); }
    } restore{filePrototype, filePrototype.get("load")};
    auto state = JSValue::object();
    filePrototype.set("load", JSValue::function([](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("finish", args.at(1));
        return {};
    }, {state}));

    auto image = JSValue::object();
    image.set("width", 2);
    image.set("height", 2);
    const auto baseView = NativeArray_detail::wrap(Uint8Array(ArrayBuffer(20), 4, 16));
    image.set("data", baseView);
    auto mip = JSValue::object();
    mip.set("width", 1);
    mip.set("height", 1);
    auto mipView = NativeArray_detail::wrap(Uint8Array({1, 2, 3, 255}));
    mip.set("data", mipView);
    auto mipmaps = JSValue::array();
    mipmaps.set("0", image);
    mipmaps.set("1", mip);
    auto texData = JSValue::object();
    texData.set("image", image);
    texData.set("mipmaps", mipmaps);
    DataTextureLoader textureLoader;
    textureLoader.object().set("parse", JSValue::function([](const JSValue&, const Args&, const Args& captures) -> JSValue {
        return captures[0];
    }, {texData}));
    const auto onLoad = JSValue::function([](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto state = captures[0];
        state.set("loaded", args.at(0));
        return {};
    }, {state});
    auto texture = textureLoader.load("deferred-texture.bin", onLoad);
    REQUIRE(texture.get("version").strictEquals(0));
    auto textures = JSValue::object();
    textures.set("loaded", texture);
    textures.set("alias", texture);
    MaterialLoader materialLoader;
    materialLoader.setTextures(textures);
    const auto json = JSValue::fromJSON(JsonValue::Object{
        {"type", "MeshBasicMaterial"}, {"map", "loaded"}, {"alphaMap", "alias"}});
    REQUIRE(materialLoader.parse(json).get("map").strictEquals(texture));
    REQUIRE_FALSE(texture.getOwnPropertyDescriptor("_listeners").has_value());
    const auto beforeLoad = std::dynamic_pointer_cast<MeshBasicMaterial>(materialLoader.parseMaterial(json));
    REQUIRE(beforeLoad);
    const auto map = beforeLoad->map;
    REQUIRE(map);
    REQUIRE(map->isDataTexture);
    REQUIRE(map == beforeLoad->alphaMap);
    REQUIRE(map->version == 0);
    const auto source = map->source;
    REQUIRE(source);
    REQUIRE(source->version == 0);

    state.get("finish").call({}, {JSValue{}});
    REQUIRE(state.get("loaded").strictEquals(texture));
    REQUIRE(map->source == source);
    REQUIRE(map->uuid == texture.get("uuid").toString());
    REQUIRE(map->version == 1);
    REQUIRE(source->version == 1);
    REQUIRE(map->minFilter == LinearMipmapLinearFilter);
    REQUIRE(map->image.get());
    REQUIRE(map->image->width == 2);
    REQUIRE(map->image->height == 2);
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->image->data)).strictEquals(baseView));
    REQUIRE(map->mipmaps);
    REQUIRE(map->mipmaps->size() == 2);
    REQUIRE(map->mipmaps->at(1)->width == 1);
    REQUIRE(map->mipmaps->at(1)->height == 1);
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->mipmaps->at(1)->data)).strictEquals(mipView));
    mipView.set("0", 23);
    REQUIRE(std::get<Uint8Array>(map->mipmaps->at(1)->data)[0] == 23);

    MaterialLoader secondLoader;
    secondLoader.setTextures(textures);
    const auto afterLoad = std::dynamic_pointer_cast<MeshBasicMaterial>(secondLoader.parseMaterial(json));
    REQUIRE(afterLoad);
    REQUIRE(afterLoad->map == map);
    REQUIRE_FALSE(texture.getOwnPropertyDescriptor("needsUpdate").has_value());

    auto replacementImage = JSValue::object();
    replacementImage.set("width", 2);
    replacementImage.set("height", 2);
    const auto replacementPixels = NativeArray_detail::wrap(Uint8Array({
        6, 42, 120, 255, 6, 42, 120, 255, 6, 42, 120, 255, 6, 42, 120, 255}));
    replacementImage.set("data", replacementPixels);
    const auto replacementMipmapPixels = NativeArray_detail::wrap(Uint8Array({9, 99, 19, 255}));
    mip.set("data", replacementMipmapPixels);
    mipmaps.set("0", replacementImage);
    texture.set("image", replacementImage);
    texture.set("wrapS", RepeatWrapping);
    texture.set("magFilter", NearestFilter);
    texture.set("minFilter", NearestMipmapNearestFilter);
    texture.set("needsUpdate", false);
    REQUIRE(map->version == 1);
    REQUIRE(source->version == 1);
    REQUIRE(map->wrapS == ClampToEdgeWrapping);
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->image->data)).strictEquals(baseView));

    texture.set("needsUpdate", true);
    REQUIRE(texture.get("version").strictEquals(2));
    REQUIRE(map->version == 2);
    REQUIRE(source->version == 2);
    REQUIRE(afterLoad->map == map);
    REQUIRE(beforeLoad->alphaMap == map);
    REQUIRE(map->source == source);
    REQUIRE(map->wrapS == RepeatWrapping);
    REQUIRE(map->magFilter == NearestFilter);
    REQUIRE(map->minFilter == NearestMipmapNearestFilter);
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->image->data)).strictEquals(replacementPixels));
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->mipmaps->at(0)->data)).strictEquals(replacementPixels));
    REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->mipmaps->at(1)->data)).strictEquals(replacementMipmapPixels));

    const auto makeImage = [](int width, int height, const JSValue& pixels) {
        auto result = JSValue::object();
        result.set("width", width);
        result.set("height", height);
        result.set("data", pixels);
        return result;
    };
    SECTION("different managed sources have different native identities even at the same version") {
        const auto originalPublicSource = texture.get("source");
        auto otherPixels = NativeArray_detail::wrap(Uint8Array(16));
        otherPixels.set("0", 71);
        auto otherPublicSource = nativeTextureSourceConstructor().construct({makeImage(2, 2, otherPixels)});
        otherPublicSource.set("uuid", originalPublicSource.get("uuid"));
        otherPublicSource.set("version", source->version - 1);
        texture.set("source", otherPublicSource);
        texture.set("needsUpdate", true);

        const auto otherSource = map->source;
        REQUIRE(otherSource != source);
        REQUIRE(otherSource->id != source->id);
        REQUIRE(otherSource->uuid == source->uuid);
        REQUIRE(otherSource->version == source->version);
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(otherSource->data->data)).strictEquals(otherPixels));
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(source->data->data)).strictEquals(replacementPixels));

        auto sharingTexture = textureLoader.createDataTexture({});
        sharingTexture.set("source", otherPublicSource);
        textures.set("shared", sharingTexture);
        const auto sharedMaterial = std::dynamic_pointer_cast<MeshBasicMaterial>(secondLoader.parseMaterial(
            JSValue::fromJSON(JsonValue::Object{{"type", "MeshBasicMaterial"}, {"map", "shared"}})));
        REQUIRE(sharedMaterial);
        REQUIRE(sharedMaterial->map);
        REQUIRE(sharedMaterial->map != map);
        REQUIRE(sharedMaterial->map->source == otherSource);

        texture.set("source", originalPublicSource);
        texture.set("needsUpdate", true);
        REQUIRE(map->source == source);
        REQUIRE(sharedMaterial->map->source == otherSource);
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->image->data)).strictEquals(replacementPixels));
    }
    SECTION("a loaded texture and its clone have distinct typed identities and share their source") {
        const auto clone = texture.get("clone").call(texture);
        REQUIRE(clone.get("source").strictEquals(texture.get("source")));
        REQUIRE_FALSE(clone.get("mipmaps").strictEquals(texture.get("mipmaps")));
        REQUIRE(clone.get("mipmaps").get("1").strictEquals(texture.get("mipmaps").get("1")));

        textures.set("cloned", clone);
        const auto clonedMaterial = std::dynamic_pointer_cast<MeshBasicMaterial>(secondLoader.parseMaterial(
            JSValue::fromJSON(JsonValue::Object{{"type", "MeshBasicMaterial"}, {"map", "loaded"}, {"alphaMap", "cloned"}})));
        REQUIRE(clonedMaterial);
        REQUIRE(clonedMaterial->map == map);
        const auto& clonedMap = clonedMaterial->alphaMap;
        REQUIRE(clonedMap);
        REQUIRE(clonedMap->isDataTexture);
        REQUIRE(clonedMap->id != map->id);
        REQUIRE(clonedMap->uuid == clone.get("uuid").toString());
        REQUIRE(clonedMap->uuid != map->uuid);
        REQUIRE(clonedMap->source == source);
        REQUIRE(clonedMap->version == 1);
        REQUIRE(source->version == texture.get("source").get("version").toNumber());
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(clonedMap->image->data)).strictEquals(replacementPixels));
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(clonedMap->mipmaps->at(1)->data)).strictEquals(replacementMipmapPixels));
    }
    SECTION("the typed material owns the lifetime of its managed texture") {
        JSWeakValue reference;
        std::shared_ptr<Material> typedMaterial;
        {
            const auto clone = texture.get("clone").call(texture);
            reference = JSWeakValue(clone);
            auto temporaryTextures = JSValue::object();
            temporaryTextures.set("clone", clone);
            MaterialLoader temporaryLoader;
            temporaryLoader.setTextures(temporaryTextures);
            typedMaterial = temporaryLoader.parseMaterial(
                JSValue::fromJSON(JsonValue::Object{{"type", "MeshBasicMaterial"}, {"map", "clone"}}));
        }
        texture.collectGarbage();
        REQUIRE_FALSE(reference.expired());
        typedMaterial.reset();
        texture.collectGarbage();
        REQUIRE(reference.expired());
    }
    SECTION("dispose refreshes upload descriptors and dispatches one event per texture") {
        auto nextPixels = NativeArray_detail::wrap(Uint8Array(16));
        nextPixels.set("0", 51);
        const auto nextMipPixels = NativeArray_detail::wrap(Uint8Array({8, 32, 64, 255}));
        const auto nextImage = makeImage(2, 2, nextPixels);
        auto nextMipmaps = JSValue::array();
        nextMipmaps.set("0", nextImage);
        nextMipmaps.set("1", makeImage(1, 1, nextMipPixels));
        texture.set("image", nextImage);
        texture.set("mipmaps", nextMipmaps);
        texture.set("wrapS", MirroredRepeatWrapping);

        int nativeDisposals = 0;
        map->addEventListener("dispose", [&](const Event& event) {
            ++nativeDisposals;
            REQUIRE(event.target == map.get());
            REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->image->data)).strictEquals(nextPixels));
        });
        state.set("publicDisposals", 0);
        texture.get("addEventListener").call(texture, {"dispose", JSValue::function(
            [](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
                auto events = captures[0];
                events.set("publicDisposals", events.get("publicDisposals").toNumber() + 1);
                events.set("publicDisposeTarget", args.at(0).get("target").strictEquals(receiver));
                return {};
            }, {state})});
        texture.get("dispose").call(texture);
        REQUIRE(nativeDisposals == 1);
        REQUIRE(state.get("publicDisposals").strictEquals(1));
        REQUIRE(state.get("publicDisposeTarget").strictEquals(true));
        REQUIRE(map->source == source);
        REQUIRE(map->version == 2);
        REQUIRE(source->version == 2);
        REQUIRE(map->wrapS == MirroredRepeatWrapping);
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->mipmaps->at(0)->data)).strictEquals(nextPixels));
        REQUIRE(NativeArray_detail::wrap(std::get<Uint8Array>(map->mipmaps->at(1)->data)).strictEquals(nextMipPixels));

        auto event = JSValue::object();
        event.set("type", "dispose");
        texture.get("dispatchEvent").call(texture, {event});
        REQUIRE(nativeDisposals == 2);
        REQUIRE(state.get("publicDisposals").strictEquals(2));
        REQUIRE(event.get("target").isNull());
    }
}
