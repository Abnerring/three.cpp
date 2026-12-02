#include "loaders/DataTextureLoader.h"
#include "core/NativeObject.h"
#include "core/JSPromise.h"
#include "utils.h"
#include "loaders/FileLoader.h"
#include "constants.h"
#include <memory>
#include <string>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
JSValue arg(const Args& args,std::size_t index){return index<args.size()?args[index]:JSValue{};}
TextureImage::Data pixels(const JSValue& data) {
    if (data.isNull()) return nullptr;
    const auto array = NativeArray_detail::unwrap(data);
    return std::visit([](const auto& view) -> TextureImage::Data { return view; }, array.storage());
}
struct ParserOwner {
    DataTextureLoader* loader;
    std::weak_ptr<int> lifetime;
};
constexpr auto parserTag = "three.DataTextureLoader.ParserOwner";
}
DataTextureLoader::DataTextureLoader(JSValue manager):Loader(JSValue::object(prototype()),Existing{}){initialize(object_,manager);}
JSValue DataTextureLoader::parse(JSValue buffer) {
    const auto hook = object_.get("parse");
    if (hook.isCallable() && !hook.strictEquals(Loader::prototype().get("parse")))
        return hook.call(object_, {buffer});
    throw JSTypeError("DataTextureLoader: parse is abstract; a subclass provides it");
}
void DataTextureLoader::applyTexData(const std::shared_ptr<DataTexture>& texture,JSValue texData) {
    const auto defined=[&](const char* name){return !texData.get(name).isUndefined();};
    auto image=texture->image.get();
    if(!image) { image=std::make_shared<TextureImage>(); texture->image=image; }
    if(defined("image")) {
        // A record form of an image: the same three fields, read through the same names.
        const auto source=texData.get("image");
        image->width=source.get("width").toNumber();
        image->height=source.get("height").toNumber();
        const auto data=source.get("data");
        if(!data.isUndefined())image->data=pixels(data);
    } else if(defined("data")) {
        image->width=texData.get("width").toNumber();
        image->height=texData.get("height").toNumber();
        image->data=pixels(texData.get("data"));
    }
    texture->wrapS=defined("wrapS")?texData.get("wrapS").toNumber():ClampToEdgeWrapping;
    texture->wrapT=defined("wrapT")?texData.get("wrapT").toNumber():ClampToEdgeWrapping;
    texture->magFilter=defined("magFilter")?texData.get("magFilter").toNumber():LinearFilter;
    texture->minFilter=defined("minFilter")?texData.get("minFilter").toNumber():LinearFilter;
    texture->anisotropy=defined("anisotropy")?texData.get("anisotropy").toNumber():1;
    if(defined("colorSpace"))texture->colorSpace=texData.get("colorSpace").toString();
    if(defined("flipY"))texture->flipY=texData.get("flipY").toBoolean();
    if(defined("format"))texture->format=texData.get("format").toNumber();
    if(defined("type"))texture->type=texData.get("type").toNumber();
    if(defined("mipmaps"))
        throw JSTypeError("DataTextureLoader: assigning mipmaps is not implemented natively");
    if(texData.get("mipmapCount").toNumber()==1)texture->minFilter=LinearFilter;
    if(defined("generateMipmaps"))texture->generateMipmaps=texData.get("generateMipmaps").toBoolean();
    texture->needsUpdate = true;
}
JSValue DataTextureLoader::createDataTexture(JSValue buffer) {
    auto texture=std::make_shared<DataTexture>();
    applyTexData(texture,parse(buffer));
    return nativeTexture(texture);
}
JSValue DataTextureLoader::load(JSValue url,JSValue onLoad,JSValue onProgress,JSValue onError){
    const auto texture = nativeTexture(std::make_shared<DataTexture>());
    const auto owner = std::make_shared<ParserOwner>(ParserOwner{this, lifetime_});
    const auto parser = JSValue::hostObject(owner, owner.get(), parserTag);
    FileLoader file(object_.get("manager"));
    file.setResponseType("arraybuffer");
    file.setRequestHeader(object_.get("requestHeader"));
    file.setPath(object_.get("path"));
    file.setWithCredentials(object_.get("withCredentials"));
    auto received = JSValue::function([](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto owner = std::static_pointer_cast<ParserOwner>(captures[1].hostPayload(parserTag));
        auto facade = DataTextureLoader::fromObject(captures[0]);
        JSValue data;
        try {
            // Native subclasses override the virtual hook. A short-lived facade from a JS
            // method may already be gone when a duplicate request completes.
            auto lease = owner->lifetime.lock();
            const bool sameReceiver = lease && owner->loader->object().strictEquals(captures[0]);
            data = (sameReceiver ? *owner->loader : facade).parse(arg(args, 0));
        } catch (...) {
            const auto error = nativeExceptionValue(std::current_exception());
            if (!captures[4].isUndefined()) captures[4].call({}, {error});
            else ThreeUtils::error({error});
            return {};
        }
        auto target = std::static_pointer_cast<DataTexture>(captures[2].hostPayload("three.Texture"));
        facade.applyTexData(target, data);
        if (captures[3].toBoolean()) captures[3].call({}, {captures[2], data});
        return {};
    }, {object_, parser, texture, onLoad, onError}, "onLoad", 1);
    file.load(url, received, onProgress, onError);
    return texture;
}
JSValue DataTextureLoader::prototype() {
    static thread_local auto value=[] {
        auto constructor=JSValue::constructor([](const JSValue& self,const Args& args,const Args&)->JSValue{
            initialize(self,arg(args,0));
            return {};
        },{},"DataTextureLoader",1);
        constructor.setPrototype(Loader::prototype().get("constructor"));
        auto result=constructor.get("prototype");
        result.setPrototype(Loader::prototype());
        for(const auto& [name,arity]:std::initializer_list<std::pair<const char*,unsigned>>{{"load",4},{"createDataTexture",1}}) {
            JSPropertyDescriptor descriptor;descriptor.configurable=descriptor.writable=true;
            descriptor.value=JSValue::function([](const JSValue& receiver,const Args& args,const Args& captures)->JSValue{
                DataTextureLoader loader=DataTextureLoader::fromObject(receiver);
                if(captures[0].string()=="load")return loader.load(arg(args,0),arg(args,1),arg(args,2),arg(args,3));
                return loader.createDataTexture(arg(args,0));
            },{name},name,arity);
            result.defineProperty(name,descriptor);
        }
        return result;
    }();
    return value;
}
