#include "loaders/TextureLoader.h"
#include "loaders/ImageLoader.h"
#include "textures/Texture.h"
#include <string>

namespace {
using Args = std::vector<JSValue>;
JSValue arg(const Args& args,std::size_t index){return index<args.size()?args[index]:JSValue{};}
}
TextureLoader::TextureLoader(JSValue manager):Loader(JSValue::object(prototype()),Existing{}){initialize(object_,manager);}
JSValue TextureLoader::prototype() {
    static thread_local auto value=[] {
        auto constructor=JSValue::constructor([](const JSValue& self,const Args& args,const Args&)->JSValue{
            initialize(self,arg(args,0));
            return {};
        },{},"TextureLoader",1);
        constructor.setPrototype(Loader::prototype().get("constructor"));
        auto result=constructor.get("prototype");
        result.setPrototype(Loader::prototype());
        for(const auto& [name,arity]:std::initializer_list<std::pair<const char*,unsigned>>{{"load",4}}) {
            JSPropertyDescriptor descriptor;descriptor.configurable=descriptor.writable=true;
            descriptor.value=JSValue::function([](const JSValue& receiver,const Args& args,const Args&)->JSValue{
                TextureLoader loader=TextureLoader::fromObject(receiver);
                return loader.load(arg(args,0),arg(args,1),arg(args,2),arg(args,3));
            },{name},name,arity);
            result.defineProperty(name,descriptor);
        }
        return result;
    }();
    return value;
}
JSValue TextureLoader::load(JSValue url, JSValue onLoad, JSValue onProgress, JSValue onError) {
    const auto texture = nativeTextureConstructor().construct();
    ImageLoader imageLoader(object_.get("manager"));
    imageLoader.setCrossOrigin(object_.get("crossOrigin"));
    imageLoader.setPath(object_.get("path"));
    const auto loaded = JSValue::function([](const JSValue&, const Args& args, const Args& captured) -> JSValue {
        auto texture = captured[0];
        texture.set("image", arg(args, 0));
        texture.set("needsUpdate", true);
        if (!captured[1].isUndefined()) captured[1].call({}, {texture});
        return {};
    }, {texture, onLoad}, "onImage", 1);
    imageLoader.load(url, loaded, onProgress, onError);
    return texture;
}
