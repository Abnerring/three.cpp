// Ported from three.js 11738a9d (see THREEJS-LICENSE).
#include "tsl/utils/SpecularHelpers.h"
#include "nodes/core/StructNode.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/EquirectUV.h"
#include <numbers>

namespace {
using namespace TSLFunctionRuntime;

using Fields = std::initializer_list<std::pair<const char*, const char*>>;
JSValue fields(Fields properties) {
    auto result = JSValue::object();
    for (const auto& [name, type] : properties)
        own(result, name, type);
    return result;
}
#include "SpecularHelpersSources.inc"
JSValue callback(JSValue::NativeFunction body, const Args& captures, const char* source,
                 unsigned arity = 1) {
    auto result = JSValue::function(body, captures, "", arity);
    result.setFunctionSourceText(source);
    return result;
}

JSValue SampleGGXVNDFBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto V = nextParameter(inputs);
    const auto ax = nextParameter(inputs);
    const auto ay = nextParameter(inputs);
    const auto r1 = nextParameter(inputs);
    const auto r2 = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto wiStd = invoke(
        scope.get("normalize")
            .call({}, {scope.get("vec3").call({}, {invoke(ax, "mul")({V.get("x")}),
                                                   invoke(ay, "mul")({V.get("y")}), V.get("z")})}),
        "toVar")({});
    const auto a = invoke(invoke(ax, "min")({ay}), "toVar")({});
    const auto s = invoke(
        invoke(scope.get("float").call({}, {1.0}), "add")({invoke(V.get("xy"), "length")({})}),
        "toVar")({});
    const auto a2 = invoke(invoke(a, "mul")({a}), "toVar")({});
    const auto s2 = invoke(invoke(s, "mul")({s}), "toVar")({});
    const auto k = invoke(
        invoke(invoke(invoke(a2, "oneMinus")({}), "mul")({s2}), "div")(
            {invoke(s2, "add")({invoke(invoke(a2, "mul")({V.get("z")}), "mul")({V.get("z")})})}),
        "toVar")({});
    const auto b = invoke(invoke(wiStd.get("z"), "mul")({k}), "toVar")({});
    const auto phi =
        invoke(invoke(scope.get("float").call({}, {6.283185307179586}), "mul")({r1}), "toVar")({});
    const auto z = invoke(invoke(invoke(invoke(r2, "oneMinus")({}), "mul")(
                                     {invoke(scope.get("float").call({}, {1.0}), "add")({b})}),
                                 "sub")({b}),
                          "toVar")({});
    const auto sinTheta =
        invoke(scope.get("sqrt").call(
                   {}, {scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                                   invoke(scope.get("float").call({}, {1.0}),
                                                          "sub")({invoke(z, "mul")({z})})})}),
               "toVar")({});
    const auto c = invoke(scope.get("vec3").call(
                              {}, {invoke(sinTheta, "mul")({scope.get("cos").call({}, {phi})}),
                                   invoke(sinTheta, "mul")({scope.get("sin").call({}, {phi})}), z}),
                          "toVar")({});
    const auto wmStd = invoke(invoke(c, "add")({wiStd}), "toVar")({});
    const auto Ne = invoke(
        scope.get("normalize")
            .call({},
                  {scope.get("vec3").call(
                      {}, {invoke(ax, "mul")({wmStd.get("x")}), invoke(ay, "mul")({wmStd.get("y")}),
                           scope.get("max").call(
                               {}, {scope.get("float").call({}, {0.0}), wmStd.get("z")})})}),
        "toVar")({});
    return Ne;
}

JSValue D_GTRBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto roughness = nextParameter(inputs);
    const auto NoH = nextParameter(inputs);
    const auto k = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto a2 = invoke(invoke(roughness, "mul")({roughness}), "toVar")({});
    const auto NoH2 = invoke(invoke(NoH, "mul")({NoH}), "toVar")({});
    const auto base = invoke(
        invoke(invoke(NoH2, "mul")({invoke(a2, "sub")({scope.get("float").call({}, {1.0})})}),
               "add")({scope.get("float").call({}, {1.0})}),
        "toVar")({});
    return invoke(
        invoke(a2, "div")({invoke(scope.get("PI"), "mul")({scope.get("pow").call({}, {base, k})})}),
        "toVar")({});
}

JSValue SmithGBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto NDotX = nextParameter(inputs);
    const auto alpha = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto a2 = invoke(invoke(alpha, "mul")({alpha}), "toVar")({});
    const auto NDotX2 = invoke(invoke(NDotX, "mul")({NDotX}), "toVar")({});
    return invoke(invoke(scope.get("float").call({}, {2.0}), "mul")({NDotX}),
                  "div")({invoke(NDotX, "add")({scope.get("sqrt").call(
        {}, {invoke(a2, "add")({invoke(invoke(a2, "oneMinus")({}), "mul")({NDotX2})})})})});
}

JSValue GeometryTermBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto NoL = nextParameter(inputs);
    const auto NoV = nextParameter(inputs);
    const auto alphaG = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto G1v = invoke(scope.get("SmithG").call({}, {NoV, alphaG}), "toVar")({});
    const auto G1l = invoke(scope.get("SmithG").call({}, {NoL, alphaG}), "toVar")({});
    return invoke(invoke(G1v, "mul")({G1l}), "toVar")({});
}

JSValue GGXVNDFPdfBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto NoH = nextParameter(inputs);
    const auto NoV = nextParameter(inputs);
    const auto roughness = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto D =
        invoke(scope.get("D_GTR").call({}, {roughness, NoH, scope.get("float").call({}, {2.0})}),
               "toVar")({});
    const auto a2 = invoke(invoke(roughness, "mul")({roughness}), "toVar")({});
    const auto sinV2 =
        invoke(scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                          invoke(scope.get("float").call({}, {1.0}),
                                                 "sub")({invoke(NoV, "mul")({NoV})})}),
               "toVar")({});
    const auto s = invoke(
        invoke(scope.get("float").call({}, {1.0}), "add")({scope.get("sqrt").call({}, {sinV2})}),
        "toVar")({});
    const auto s2 = invoke(invoke(s, "mul")({s}), "toVar")({});
    const auto k =
        invoke(invoke(invoke(invoke(scope.get("float").call({}, {1.0}), "sub")({a2}), "mul")({s2}),
                      "div")({invoke(s2, "add")({invoke(invoke(a2, "mul")({NoV}), "mul")({NoV})})}),
               "toVar")({});
    const auto t = invoke(scope.get("sqrt").call({}, {invoke(invoke(a2, "mul")({sinV2}),
                                                             "add")({invoke(NoV, "mul")({NoV})})}),
                          "toVar")({});
    return invoke(invoke(D, "div")({scope.get("max").call(
                      {}, {scope.get("float").call({}, {1e-6}),
                           invoke(scope.get("float").call({}, {2.0}),
                                  "mul")({invoke(invoke(k, "mul")({NoV}), "add")({t})})})}),
                  "toVar")({});
}

JSValue F_SchlickBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto f0 = nextParameter(inputs);
    const auto theta = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto oneMinus =
        invoke(invoke(scope.get("float").call({}, {1.0}), "sub")({theta}), "toVar")({});
    const auto oneMinus2 = invoke(invoke(oneMinus, "mul")({oneMinus}), "toVar")({});
    const auto oneMinus5 =
        invoke(invoke(invoke(oneMinus2, "mul")({oneMinus2}), "mul")({oneMinus}), "toVar")({});
    return invoke(invoke(f0, "add")({invoke(invoke(scope.get("vec3").call({}, {1.0}), "sub")({f0}),
                                            "mul")({oneMinus5})}),
                  "toVar")({});
}

JSValue getSpecularDominantFactorBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto NoV = nextParameter(inputs);
    const auto roughness = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto a = invoke(scope.get("float").call({}, {0.298475}), "mul")({scope.get("log").call(
        {}, {invoke(scope.get("float").call({}, {39.4115}), "sub")(
                {invoke(scope.get("float").call({}, {39.0029}), "mul")({roughness})})})});
    const auto f = invoke(
        invoke(invoke(invoke(scope.get("float").call({}, {1.0}), "sub")({NoV}), "pow")({10.8649}),
               "mul")({invoke(scope.get("float").call({}, {1.0}), "sub")({a})}),
        "add")({a});
    return scope.get("clamp").call({}, {f});
}

JSValue ggxReflectionSampleBodyBranch1(const JSValue&, const Args&, const Args& captures) {
    const auto& scope = captures[0];
    const auto& T = captures[1];
    const auto& N = captures[2];
    invoke(T, "assign")({invoke(
        scope.get("cross").call({}, {scope.get("vec3").call({}, {0, 1, 0}), N}), "normalize")({})});
    return {};
}

JSValue ggxReflectionSampleBodyBranch2(const JSValue&, const Args&, const Args& captures) {
    const auto& Hlocal = captures[0];
    invoke(Hlocal, "assign")({invoke(Hlocal, "negate")({})});
    return {};
}

JSValue ggxReflectionSampleBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto N = nextParameter(inputs);
    const auto V = nextParameter(inputs);
    const auto roughness = nextParameter(inputs);
    const auto metalness = nextParameter(inputs);
    const auto albedo = nextParameter(inputs);
    const auto Xi = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto a =
        invoke(invoke(invoke(roughness, "mul")({roughness}), "max")({0.001}), "toVar")({});
    const auto ax = invoke(a, "toVar")({});
    const auto ay = invoke(a, "toVar")({});
    const auto up = scope.get("vec3").call({}, {0, 0, 1});
    auto T = invoke(scope.get("cross").call({}, {up, N}), "toVar")({});
    T = invoke(invoke(T, "normalize")({}), "toVar")({});
    scope.get("If").call({}, {invoke(invoke(T, "length")({}), "lessThan")({1e-3}),
                              callback(ggxReflectionSampleBodyBranch1, {scope, T, N},
                                       ggxReflectionSampleBodyBranch1Source, 0)});
    const auto B =
        invoke(invoke(scope.get("cross").call({}, {N, T}), "normalize")({}), "toVar")({});
    const auto Vlocal = invoke(scope.get("vec3").call({}, {scope.get("dot").call({}, {T, V}),
                                                           scope.get("dot").call({}, {B, V}),
                                                           scope.get("dot").call({}, {N, V})}),
                               "toVar")({});
    const auto Hlocal =
        invoke(scope.get("SampleGGXVNDF").call({}, {Vlocal, ax, ay, Xi.get("x"), Xi.get("y")}),
               "toVar")({});
    scope.get("If").call({}, {invoke(Hlocal.get("z"), "lessThan")({0}),
                              callback(ggxReflectionSampleBodyBranch2, {Hlocal},
                                       ggxReflectionSampleBodyBranch2Source, 0)});
    const auto h = invoke(scope.get("normalize")
                              .call({}, {invoke(invoke(invoke(T, "mul")({Hlocal.get("x")}), "add")(
                                                    {invoke(B, "mul")({Hlocal.get("y")})}),
                                                "add")({invoke(N, "mul")({Hlocal.get("z")})})}),
                          "toVar")({});
    const auto viewReflectDir =
        invoke(invoke(scope.get("reflect").call({}, {invoke(V, "negate")({}), h}), "normalize")({}),
               "toVar")({});
    const auto L = invoke(viewReflectDir, "toVar")({});
    const auto H = invoke(scope.get("normalize").call({}, {invoke(V, "add")({L})}), "toVar")({});
    const auto NdotV = invoke(scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                                         scope.get("dot").call({}, {N, V})}),
                              "toVar")({});
    const auto NdotL = invoke(scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                                         scope.get("dot").call({}, {N, L})}),
                              "toVar")({});
    const auto NdotH = invoke(scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                                         scope.get("dot").call({}, {N, H})}),
                              "toVar")({});
    const auto VdotH = invoke(scope.get("max").call({}, {scope.get("float").call({}, {0.0}),
                                                         scope.get("dot").call({}, {V, H})}),
                              "toVar")({});
    const auto f0 =
        invoke(scope.get("mix").call({}, {scope.get("vec3").call({}, {0.04}), albedo, metalness}),
               "toVar")({});
    const auto fresnelWeight = invoke(scope.get("F_Schlick").call({}, {f0, VdotH}), "toVar")({});
    const auto pdf = invoke(scope.get("GGXVNDFPdf").call({}, {NdotH, NdotV, ax}), "toVar")({});
    const auto a2 = invoke(invoke(ax, "mul")({ax}), "toVar")({});
    const auto sinV2 = invoke(
        invoke(invoke(invoke(NdotV, "mul")({NdotV}), "oneMinus")({}), "max")({0.0}), "toVar")({});
    const auto sB = invoke(
        invoke(scope.get("float").call({}, {1.0}), "add")({scope.get("sqrt").call({}, {sinV2})}),
        "toVar")({});
    const auto s2B = invoke(invoke(sB, "mul")({sB}), "toVar")({});
    const auto kB =
        invoke(invoke(invoke(invoke(a2, "oneMinus")({}), "mul")({s2B}), "div")(
                   {invoke(s2B, "add")({invoke(invoke(a2, "mul")({NdotV}), "mul")({NdotV})})}),
               "toVar")({});
    const auto tB = invoke(scope.get("sqrt").call({}, {invoke(invoke(a2, "mul")({sinV2}), "add")(
                                                          {invoke(NdotV, "mul")({NdotV})})}),
                           "toVar")({});
    const auto glossyWeight = invoke(
        invoke(invoke(invoke(fresnelWeight,
                             "mul")({scope.get("GeometryTerm").call({}, {NdotL, NdotV, ax})}),
                      "mul")({invoke(invoke(kB, "mul")({NdotV}), "add")({tB})}),
               "div")(
            {invoke(invoke(scope.get("float").call({}, {2.0}), "mul")({NdotV}), "max")({1e-4})}),
        "toVar")({});
    return scope.get("ggxReflectionStruct")
        .call({}, {viewReflectDir, glossyWeight, pdf, NdotV, ax, f0});
}

JSValue equirectUvToDirBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto uvIn = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto phi =
        invoke(invoke(uvIn.get("x"), "mul")({(std::numbers::pi * 2)}), "sub")({std::numbers::pi});
    const auto lat = invoke(invoke(uvIn.get("y"), "sub")({0.5}), "mul")({std::numbers::pi});
    const auto cosLat = scope.get("cos").call({}, {lat});
    return scope.get("normalize")
        .call({}, {scope.get("vec3").call(
                      {}, {invoke(cosLat, "mul")({scope.get("cos").call({}, {phi})}),
                           scope.get("sin").call({}, {lat}),
                           invoke(cosLat, "mul")({scope.get("sin").call({}, {phi})})})});
}

JSValue equirectDirPdfBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& scope = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto direction = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto uvDir = scope.get("equirectUV").call({}, {direction});
    const auto sinTheta =
        scope.get("sin").call({}, {invoke(uvDir.get("y"), "mul")({std::numbers::pi})});
    return invoke(
        invoke(invoke(sinTheta, "abs")({}), "lessThan")({scope.get("float").call({}, {1e-6})}),
        "select")({scope.get("float").call({}, {0}),
                   invoke(scope.get("float").call({}, {1}), "div")({invoke(
                       scope.get("float").call({}, {((2 * std::numbers::pi) * std::numbers::pi)}),
                       "mul")({sinTheta})})});
}

JSValue misPowerHeuristicBody(const JSValue&, const Args& args, const Args& captures) {
    auto inputs = getJSIterator(arg(args, 0));
    const auto pdfA = nextParameter(inputs);
    const auto pdfB = nextParameter(inputs);
    if (!inputs.done)
        closeJSIterator(inputs);
    const auto pdfASq = invoke(pdfA, "mul")({pdfA});
    const auto pdfBSq = invoke(pdfB, "mul")({pdfB});
    return invoke(pdfASq, "div")({invoke(pdfASq, "add")({pdfBSq})});
}
} // namespace

JSValue nativeSpecularHelpersModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject())
        return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope init(initializing, "SpecularHelpers module");
    const auto scope = JSValue::object(nullptr);
    const auto exports = JSValue::object();
    const auto fn = nativeTSLBaseBinding("Fn");
    for (const char* name : {"If", "PI", "clamp", "cos", "cross", "dot", "float", "log", "max",
                             "mix", "normalize", "pow", "reflect", "sin", "sqrt", "vec3"})
        own(scope, name, nativeTSLBaseBinding(name));
    own(scope, "equirectUV", nativeEquirectUVBinding("equirectUV"));
    own(scope, "ENV_RAY_LENGTH", 1e4);
    own(exports, "ENV_RAY_LENGTH", scope.get("ENV_RAY_LENGTH"));
    own(scope, "ENV_RAY_LENGTH_THRESHOLD", 1e3);
    own(exports, "ENV_RAY_LENGTH_THRESHOLD", scope.get("ENV_RAY_LENGTH_THRESHOLD"));
    own(scope, "SampleGGXVNDF",
        fn.call({}, {callback(SampleGGXVNDFBody, {scope}, SampleGGXVNDFBodySource),
                     fields({{"V", "vec3"},
                             {"ax", "float"},
                             {"ay", "float"},
                             {"r1", "float"},
                             {"r2", "float"},
                             {"return", "vec3"}})}));
    own(scope, "D_GTR",
        fn.call({},
                {callback(D_GTRBody, {scope}, D_GTRBodySource), fields({{"roughness", "float"},
                                                                        {"NoH", "float"},
                                                                        {"k", "float"},
                                                                        {"return", "float"}})}));
    own(exports, "D_GTR", scope.get("D_GTR"));
    own(scope, "SmithG",
        fn.call({}, {callback(SmithGBody, {scope}, SmithGBodySource),
                     fields({{"NDotX", "float"}, {"alpha", "float"}, {"return", "float"}})}));
    own(exports, "SmithG", scope.get("SmithG"));
    own(scope, "GeometryTerm",
        fn.call(
            {},
            {callback(GeometryTermBody, {scope}, GeometryTermBodySource),
             fields(
                 {{"NoL", "float"}, {"NoV", "float"}, {"alphaG", "float"}, {"return", "float"}})}));
    own(exports, "GeometryTerm", scope.get("GeometryTerm"));
    own(scope, "GGXVNDFPdf",
        fn.call({}, {callback(GGXVNDFPdfBody, {scope}, GGXVNDFPdfBodySource),
                     fields({{"NoH", "float"},
                             {"NoV", "float"},
                             {"roughness", "float"},
                             {"return", "float"}})}));
    own(scope, "F_Schlick",
        fn.call({}, {callback(F_SchlickBody, {scope}, F_SchlickBodySource),
                     fields({{"f0", "vec3"}, {"theta", "float"}, {"return", "vec3"}})}));
    own(exports, "F_Schlick", scope.get("F_Schlick"));
    own(scope, "getSpecularDominantFactor",
        fn.call({}, {callback(getSpecularDominantFactorBody, {scope},
                              getSpecularDominantFactorBodySource),
                     fields({{"NoV", "float"}, {"roughness", "float"}, {"return", "float"}})}));
    own(exports, "getSpecularDominantFactor", scope.get("getSpecularDominantFactor"));
    own(scope, "ggxReflectionStruct",
        nativeStructFactory().call({}, {fields({{"reflectDir", "vec3"},
                                                {"sampleWeight", "vec3"},
                                                {"pdf", "float"},
                                                {"NdotV", "float"},
                                                {"alpha", "float"},
                                                {"f0", "vec3"}})}));
    own(scope, "ggxReflectionSample",
        fn.call({}, {callback(ggxReflectionSampleBody, {scope}, ggxReflectionSampleBodySource)}));
    own(exports, "ggxReflectionSample", scope.get("ggxReflectionSample"));
    own(scope, "equirectUvToDir",
        fn.call({}, {callback(equirectUvToDirBody, {scope}, equirectUvToDirBodySource),
                     fields({{"uv", "vec2"}, {"return", "vec3"}})}));
    own(exports, "equirectUvToDir", scope.get("equirectUvToDir"));
    own(scope, "equirectDirPdf",
        fn.call({}, {callback(equirectDirPdfBody, {scope}, equirectDirPdfBodySource),
                     fields({{"direction", "vec3"}, {"return", "float"}})}));
    own(exports, "equirectDirPdf", scope.get("equirectDirPdf"));
    own(scope, "misPowerHeuristic",
        fn.call({}, {callback(misPowerHeuristicBody, {scope}, misPowerHeuristicBodySource),
                     fields({{"pdfA", "float"}, {"pdfB", "float"}, {"return", "float"}})}));
    own(exports, "misPowerHeuristic", scope.get("misPowerHeuristic"));
    exports.retainForHeapLifetime();
    weak = JSWeakValue(exports);
    return exports;
}

JSValue nativeSpecularHelpersBinding(const std::string& name) {
    return nativeSpecularHelpersModule().get(name);
}
