#include "constants.h"
#include "nodes/accessors/StorageTextureNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLCore.h"
#include "renderers/common/StorageTexture.h"
#include "textures/Texture.h"

#ifdef THREECPP_HAS_VULKAN
#include "nodes/core/ContextNode.h"
#include "renderers/webgpu/nodes/WGSLNodeBuilder.h"
#endif

#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

void own(JSValue object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.writable = descriptor.enumerable = descriptor.configurable = true;
    object.defineProperty(key, descriptor);
}
JSValue describe(const JSValue& node) {
    auto result = JSValue::object();
    own(result, "type", node.get("type"));
    own(result, "isStorageTextureNode", node.get("isStorageTextureNode"));
    own(result, "access", node.get("access"));
    own(result, "mipLevel", node.get("mipLevel"));
    own(result, "uvNodeType", node.get("uvNode").get("type"));
    own(result, "storeNodeType", node.get("storeNode").get("type"));
    own(result, "inputType", node.get("getInputType").call(node));
    return result;
}

JSValue describeIntegerTexture(int format, int type) {
    const auto constructor = nativeStorageTextureConstructor();
    auto input = constructor.construct({2, 2});
    input.set("format", format);
    input.set("type", type);
    auto result = JSValue::object();
    own(result, "format", format);
    own(result, "type", type);
    const auto inputNode = nativeStorageTextureNodeBinding("storageTexture").call({}, {input});
    own(result, "nodeType", call(inputNode, "generateNodeType"));

#ifdef THREECPP_HAS_VULKAN
    auto output = constructor.construct({2, 2});
    output.set("format", format);
    output.set("type", type);
    const auto tsl = nativeTSLBase();
    const auto fn = call(tsl, "Fn", {JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        const auto tsl = nativeTSLBase();
        const auto xy = call(tsl, "uvec2", {0, 0});
        const auto load = nativeStorageTextureNodeBinding("storageTexture").call({}, {captures[0], xy});
        call(load, "setSampler", {false});
        call(load, "toReadOnly");
        const bool isSigned = captures[0].get("type").strictEquals(IntType);
        const auto bias = call(tsl, isSigned ? "ivec4" : "uvec4", {isSigned ? -3 : 3, 4, 5, 1});
        const auto store = nativeStorageTextureNodeBinding("textureStore").call({}, {captures[1], xy, call(load, "add", {bias})});
        call(store, "toWriteOnly");
        return {};
    }, {input, output})});
    auto workgroup = JSValue::array();
    call(workgroup, "push", {4});
    const auto compute = call(fn.call({}), "compute", {4, workgroup});
    auto renderer = JSValue::object();
    renderer.set("coordinateSystem", WebGPUCoordinateSystem);
    renderer.set("contextNode", nativeContextNodeBinding("context").call());
    auto debug = JSValue::object();
    debug.set("diagnostics", JSValue::object());
    renderer.set("debug", debug);
    own(result, "shader", buildWGSLComputeProgram(compute, renderer).source);
#endif
    return result;
}
}

int main() {
    try {
        nativeStorageTextureNodeModule();
        const auto texture = nativeTextureConstructor().construct();
        const auto uv = nativeTSLCoreBinding("vec2").call({}, {2, 3});
        const auto value = nativeTSLCoreBinding("vec4").call({}, {1, 0, 0, 1});
        const auto node = nativeStorageTextureNodeBinding("storageTexture").call({}, {texture, uv, value});
        auto result = JSValue::object();
        result.set("node", describe(node));
        result.set("readOnly", describe(node.get("toReadOnly").call(node)));
        auto integers = JSValue::array();
        for (const int format : {RedFormat, RGFormat, RGBAFormat, RedIntegerFormat, RGIntegerFormat, RGBAIntegerFormat})
            for (const int type : {IntType, UnsignedIntType})
                call(integers, "push", {describeIntegerTexture(format, type)});
        result.set("integers", integers);
        std::cout << result.toJSON()->dump();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
