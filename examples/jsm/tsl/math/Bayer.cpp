#include "tsl/math/Bayer.h"

#include "loaders/ImageBitmapLoader.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "textures/Texture.h"

namespace {
using namespace TSLFunctionRuntime;
#include "BayerSources.inc"

JSValue sample(const JSValue&, const Args& args, const Args& captures) {
    const auto uv = first(arg(args, 0));
    auto state = captures[0];
    auto texture = state.get("texture");
    if (texture.isNull()) {
        texture = nativeTextureConstructor().construct();
        state.set("texture", texture);
        const auto loader = ImageBitmapLoader::prototype().get("constructor").construct();
        auto options = JSValue::object();
        own(options, "imageOrientation", "flipY");
        own(options, "premultiplyAlpha", "none");
        invoke(loader, "setOptions")({options});
        const auto loaded = JSValue::function([](const JSValue&, const Args& result, const Args& captures) {
            auto target = captures[0];
            target.set("image", arg(result, 0));
            target.set("flipY", false);
            target.set("needsUpdate", true);
            return JSValue{};
        }, {texture}, "", 1);
        invoke(loader, "load")({bitmapURI, loaded});
    }
    const auto pixel = nativeTSLBaseBinding("ivec2").call({}, {uv});
    const auto wrapped = invoke(pixel, "mod")({nativeTSLBaseBinding("int").call({}, {16})});
    return nativeTextureNodeBinding("textureLoad").call({}, {texture, wrapped});
}

JSValue dither(const JSValue&, const Args& args, const Args& captures) {
    const auto& tsl = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto color = nextParameter(inputs);
    const auto steps = nextParameter(inputs, [&] { return tsl.get("float").call({}, {32}); });
    if (!inputs.done) closeJSIterator(inputs);
    const auto screenPos = invoke(captures[1], "mul")({captures[2]});
    const auto floor = tsl.get("floor"), mod = tsl.get("mod");
    const auto position = [&](const char* component) {
        return mod.call({}, {floor.call({}, {screenPos.get(component)}), tsl.get("float").call({}, {4})});
    };
    const auto x = position("x"), y = position("y");
    const auto column = floor.call({}, {invoke(x, "add")({1})});
    const auto row = floor.call({}, {invoke(y, "add")({1})});
    const auto pattern = invoke(invoke(column, "mul")({row}), "mul")({17});
    const auto value = mod.call({}, {pattern, 16});
    const auto bayer = invoke(invoke(value, "div")({16}), "sub")({0.5});
    const auto offset = invoke(bayer, "div")({steps});
    return tsl.get("vec3").call({}, {invoke(color.get("r"), "add")({offset}),
        invoke(color.get("g"), "add")({offset}), invoke(color.get("b"), "add")({offset})});
}
}

JSValue nativeBayerModule() {
    using namespace TSLFunctionRuntime;
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "Bayer module");
    const auto tsl = nativeTSLBase();
    auto state = JSValue::object(nullptr);
    own(state, "texture", nullptr);
    auto sampleBody = JSValue::function(sample, {state}, "", 1);
    sampleBody.setFunctionSourceText(sampleSource);
    auto ditherBody = JSValue::function(dither, {tsl, nativeScreenNodeBinding("screenUV"),
        nativeScreenNodeBinding("screenSize")}, "", 1);
    ditherBody.setFunctionSourceText(ditherSource);
    auto module = JSValue::object();
    own(module, "bayer16", tsl.get("Fn").call({}, {sampleBody}));
    own(module, "bayerDither", tsl.get("Fn").call({}, {ditherBody}));
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeBayerBinding(const std::string& name) { return nativeBayerModule().get(name); }
