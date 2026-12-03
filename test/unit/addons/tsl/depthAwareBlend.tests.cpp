#include "catch.hpp"

#include "nodes/accessors/TextureNode.h"
#include "nodes/core/StackNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "textures/Texture.h"
#include "tsl/display/depthAwareBlend.h"

namespace {
using namespace TSLFunctionRuntime;

struct StackScope {
    JSValue previous = nativeGetCurrentStack();
    JSValue current = nativeStackNodeConstructor().construct();
    StackScope() { nativeSetCurrentStack(current); }
    ~StackScope() { nativeSetCurrentStack(previous); }
};

JSValue expression(JSValue node) {
    while (node.isObject() && node.get("isVarNode").toBoolean())
        node = node.get("node");
    return node;
}
} // namespace

TEST_CASE(
    "Depth-aware blending samples the original base UV and uses only the effect's red channel",
    "[depth-aware-blend]") {
    StackScope active;
    const auto texture = nativeTextureNodeBinding("texture");
    const auto uv = nativeTSLBaseBinding("vec2").call({}, {.3, .4});
    const auto baseTexture = nativeTextureConstructor().construct();
    const auto effectTexture = nativeTextureConstructor().construct();
    auto inputs = JSValue::array();
    invoke(inputs,
           "push")({texture.call({}, {baseTexture, uv}), texture.call({}, {effectTexture}),
                    texture.call({}, {nativeTextureConstructor().construct()}), JSValue::object()});
    JSValue tint;
    SECTION("Defaults") {}
    SECTION("Explicit color and zero edge strength") {
        tint = nativeTSLBaseBinding("vec3").call({}, {.1, .2, .3});
        auto options = JSValue::object();
        options.set("blendColor", tint);
        options.set("edgeStrength", 0);
        invoke(inputs, "push")({options});
    }

    const auto shader = nativeDepthAwareBlendBinding("depthAwareBlend").get("shaderNode");
    const auto output = expression(shader.get("jsFunc").call({}, {inputs}));
    REQUIRE(output.get("convertTo").strictEquals("vec4"));
    const auto mix = expression(output.get("node"));
    REQUIRE(mix.get("method").strictEquals("mix"));
    REQUIRE(mix.get("aNode").get("value").sameValue(baseTexture));
    REQUIRE(mix.get("aNode").get("uvNode").sameValue(uv));
    const auto sampled = mix.get("cNode");
    REQUIRE(sampled.get("components").strictEquals("x"));
    REQUIRE(sampled.get("node").get("value").sameValue(effectTexture));
    const auto selectedUv = sampled.get("node").get("uvNode");
    REQUIRE(selectedUv.get("elseNode").sameValue(uv));
    const auto shifted = expression(selectedUv.get("ifNode"));
    REQUIRE(shifted.get("op").strictEquals("+"));
    REQUIRE(shifted.get("aNode").sameValue(uv));
    const auto strength = expression(expression(shifted.get("bNode")).get("aNode"));
    REQUIRE(strength.get("value").strictEquals(tint.isUndefined() ? 2 : 0));
    const auto rgba = expression(mix.get("bNode")).get("nodes");
    REQUIRE(expression(rgba.get("1")).get("value").strictEquals(1));
    if (tint.isUndefined()) {
        const auto color = expression(rgba.get("0")).get("value");
        for (const auto* channel : {"r", "g", "b"})
            REQUIRE(color.get(channel).strictEquals(1));
    } else {
        REQUIRE(rgba.get("0").sameValue(tint));
    }
    const auto statements = active.current.get("nodes");
    unsigned loops = 0;
    for (unsigned i = 0; i < statements.length(); ++i) {
        const auto statement = statements.get(JSValue(i));
        if (statement.get("isLoopNode").toBoolean() || statement.hasOwn("params")) {
            REQUIRE(expression(statement.get("params").get("0")).get("value").strictEquals(8));
            ++loops;
        }
    }
    REQUIRE(loops == 1);
}
