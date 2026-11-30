#include "renderers/common/StorageArrayTexture.h"

#include "constants.h"
#include "core/JSModuleObject.h"
#include "renderers/common/StorageArrayTextureSource.inc"
#include "textures/Texture.h"

namespace {
using Args = std::vector<JSValue>;

constexpr const char* dimensions[] = {"width", "height", "depth"};

JSValue argument(const Args& args, std::size_t index, const JSValue& fallback = {}) {
    return index < args.size() && !args[index].isUndefined() ? args[index] : fallback;
}

JSValue construct(const JSValue& target, const Args& args, const Args& captures) {
    auto self = captures[0].get("constructor").getPrototype().construct({}, target);
    self.set("isArrayTexture", true);
    auto image = JSValue::object();
    JSPropertyDescriptor dimension;
    dimension.writable = dimension.enumerable = dimension.configurable = true;
    for (std::size_t i = 0; i < 3; ++i) {
        dimension.value = argument(args, i, 1);
        image.defineProperty(dimensions[i], dimension);
    }
    self.set("image", image);
    self.set("magFilter", LinearFilter);
    self.set("minFilter", LinearFilter);
    self.set("isStorageTexture", true);
    self.set("mipmapsAutoUpdate", false);
    return self;
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    const auto width = argument(args, 0);
    const auto height = argument(args, 1);
    const auto depth = argument(args, 2);
    if (!self.get("image").get("width").strictEquals(width) ||
        !self.get("image").get("height").strictEquals(height) ||
        !self.get("image").get("depth").strictEquals(depth)) {
        self.get("image").set("width", width);
        self.get("image").set("height", height);
        self.get("image").set("depth", depth);
        self.get("dispose").call(self);
    }
    return {};
}
} // namespace

JSValue nativeStorageArrayTextureModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "StorageArrayTexture");

    const auto base = nativeTextureConstructor();
    auto holder = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {holder}, "StorageArrayTexture", 0);
    constructor.setFunctionSourceText(StorageArrayTextureSource::StorageArrayTexture);
    holder.set("constructor", constructor);
    constructor.setPrototype(base);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));

    JSPropertyDescriptor method;
    method.writable = method.configurable = true;
    auto resize = JSValue::function(setSize, {}, "setSize", 3);
    resize.setFunctionSourceText(StorageArrayTextureSource::setSize);
    method.value = resize;
    prototype.defineProperty("setSize", method);

    auto module = JSValue::object();
    module.set("default", constructor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeStorageArrayTextureBinding(const std::string& name) {
    return nativeStorageArrayTextureModule().get(name);
}

JSValue nativeStorageArrayTextureConstructor() {
    return nativeStorageArrayTextureBinding("default");
}
