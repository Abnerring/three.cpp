#include "constants.h"
#include "nodes/core/ContextNode.h"
#include "nodes/core/MRTNode.h"
#include "nodes/display/ScreenNode.h"
#include "nodes/math/MathNode.h"
#include "nodes/tsl/TSLCore.h"
#include "renderers/common/BlendMode.h"
#include "renderers/webgpu/nodes/WGSLNodeBuilder.h"
#include "textures/Texture.h"

#include <iostream>
#include <string_view>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}

JSValue attachment(const char* name) {
    auto texture = nativeTextureConstructor().construct();
    texture.set("name", name);
    return texture;
}

JSValue describeBlendMode() {
    const auto constructor = nativeBlendModeConstructor();
    const auto defaults = constructor.construct();
    auto custom = constructor.construct({CustomBlending});
    custom.set("blendSrc", OneFactor);
    custom.set("blendDst", ZeroFactor);
    custom.set("blendEquation", ReverseSubtractEquation);
    custom.set("blendSrcAlpha", SrcAlphaFactor);
    custom.set("blendDstAlpha", DstAlphaFactor);
    custom.set("blendEquationAlpha", MaxEquation);
    custom.set("premultiplyAlpha", true);
    const auto copyTarget = constructor.construct();
    const auto copied = call(copyTarget, "copy", {custom});
    const auto cloned = call(custom, "clone");
    custom.set("blendDst", OneFactor);

    const auto factory = nativeMRTNodeBinding("mrt");
    const auto left = factory.call({}, {JSValue::object()});
    const auto right = factory.call({}, {JSValue::object()});
    const auto output = call(left, "getBlendMode", {"output"});
    const auto fallback = call(left, "getBlendMode", {"normal"});
    call(left, "setBlendMode", {"normal", copied});
    call(right, "setBlendMode", {"normal", custom});
    const auto merged = call(left, "merge", {right});

    auto result = JSValue::object();
    const auto prototype = constructor.get("prototype");
    result.set("defaults", defaults);
    result.set("copied", copied);
    result.set("cloned", cloned);
    result.set("copyReturnsReceiver", copied.strictEquals(copyTarget));
    result.set("cloneIsIndependent", !cloned.strictEquals(custom) && cloned.getPrototype().strictEquals(prototype));
    result.set("output", output);
    result.set("fallback", fallback);
    result.set("sharedDefaults", output.strictEquals(call(right, "getBlendMode", {"output"})) &&
        fallback.strictEquals(call(right, "getBlendMode", {"unused"})));
    result.set("defaultsAreBlendModes", output.getPrototype().strictEquals(prototype) &&
        fallback.getPrototype().strictEquals(prototype));
    result.set("mergedUsesRight", call(merged, "getBlendMode", {"normal"}).strictEquals(custom));
    return result;
}

std::string buildFragment() {
    const auto vec4 = nativeTSLCoreBinding("vec4");
    auto outputs = JSValue::object();
    outputs.set("normal", vec4.call({}, {0, 1, 0, 1}));
    outputs.set("unused", vec4.call({}, {1, 1, 1, 1}));
    outputs.set("output", vec4.call({}, {1, 0, 0, 1}));
    const auto coordinate = nativeScreenNodeBinding("screenCoordinate");
    outputs.set("gradient", vec4.call({}, {
        nativeMathNodeBinding("dFdx").call({}, {coordinate.get("x")}),
        nativeMathNodeBinding("dFdy").call({}, {coordinate.get("y")}), 0, 1}));
    auto overrides = JSValue::object();
    overrides.set("normal", vec4.call({}, {0, 0, 1, 1}));
    const auto mrt = nativeMRTNodeBinding("mrt");
    const auto merged = call(mrt.call({}, {outputs}), "merge", {mrt.call({}, {overrides})});

    auto material = JSValue::object();
    material.set("build", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto builder = args[0];
        call(builder, "addFlow", {"vertex", nativeTSLCoreBinding("vec4").call({}, {0, 0, 0, 1})});
        call(builder, "addStack");
        auto stack = builder.get("stack");
        stack.set("outputNode", captures[0]);
        call(builder, "addFlow", {"fragment", call(builder, "removeStack")});
        return {};
    }, {merged}));
    auto object = JSValue::object();
    object.set("geometry", JSValue::object());
    object.set("material", material);

    auto textures = JSValue::array();
    call(textures, "push", {attachment("output"), attachment("normal"), attachment("gradient")});
    auto target = JSValue::object();
    target.set("textures", textures);
    auto renderer = JSValue::object();
    renderer.set("coordinateSystem", WebGPUCoordinateSystem);
    renderer.set("contextNode", nativeContextNodeBinding("context").call());
    auto debug = JSValue::object();
    debug.set("diagnostics", JSValue::object());
    renderer.set("debug", debug);
    auto library = JSValue::object();
    library.set("fromMaterial", JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
        return args[0];
    }));
    renderer.set("library", library);
    renderer.set("getRenderTarget", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        return captures[0];
    }, {target}));
    return buildWGSLGraphicsProgram(object, renderer, nullptr, nullptr).fragmentSource;
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--blend-mode")
            std::cout << describeBlendMode().toJSON()->dump();
        else
            std::cout << buildFragment();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
