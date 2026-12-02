#include "loaders/ImageBitmapLoader.h"

#include "loaders/Cache.h"
#include "loaders/LoadingManager.h"
#include "loaders/NativeBlobURL.h"
#include "loaders/NativeImageDecoder.h"
#include <stdexcept>

namespace {
using Args = std::vector<JSValue>;
JSValue arg(const Args& args, unsigned i) { return i < args.size() ? args[i] : JSValue{}; }
void initializeBitmap(JSValue object) {
    object.set("isImageBitmapLoader", true);
    auto options = JSValue::object();
    options.set("premultiplyAlpha", "none");
    object.set("options", options);
}
JSValue& decoderSlot() {
    static thread_local JSValue value;
    return value;
}
}

ImageBitmapLoader::ImageBitmapLoader(JSValue manager):Loader(JSValue::object(prototype()), Existing{}) {
    initialize(object_, manager);
    initializeBitmap(object_);
}

JSValue ImageBitmapLoader::prototype() {
    static thread_local JSWeakValue cached;
    if (auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    auto ctor = JSValue::constructor(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        initialize(self, arg(args, 0));
        initializeBitmap(self);
        return {};
    }, {}, "ImageBitmapLoader", 1);
    ctor.setPrototype(nativeLoaderConstructor());
    auto proto = ctor.get("prototype");
    proto.setPrototype(Loader::prototype());
    for (const auto& [name, length] : {std::pair{"setOptions", 1}, std::pair{"load", 4}}) {
        JSPropertyDescriptor method;
        method.writable = method.configurable = true;
        method.value = JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
            auto bitmap = ImageBitmapLoader::fromObject(self);
            if (captures[0].strictEquals("setOptions")) return bitmap.setOptions(arg(args, 0));
            return bitmap.load(arg(args, 0), arg(args, 1), arg(args, 2), arg(args, 3));
        }, {name}, name, length);
        proto.defineProperty(name, method);
    }
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(proto);
    return proto;
}

void ImageBitmapLoader::setDecoder(JSValue decoder) { decoderSlot() = std::move(decoder); }
JSValue ImageBitmapLoader::decoder() { return decoderSlot(); }

JSValue ImageBitmapLoader::setOptions(JSValue options) {
    object_.set("options", options);
    return object_;
}

JSValue ImageBitmapLoader::load(JSValue url,JSValue onLoad,JSValue onProgress,JSValue onError){
    static_cast<void>(onProgress);   // unsupported upstream, and not consulted here either
    JSValue self=object_;
    if(url.isUndefined()) url="";
    const auto path=self.get("path");
    if(!path.isUndefined())url=JSValue(path.toString()+url.toString());
    auto manager=LoadingManager::fromObject(self.get("manager"));
    url=manager.resolveURL(url);
    const std::string urlText=url.toString();
    const JSValue key("image-bitmap:"+urlText);
    const auto cached=Cache.get(key);
    if(!cached.isUndefined()) {
        manager.itemStart(url);
        if(!onLoad.isUndefined())onLoad.call(self,{cached});
        manager.itemEnd(url);
        return cached;
    }
    const auto decoder=decoderSlot();
    auto request=JSValue::object();
    request.set("url",url);
    // The pinned loader overrides colorSpaceConversion on a fresh options object.
    auto options=JSValue::object();
    const auto configured=self.get("options");
    if(configured.isObject()) {
        for(const auto& key:configured.ownPropertyKeys()) {
            const auto descriptor=configured.getOwnPropertyDescriptor(key);
            if(descriptor && descriptor->enumerable.value_or(false))options.set(key,configured.get(key));
        }
    }
    options.set("colorSpaceConversion","none");
    request.set("options",options);
    const auto crossOrigin=self.get("crossOrigin");
    if(!crossOrigin.isUndefined()&&urlText.rfind("data:",0)!=0)request.set("crossOrigin",crossOrigin);
    manager.itemStart(url);
    JSValue created;
    try {
        if (NativeBlobURL::recognizes(urlText)) request.set("bytes", NativeBlobURL::read(url));
        created=decoder.isUndefined() ? NativeImage::decode(self,request,true) : decoder.call(self,{request});
    } catch(const std::exception& error) {
        std::exception_ptr callbackFailure;
        try {
            if(!onError.isUndefined())onError.call(self,{JSValue(error.what())});
        } catch (...) { callbackFailure=std::current_exception(); }
        Cache.remove(key);
        manager.itemError(url);
        manager.itemEnd(url);
        if(callbackFailure)std::rethrow_exception(callbackFailure);
        throw;
    }
    Cache.add(key,created);
    if(!onLoad.isUndefined())onLoad.call(self,{created});
    manager.itemEnd(url);
    return created;
}
