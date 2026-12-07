#include "loaders/DataTextureLoader.h"
#include "core/NativeArray.h"
#include "core/JSPromise.h"
#include "utils.h"
#include "loaders/FileLoader.h"
#include "textures/TextureRuntime.h"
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
Texture::Mipmaps readMipmaps(const JSValue& mipmaps) {
    if (mipmaps.isNull()) return {};
    if (mipmaps.type() != JSValue::Type::Array)
        throw JSTypeError("DataTextureLoader: native mipmaps must be an array");
    auto images = std::make_shared<std::vector<Texture::Image>>();
    const auto count = mipmaps.length();
    images->reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto mip = mipmaps.get(JSValue(index));
        const auto width = mip.get("width").toNumber();
        const auto height = mip.get("height").toNumber();
        images->push_back(std::make_shared<TextureImage>(pixels(mip.get("data")), width, height));
    }
    return images;
}

std::shared_ptr<TextureSource> synchronizeNumericSource(JSValue managed) {
    if (!managed.isObject()) return {};
    const auto image = managed.get("data");
    auto data = image.isNull() || image.isUndefined() ? nullptr : std::make_shared<TextureImage>(
        pixels(image.get("data")), image.get("width").toNumber(), image.get("height").toNumber(),
        image.get("depth").toNumber());
    auto uuid = managed.get("uuid").toString();
    const auto version = managed.get("version").toNumber();
    const auto dataReady = managed.get("dataReady").toBoolean();

    // Share native sources by object identity, including when a texture switches away and back.
    constexpr auto slot = "three.DataTextureLoader.numericSource";
    constexpr auto tag = "three.TextureSource";
    const auto holder = managed.getInternalSlot(slot);
    auto source = holder.isHostObject(tag)
        ? std::static_pointer_cast<TextureSource>(holder.hostPayload(tag)) : std::make_shared<TextureSource>();
    if (holder.isUndefined()) managed.setInternalSlot(slot, JSValue::hostObject(source, source.get(), tag));
    source->data = std::move(data);
    source->uuid = std::move(uuid);
    source->version = version;
    source->dataReady = dataReady;
    return source;
}
void synchronizeNumericTexture(Texture& texture, const JSValue& managed) {
    const auto source = managed.get("source");
    const auto mipmaps = readMipmaps(managed.get("mipmaps"));
    auto values = JSValue::object(nullptr);
    for (const auto* name : {"uuid", "name", "mapping", "channel", "wrapS", "wrapT", "magFilter",
                            "minFilter", "anisotropy", "format", "internalFormat", "type", "offset",
                            "repeat", "center", "rotation", "matrixAutoUpdate", "matrix", "flipY",
                            "unpackAlignment", "generateMipmaps", "mipmapsAutoUpdate", "premultiplyAlpha",
                            "colorSpace", "normalized", "userData", "version", "pmremVersion"}) {
        values.set(name, managed.get(name));
    }
    texture.setValues(values);
    texture.source = synchronizeNumericSource(source);
    texture.mipmaps = mipmaps;
}
constexpr auto numericDisposalsSlot = "three.DataTexture.numericDisposals";

std::shared_ptr<EventDispatcher> existingNumericDisposals(const JSValue& texture) {
    const auto holder = texture.getInternalSlot(numericDisposalsSlot);
    if (!holder.isHostObject(numericDisposalsSlot)) return {};
    return std::static_pointer_cast<EventDispatcher>(holder.hostPayload(numericDisposalsSlot));
}

class NumericDataTexture final : public DataTexture {
public:
    explicit NumericDataTexture(const JSValue& managed) : managed_(managed) {}

    const JSValue& publicValue() const { return managed_; }
    void synchronize() { synchronizeNumericTexture(*this, managed_); }

    void disposeFromPublic() {
        struct RestoreForwarding {
            bool& forwarding;
            bool previous;
            ~RestoreForwarding() { forwarding = previous; }
        } restore{forwardingPublicDispose_, forwardingPublicDispose_};
        forwardingPublicDispose_ = true;
        dispose();
    }

    void notifyNativeDisposal() const {
        if (forwardingPublicDispose_) return;
        if (const auto dispatcher = existingNumericDisposals(managed_)) {
            dispatcher->dispatchEvent(Event{"dispose"});
        }
    }

private:
    JSValue managed_;
    bool forwardingPublicDispose_ = false;
};

struct DataTextureAdapterState {
    // Typed materials keep the managed texture alive, so its link to the adapter must be weak.
    std::weak_ptr<NumericDataTexture> adapter;
};

constexpr auto adapterStateTag = "three.DataTexture.adapterState";
std::shared_ptr<DataTextureAdapterState> adapterState(const JSValue& holder) {
    if (!holder.isHostObject(adapterStateTag)) return {};
    return std::static_pointer_cast<DataTextureAdapterState>(holder.hostPayload(adapterStateTag));
}

void applyPublicTexData(JSValue texture, const JSValue& texData) {
    const auto defined = [&](const char* name) { return !texData.get(name).isUndefined(); };
    if (defined("image")) {
        texture.set("image", texData.get("image"));
    } else if (defined("data")) {
        texture.get("image").set("width", texData.get("width"));
        texture.get("image").set("height", texData.get("height"));
        texture.get("image").set("data", texData.get("data"));
    }

    for (const auto& [name, fallback] : std::initializer_list<std::pair<const char*, double>>{
             {"wrapS", ClampToEdgeWrapping}, {"wrapT", ClampToEdgeWrapping},
             {"magFilter", LinearFilter}, {"minFilter", LinearFilter}, {"anisotropy", 1}}) {
        texture.set(name, defined(name) ? texData.get(name) : JSValue(fallback));
    }
    for (const auto* name : {"colorSpace", "flipY", "format", "type"}) {
        if (defined(name)) texture.set(name, texData.get(name));
    }
    if (defined("mipmaps")) {
        texture.set("mipmaps", texData.get("mipmaps"));
        texture.set("minFilter", LinearMipmapLinearFilter);
    }
    if (texData.get("mipmapCount").strictEquals(1)) texture.set("minFilter", LinearFilter);
    if (defined("generateMipmaps")) texture.set("generateMipmaps", texData.get("generateMipmaps"));
    texture.set("needsUpdate", true);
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
    const auto mipmaps = texData.get("mipmaps");
    if (!mipmaps.isUndefined()) {
        texture->mipmaps = readMipmaps(mipmaps);
        texture->minFilter = LinearMipmapLinearFilter;
    }
    if (texData.get("mipmapCount").strictEquals(1)) texture->minFilter = LinearFilter;
    if(defined("generateMipmaps"))texture->generateMipmaps=texData.get("generateMipmaps").toBoolean();
    texture->needsUpdate = true;
}
JSValue TextureRuntime::numericDataTextureValue(const Texture& texture) {
    if (const auto* adapter = dynamic_cast<const NumericDataTexture*>(&texture)) return adapter->publicValue();
    return {};
}

std::shared_ptr<EventDispatcher> TextureRuntime::numericDataTextureDisposals(JSValue texture) {
    if (!texture.isObject()) return {};
    const auto holder = texture.getInternalSlot(dataTextureAdapterSlot);
    if (!holder.isNull() && !holder.isHostObject(adapterStateTag)) return {};
    if (const auto existing = existingNumericDisposals(texture)) return existing;

    // The public object owns the dispatcher across adapter lifetimes.
    const auto dispatcher = std::make_shared<EventDispatcher>();
    texture.setInternalSlot(numericDisposalsSlot,
                            JSValue::hostObject(dispatcher, dispatcher.get(), numericDisposalsSlot));
    return dispatcher;
}

void TextureRuntime::refreshNumericDataTextureForUpload(Texture& texture) {
    if (auto* adapter = dynamic_cast<NumericDataTexture*>(&texture)) adapter->synchronize();
}

std::shared_ptr<Texture> DataTextureLoader::numericTexture(JSValue texture) {
    if (!texture.isObject()) return {};
    const auto holder = texture.getInternalSlot(TextureRuntime::dataTextureAdapterSlot);
    const auto state = adapterState(holder);
    if (!state && !holder.isNull()) return {};
    if (state) {
        if (const auto existing = state->adapter.lock()) return existing;
    }

    auto adapter = std::make_shared<NumericDataTexture>(texture);
    adapter->synchronize();
    adapter->addEventListener("dispose", [weak = std::weak_ptr<NumericDataTexture>(adapter)](Event&) {
        if (const auto current = weak.lock()) current->notifyNativeDisposal();
    });
    if (state) {
        state->adapter = adapter;
        return adapter;
    }

    const auto newState = std::make_shared<DataTextureAdapterState>();
    newState->adapter = adapter;
    const auto stateHolder = JSValue::hostObject(newState, newState.get(), adapterStateTag);
    const auto dispose = JSValue::function(
        [](const JSValue&, const Args&, const Args& captures) -> JSValue {
            if (const auto current = adapterState(captures[0])->adapter.lock()) {
                try {
                    current->synchronize();
                } catch (const JSTypeError&) {
                    // Release the old GPU resource even if the new upload data is invalid.
                    current->source.reset();
                }
                current->disposeFromPublic();
            }
            return {};
        }, {stateHolder});
    texture.get("addEventListener").call(texture, {"dispose", dispose});
    TextureRuntime::setNeedsUpdateObserver(texture, JSValue::function(
        [](const JSValue&, const Args&, const Args& captures) -> JSValue {
            if (const auto current = adapterState(captures[0])->adapter.lock()) current->synchronize();
            return {};
        }, {stateHolder}));
    texture.setInternalSlot(TextureRuntime::dataTextureAdapterSlot, stateHolder);
    return adapter;
}
JSValue DataTextureLoader::createDataTexture(JSValue buffer) {
    auto texture = nativeDataTextureConstructor().construct();
    object_.get("_applyTexData").call(object_, {texture, parse(buffer)});
    return texture;
}
JSValue DataTextureLoader::load(JSValue url,JSValue onLoad,JSValue onProgress,JSValue onError){
    const auto texture = nativeDataTextureConstructor().construct();
    const auto parserOwner = std::make_shared<ParserOwner>(ParserOwner{this, lifetime_});
    const auto parser = JSValue::hostObject(parserOwner, parserOwner.get(), parserTag);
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
        const auto& scope = captures[0];
        const auto& loadedTexture = captures[2];
        scope.get("_applyTexData").call(scope, {loadedTexture, data});
        // A typed material may already hold the placeholder, and an override may omit needsUpdate.
        if (const auto state = adapterState(loadedTexture.getInternalSlot(TextureRuntime::dataTextureAdapterSlot))) {
            if (const auto adapter = state->adapter.lock()) adapter->synchronize();
        }
        if (captures[3].toBoolean()) captures[3].call({}, {loadedTexture, data});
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
        for(const auto& [name,arity]:std::initializer_list<std::pair<const char*,unsigned>>{{"load",4},{"createDataTexture",1},{"_applyTexData",2}}) {
            JSPropertyDescriptor descriptor;descriptor.configurable=descriptor.writable=true;
            descriptor.value=JSValue::function([](const JSValue& receiver,const Args& args,const Args& captures)->JSValue{
                if (captures[0].string() == "_applyTexData") {
                    applyPublicTexData(arg(args, 0), arg(args, 1));
                    return {};
                }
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
