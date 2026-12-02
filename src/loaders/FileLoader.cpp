#include "loaders/FileLoader.h"
#include "loaders/Cache.h"
#include "loaders/LoadingManager.h"
#include "loaders/NativeBlobURL.h"
#include "core/JSValue.h"
#include "core/JSPromise.h"
#include "core/JSParseInt.h"
#include <cctype>
#include <cmath>
#include <string>

namespace {
using Args=std::vector<JSValue>;
JSValue arg(const Args& args,std::size_t index){return index<args.size()?args[index]:JSValue{};}
JSValue& transportSlot(){static thread_local JSValue value;return value;}
JSValue& loadingMap(){static thread_local JSValue value=JSValue::object();return value;}
JSValue header(const JSValue& response,const char* name){
    const auto headers=response.get("headers");
    if(headers.isUndefined() || headers.isNull())return {};
    const auto getter=headers.get("get");
    if(getter.isUndefined())return {};
    return getter.call(headers,{JSValue(name)});
}
std::optional<Uint8Array> binaryBody(const JSValue& body) {
    if (body.isHostObject("three.ArrayBuffer")) return Uint8Array(arrayBuffer(body));
    const auto array = NativeArray_detail::unwrap(body);
    if (const auto* bytes = std::get_if<Uint8Array>(&array.storage())) return *bytes;
    return std::nullopt;
}
JSValue responseBody(const JSValue& response,const std::string& responseType,const std::string& mimeType){
    const auto body=response.get("body");
    const auto bytes = binaryBody(body);
    if (bytes && responseType=="arraybuffer") return nativeArrayBuffer(bytes->slice().buffer);
    const std::string text=bytes ? NativeBlobURL::decodeText(std::vector<std::uint8_t>(bytes->begin(),bytes->end()))
                                 : body.isUndefined()?std::string{}:body.toString();
    if(responseType=="arraybuffer")return JSValue(text);
    if(responseType=="json")return JSValue::fromJSON(text);
    if(responseType=="blob"||responseType=="document")
        throw JSTypeError(std::string("THREE.FileLoader: responseType '")+responseType+"' is not supported natively; use "+FileLoader::RESPONSE_TYPES_SUPPORTED);
    if(mimeType.empty())return JSValue(text);
    const auto charset=mimeType.find("charset=");
    if(charset!=std::string::npos){
        std::string label=mimeType.substr(charset+8);
        while(!label.empty()&&(label.back()=='"'||label.back()==';'||label.back()==' '))label.pop_back();
        while(!label.empty()&&label.front()=='"')label.erase(label.begin());
        for(auto& ch:label)ch=char(std::tolower(static_cast<unsigned char>(ch)));
        if(!label.empty()&&label!="utf-8"&&label!="utf8")
            throw JSTypeError("THREE.FileLoader: only utf-8 decoding is available natively, got '"+label+"'");
    }
    return JSValue(text);
}
JSValue fileLoad(const JSValue& selfValue,const Args& args){
    JSValue self=selfValue;
    JSValue url=arg(args,0);
    if(url.isUndefined())url=JSValue("");
    const auto path=self.get("path");
    if(!path.isUndefined())url=JSValue(path.toString()+url.toString());
    auto manager=LoadingManager::fromObject(self.get("manager"));
    url=manager.resolveURL(url);
    const std::string urlText=url.toString();
    const JSValue key(std::string("file:")+urlText);
    const auto cached=Cache.get(key);
    if(!cached.isUndefined()){
        manager.itemStart(url);
        const auto onLoad=arg(args,1);
        if(!onLoad.isUndefined())onLoad.call(self,{cached});
        manager.itemEnd(url);
        return {};
    }
    auto& loading=loadingMap();
    auto callbacks = loading.get(urlText);
    const bool duplicate = !callbacks.isUndefined();
    if (!duplicate) callbacks = JSValue::array();
    auto callback = JSValue::object();
    callback.set("onLoad",arg(args,1));
    callback.set("onProgress",arg(args,2));
    callback.set("onError",arg(args,3));
    callbacks.set(callbacks.length(),callback);
    if (duplicate) return {};
    loading.set(urlText,callbacks);
    const auto transport=transportSlot();
    const bool objectURL = NativeBlobURL::recognizes(urlText);
    auto request=JSValue::object();
    request.set("url",url);
    request.set("method","GET");
    request.set("headers",self.get("requestHeader"));
    request.set("credentials",self.get("withCredentials").toBoolean()?JSValue("include"):JSValue("same-origin"));
    auto signal=JSValue::object();
    signal.set("aborted",false);
    request.set("signal",signal);
    manager.itemStart(url);
    JSValue data;
    try {
        if (transport.isUndefined() && !objectURL)
            throw JSTypeError("THREE.FileLoader: no transport is configured; call FileLoader::setTransport before loading "+urlText);
        const auto mimeType=self.get("mimeType").toString();
        const auto responseType=self.get("responseType").toString();
        auto response=JSValue::object();
        if (objectURL) {
            try {
                response.set("body",NativeBlobURL::read(url));
                response.set("status",200);
            } catch (const JSTypeError&) {
                response.set("status",404);
                response.set("statusText","Object URL has been revoked");
            }
        } else {
            response=transport.call(self,{request});
        }
        const double status=response.get("status").toNumber();
        if(status!=200&&status!=0){
            // Upstream reports response.url rather than the requested url, so a redirected response
            // names its final location in the message.
            const auto responseUrl = response.get("url");
            const std::string reportedUrl = responseUrl.isUndefined() ? urlText : responseUrl.toString();
            throw JSTypeError("fetch for \""+reportedUrl+"\" responded with "+std::to_string(int(status))+": "+response.get("statusText").toString());
        }
        // A status of 0 is treated as success like upstream; the upstream console warning for it is
        // deliberately not reproduced because no console exists natively (see the header note).
        {
            auto contentLength = header(response, "X-File-Size");
            if (!contentLength.toBoolean()) contentLength = header(response, "Content-Length");
            const auto body=response.get("body");
            const auto bytes=binaryBody(body);
            const double loaded=bytes ? double(bytes->size()) : double(body.isUndefined()?0:body.toString().size());
            const double total = objectURL ? loaded : contentLength.toBoolean()
                ? nativeParseIntFunction().call({}, {contentLength}).toNumber() : 0;
            JSValue event;
            for (std::size_t i = 0, count = callbacks.length(); i < count; ++i) {
                auto current = callbacks.get(i);
                const auto onProgress = current.get("onProgress");
                if (!onProgress.toBoolean()) continue;
                if (event.isUndefined()) {
                    // ProgressEventInit.total is a finite Web IDL double. A transfer with no
                    // progress subscribers doesn't need to construct a native event.
                    if (!std::isfinite(total)) throw JSTypeError("ProgressEvent: total must be a finite double");
                    event = JSValue::object();
                    event.set("type", "progress");
                    event.set("lengthComputable", total != 0);
                    event.set("loaded", loaded);
                    event.set("total", total);
                }
                onProgress.call(current, {event});
            }
        }
        data=responseBody(response,responseType,mimeType);
    } catch (...) {
        const auto failure = std::current_exception();
        loading.set(urlText,JSValue{});
        bool reported = false;
        try {
            const auto reason = nativeExceptionValue(failure);
            for (std::size_t i = 0, count = callbacks.length(); i < count; ++i) {
                auto current = callbacks.get(i);
                if (current.get("onError").toBoolean()) {
                    reported = true;
                    current.get("onError").call(current,{reason});
                }
            }
            manager.itemError(url);
        } catch (...) { manager.itemEnd(url); throw; }
        manager.itemEnd(url);
        if (!reported) std::rethrow_exception(failure);
        return {};
    }
    Cache.add(key,data);
    loading.set(urlText,JSValue{});
    try {
        for (std::size_t i = 0, count = callbacks.length(); i < count; ++i) {
            auto current = callbacks.get(i);
            if (current.get("onLoad").toBoolean()) current.get("onLoad").call(current,{data});
        }
    } catch (...) {
        try { manager.itemError(url); } catch (...) { manager.itemEnd(url); throw; }
        manager.itemEnd(url);
        throw;
    }
    manager.itemEnd(url);
    return {};
}
JSValue method(const JSValue& receiverValue,const Args& args,const Args& captures){
    JSValue receiver=receiverValue;
    const auto name=captures[0].string();
    if(name=="load")return fileLoad(receiver,args);
    if(name=="abort"){
        auto controller=receiver.get("_abortController");
        if(!controller.isUndefined())controller.set("aborted",true);
        return receiver;
    }
    receiver.set(name=="setResponseType"?"responseType":"mimeType",arg(args,0));
    return receiver;
}
}
void FileLoader::setTransport(JSValue value){transportSlot()=std::move(value);}
JSValue FileLoader::transport(){return transportSlot();}
JSValue FileLoader::prototype() {
    static thread_local JSWeakValue cached;
    if(const auto value=cached.lock();value&&value->isObject())return *value;
    static thread_local bool initializing=false;
    JSModuleInitializationScope scope(initializing,"FileLoader prototype");
    auto value=[] {
        auto constructor=JSValue::constructor([](const JSValue& selfValue,const Args& args,const Args&)->JSValue{
            JSValue self=selfValue;
            initialize(self,arg(args,0));
            self.set("mimeType","");
            self.set("responseType","");
            auto controller=JSValue::object();
            controller.set("aborted",false);
            self.set("_abortController",controller);
            return {};
        },{},"FileLoader",1);
        constructor.setPrototype(nativeLoaderConstructor());
        auto result=constructor.get("prototype");
        result.setPrototype(Loader::prototype());
        for(const auto& [name,arity]:std::initializer_list<std::pair<const char*,unsigned>>{
                {"load",4},{"setResponseType",1},{"setMimeType",1},{"abort",0}}) {
            JSPropertyDescriptor descriptor;descriptor.configurable=descriptor.writable=true;
            descriptor.value=JSValue::function(method,{name},name,arity);
            result.defineProperty(name,descriptor);
        }
        result.setInternalSlot("FileLoader.constructor",constructor);
        constructor.retainForHeapLifetime();
        return result;
    }();
    cached=JSWeakValue(value);
    return value;
}
JSValue nativeFileLoaderConstructor(){return FileLoader::prototype().getInternalSlot("FileLoader.constructor");}
FileLoader::FileLoader(JSValue manager):Loader(JSValue::object(prototype()),Existing{}){initialize(object_,manager);object_.set("mimeType","");object_.set("responseType","");auto controller=JSValue::object();controller.set("aborted",false);object_.set("_abortController",controller);}
FileLoader& FileLoader::setResponseType(JSValue value){object_.get("setResponseType").call(object_,{value});return *this;}
FileLoader& FileLoader::setMimeType(JSValue value){object_.get("setMimeType").call(object_,{value});return *this;}
FileLoader& FileLoader::abort(){object_.get("abort").call(object_);return *this;}
JSValue FileLoader::load(JSValue url,JSValue onLoad,JSValue onProgress,JSValue onError){return object_.get("load").call(object_,{url,onLoad,onProgress,onError});}
