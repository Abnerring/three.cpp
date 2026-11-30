#include "constants.h"
#include "nodes/accessors/StorageTexture3DNode.h"
#include "nodes/tsl/TSLBase.h"
#include "renderers/common/Storage3DTexture.h"
#include "renderers/common/StorageArrayTexture.h"
#include "textures/Texture.h"

#include <iostream>

namespace {
using Args = std::vector<JSValue>;

void own(JSValue object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(key, descriptor);
}

JSValue describeTexture(const JSValue& constructor) {
    auto texture = constructor.construct();
    const auto image = texture.get("image");
    auto defaults = JSValue::object();
    for (const char* key : {"width", "height", "depth"}) own(defaults, key, image.get(key));
    for (const char* key : {"isStorageTexture", "isArrayTexture", "is3DTexture", "wrapR", "magFilter", "minFilter",
                            "mipmapsAutoUpdate", "generateMipmaps", "flipY"}) own(defaults, key, texture.get(key));

    auto result = JSValue::object();
    own(result, "defaults", defaults);
    own(result, "directTextureSubclass", constructor.getPrototype().strictEquals(nativeTextureConstructor()));
    own(result, "constructorLength", constructor.get("length"));
    own(result, "setSizeLength", texture.get("setSize").get("length"));

    auto resizes = JSValue::array();
    const auto onDispose = JSValue::function([](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto image = self.get("image");
        auto entry = JSValue::object();
        for (const char* key : {"width", "height", "depth"}) own(entry, key, image.get(key));
        own(entry, "targetMatches", args.front().get("target").strictEquals(self));
        captures[0].get("push").call(captures[0], {entry});
        return {};
    }, {resizes});
    texture.get("addEventListener").call(texture, {"dispose", onDispose});
    for (const auto& dimensions : {Args{1, 1, 1}, {4, 5, 6}, {4, 5, 6}, {4, 5, 7}}) {
        texture.get("setSize").call(texture, dimensions);
    }
    own(result, "resizes", resizes);
    own(result, "imageUnchanged", texture.get("image").strictEquals(image));
    own(result, "version", texture.get("version"));

    if (texture.get("is3DTexture").strictEquals(true)) texture.set("wrapR", RepeatWrapping);
    const auto clone = texture.get("clone").call(texture);
    own(result, "cloneSameClass", clone.instanceOf(constructor));
    own(result, "cloneSharesImage", clone.get("image").strictEquals(image));
    own(result, "cloneWrapR", clone.get("wrapR"));
    return result;
}

JSValue describe(const JSValue& node) {
    auto result = JSValue::object();
    own(result, "type", node.get("type"));
    own(result, "isStorageTextureNode", node.get("isStorageTextureNode"));
    own(result, "isStorageTexture3DNode", node.get("isStorageTexture3DNode"));
    own(result, "inputType", node.get("getInputType").call(node));
    own(result, "access", node.get("access"));
    own(result, "mipLevel", node.get("mipLevel"));
    own(result, "updateMatrix", node.get("updateMatrix"));
    own(result, "sampler", node.get("getSampler").call(node));
    own(result, "uvNodeType", node.get("uvNode").get("type"));
    own(result, "storeNodeType", node.get("storeNode").get("type"));
    const auto defaultUV = node.get("getDefaultUV").call(node);
    own(result, "defaultUVType", defaultUV.get("type"));
    return result;
}
} // namespace

int main() {
    try {
        nativeStorageTexture3DNodeModule();
        const Storage3DTexture texture(2, 3, 4);
        const auto uv = nativeTSLBaseBinding("vec3").call({}, {1, 2, 3});
        const auto value = nativeTSLBaseBinding("vec4").call({}, {1, 0, 0, 1});
        const auto node = nativeStorageTexture3DNodeBinding("storageTexture3D").call({}, {texture, uv, value});
        auto result = JSValue::object();
        own(result, "node", describe(node));
        own(result, "storage3DTexture", describeTexture(Storage3DTexture::constructor()));
        own(result, "storageArrayTexture", describeTexture(StorageArrayTexture::constructor()));
        std::cout << result.toJSON()->dump();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
