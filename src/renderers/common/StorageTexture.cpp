#include "renderers/common/StorageTexture.h"

#include "constants.h"
#include "core/JSModuleObject.h"
#include "renderers/common/StorageTextureSource.inc"
#include "textures/Texture.h"

namespace {
using Args = std::vector<JSValue>;

JSValue argument(const Args& args, std::size_t index, const JSValue& fallback = {}) {
    return index < args.size() && !args[index].isUndefined() ? args[index] : fallback;
}

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = captures[0].get("constructor").getPrototype().construct({}, target);
    auto image = JSValue::object();
    image.set("width", argument(args, 0, 1));
    image.set("height", argument(args, 1, 1));
    self.set("image", image);
    self.set("magFilter", LinearFilter);
    self.set("minFilter", LinearFilter);
    self.set("isStorageTexture", true);
    return self;
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    const auto width = argument(args, 0);
    const auto height = argument(args, 1);
    if (!self.get("image").get("width").strictEquals(width) ||
        !self.get("image").get("height").strictEquals(height)) {
        self.get("image").set("width", width);
        self.get("image").set("height", height);
        self.get("dispose").call(self);
    }
    return {};
}
} // namespace

JSValue nativeStorageTextureModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "StorageTexture");

    const auto base = nativeTextureConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {holder}, "StorageTexture", 0);
    constructor.setFunctionSourceText(StorageTextureSource::StorageTexture);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    JSPropertyDescriptor method;
    auto resize = JSValue::function(setSize, {}, "setSize", 2);
    resize.setFunctionSourceText(StorageTextureSource::setSize);
    method.value = resize;
    method.writable = method.configurable = true;
    prototype.defineProperty("setSize", method);

    auto module = JSValue::object();
    module.set("default", constructor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeStorageTextureBinding(const std::string& name) {
    return nativeStorageTextureModule().get(name);
}

JSValue nativeStorageTextureConstructor() {
    return nativeStorageTextureBinding("default");
}
