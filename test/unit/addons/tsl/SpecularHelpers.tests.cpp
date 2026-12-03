#include "tsl/utils/SpecularHelpers.h"
#include "catch.hpp"
#include "nodes/core/StackNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;
struct StackScope {
    JSValue previous = nativeGetCurrentStack();
    JSValue stack = nativeStackNodeConstructor().construct();
    StackScope() { nativeSetCurrentStack(stack); }
    ~StackScope() { nativeSetCurrentStack(previous); }
};
JSValue runBody(const char* name, const Args& values) {
    auto inputs = JSValue::array();
    for (const auto& value : values)
        invoke(inputs, "push")({value});
    return nativeSpecularHelpersBinding(name).get("shaderNode").get("jsFunc").call({}, {inputs});
}
JSValue scalar(double value) {
    return nativeTSLBaseBinding("float").call({}, {value});
}
} // namespace

TEST_CASE("Specular helpers preserve the two PDF squares and their shared numerator",
          "[specular-helpers]") {
    StackScope active;
    const auto a = scalar(.25), b = scalar(.75);
    const auto result = runBody("misPowerHeuristic", {a, b}).get("node");
    const auto firstSquareVar = result.get("aNode"), sum = result.get("bNode").get("node");
    const auto firstSquare = firstSquareVar.get("node"), secondSquare = sum.get("bNode").get("node");
    REQUIRE(result.get("op").strictEquals("/"));
    REQUIRE(sum.get("op").strictEquals("+"));
    REQUIRE(sum.get("aNode").sameValue(firstSquareVar));
    REQUIRE(firstSquare.get("op").strictEquals("*"));
    REQUIRE(firstSquare.get("aNode").sameValue(a));
    REQUIRE(firstSquare.get("bNode").sameValue(a));
    REQUIRE(secondSquare.get("op").strictEquals("*"));
    REQUIRE(secondSquare.get("aNode").sameValue(b));
    REQUIRE(secondSquare.get("bNode").sameValue(b));
    REQUIRE(nativeSpecularHelpersBinding("ENV_RAY_LENGTH").strictEquals(10000));
    REQUIRE(nativeSpecularHelpersBinding("ENV_RAY_LENGTH_THRESHOLD").strictEquals(1000));
}

TEST_CASE("GGX reflection returns a typed six-field structure with positional values",
          "[specular-helpers]") {
    StackScope active;
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto result =
        runBody("ggxReflectionSample", {vec3.call({}, {0, 1, 0}), vec3.call({}, {1, 0, 0}),
                                        scalar(.3), scalar(.8), vec3.call({}, {.2, .5, .9}),
                                        nativeTSLBaseBinding("vec4").call({}, {.3, .7, 0, 0})});
    REQUIRE(result.get("isStructNode").strictEquals(true));
    REQUIRE(result.get("values").keys() ==
            std::vector<std::string>{"reflectDir", "sampleWeight", "pdf", "NdotV", "alpha", "f0"});
    const auto type = result.get("structTypeNode");
    REQUIRE(invoke(type, "getLength")().strictEquals(16));
    REQUIRE(invoke(result, "getMemberType")({nullptr, "sampleWeight"}).strictEquals("vec3"));
    REQUIRE(invoke(result, "getMemberType")({nullptr, "pdf"}).strictEquals("float"));
    REQUIRE(invoke(result, "getMemberType")({nullptr, "f90"}).strictEquals("void"));
    const auto layout = type.get("membersLayout");
    REQUIRE(layout.length() == 6);
    const auto children = invoke(result, "_getChildren")();
    REQUIRE(children.get(JSValue(children.length() - 1)).get("childNode").sameValue(type));

    auto builder = JSValue::object();
    builder.set("getVarFromNode", JSValue::function([](const JSValue&, const Args&, const Args&) {
                    auto v = JSValue::object();
                    v.set("type", "Sample");
                    v.set("name", "value");
                    return v;
                }));
    builder.set("getPropertyName",
                JSValue::function(
                    [](const JSValue&, const Args&, const Args&) -> JSValue { return "sample"; }));
    builder.set("generateStruct",
                JSValue::function(
                    [](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        REQUIRE(args[0].strictEquals("Sample"));
                        REQUIRE(args[1].sameValue(c[0]));
                        REQUIRE(args[2].sameValue(c[1]));
                        return "Sample(...)";
                    },
                    {layout, result.get("values")}));
    builder.set("addLineFlowCode",
                JSValue::function(
                    [](const JSValue&, const Args& args, const Args& c) -> JSValue {
                        REQUIRE(args[0].strictEquals("sample = Sample(...)"));
                        REQUIRE(args[1].sameValue(c[0]));
                        return {};
                    },
                    {result}));
    REQUIRE(invoke(result, "generate")({builder}).strictEquals("value"));
}
