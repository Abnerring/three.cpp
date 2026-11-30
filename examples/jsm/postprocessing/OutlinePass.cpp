// Pinned examples/jsm/postprocessing/OutlinePass.js SHA-256: 28862474eb09b26fb877b1b5132662a0e60b77cdc7988da1c10be46509d1ef69
#include "postprocessing/OutlinePass.h"

#include "constants.h"
#include "core/JSRegExp.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshDepthMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "math/Matrix4.h"
#include "math/Vector2.h"
#include "math/Vector3.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"

#include <initializer_list>
#include <utility>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

constexpr auto prepareMaskVertexShader =
    "#include <batching_pars_vertex>\n"
    "\t\t\t\t#include <morphtarget_pars_vertex>\n"
    "\t\t\t\t#include <skinning_pars_vertex>\n"
    "\n"
    "\t\t\t\tvarying vec4 projTexCoord;\n"
    "\t\t\t\tvarying vec4 vPosition;\n"
    "\t\t\t\tuniform mat4 textureMatrix;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\t#include <batching_vertex>\n"
    "\t\t\t\t\t#include <skinbase_vertex>\n"
    "\t\t\t\t\t#include <begin_vertex>\n"
    "\t\t\t\t\t#include <morphtarget_vertex>\n"
    "\t\t\t\t\t#include <skinning_vertex>\n"
    "\t\t\t\t\t#include <project_vertex>\n"
    "\n"
    "\t\t\t\t\tvPosition = mvPosition;\n"
    "\n"
    "\t\t\t\t\tvec4 worldPosition = vec4( transformed, 1.0 );\n"
    "\n"
    "\t\t\t\t\t#ifdef USE_INSTANCING\n"
    "\n"
    "\t\t\t\t\t\tworldPosition = instanceMatrix * worldPosition;\n"
    "\n"
    "\t\t\t\t\t#endif\n"
    "\n"
    "\t\t\t\t\tworldPosition = modelMatrix * worldPosition;\n"
    "\n"
    "\t\t\t\t\tprojTexCoord = textureMatrix * worldPosition;\n"
    "\n"
    "\t\t\t\t}";

constexpr auto prepareMaskFragmentShader =
    "#include <packing>\n"
    "\t\t\t\tvarying vec4 vPosition;\n"
    "\t\t\t\tvarying vec4 projTexCoord;\n"
    "\t\t\t\tuniform sampler2D depthTexture;\n"
    "\t\t\t\tuniform vec2 cameraNearFar;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\n"
    "\t\t\t\t\tfloat depth = unpackRGBAToDepth(texture2DProj( depthTexture, projTexCoord ));\n"
    "\t\t\t\t\tfloat viewZ = - DEPTH_TO_VIEW_Z( depth, cameraNearFar.x, cameraNearFar.y );\n"
    "\t\t\t\t\tfloat depthTest = (-vPosition.z > viewZ) ? 1.0 : 0.0;\n"
    "\t\t\t\t\tgl_FragColor = vec4(0.0, depthTest, 1.0, 1.0);\n"
    "\n"
    "\t\t\t\t}";

constexpr auto quadVertexShader =
    "varying vec2 vUv;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\t\t\t\t\tvUv = uv;\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\n"
    "\t\t\t\t}";

constexpr auto edgeDetectionFragmentShader =
    "varying vec2 vUv;\n"
    "\n"
    "\t\t\t\tuniform sampler2D maskTexture;\n"
    "\t\t\t\tuniform vec2 texSize;\n"
    "\t\t\t\tuniform vec3 visibleEdgeColor;\n"
    "\t\t\t\tuniform vec3 hiddenEdgeColor;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\n"
    "\t\t\t\t\tvec4 uvOffset = vec4(1.0, 0.0, 0.0, 1.0) * vec4(invSize, invSize);\n"
    "\t\t\t\t\tvec4 c1 = texture2D( maskTexture, vUv + uvOffset.xy);\n"
    "\t\t\t\t\tvec4 c2 = texture2D( maskTexture, vUv - uvOffset.xy);\n"
    "\t\t\t\t\tvec4 c3 = texture2D( maskTexture, vUv + uvOffset.yw);\n"
    "\t\t\t\t\tvec4 c4 = texture2D( maskTexture, vUv - uvOffset.yw);\n"
    "\t\t\t\t\tfloat diff1 = (c1.r - c2.r)*0.5;\n"
    "\t\t\t\t\tfloat diff2 = (c3.r - c4.r)*0.5;\n"
    "\t\t\t\t\tfloat d = length( vec2(diff1, diff2) );\n"
    "\t\t\t\t\tfloat a1 = min(c1.g, c2.g);\n"
    "\t\t\t\t\tfloat a2 = min(c3.g, c4.g);\n"
    "\t\t\t\t\tfloat visibilityFactor = min(a1, a2);\n"
    "\t\t\t\t\tvec3 edgeColor = 1.0 - visibilityFactor > 0.001 ? visibleEdgeColor : hiddenEdgeColor;\n"
    "\t\t\t\t\tgl_FragColor = vec4(edgeColor, 1.0) * vec4(d);\n"
    "\t\t\t\t}";

constexpr auto separableBlurFragmentShader =
    "#include <common>\n"
    "\t\t\t\tvarying vec2 vUv;\n"
    "\t\t\t\tuniform sampler2D colorTexture;\n"
    "\t\t\t\tuniform vec2 texSize;\n"
    "\t\t\t\tuniform vec2 direction;\n"
    "\t\t\t\tuniform float kernelRadius;\n"
    "\n"
    "\t\t\t\tfloat gaussianPdf(in float x, in float sigma) {\n"
    "\t\t\t\t\treturn 0.39894 * exp( -0.5 * x * x/( sigma * sigma))/sigma;\n"
    "\t\t\t\t}\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\n"
    "\t\t\t\t\tfloat sigma = kernelRadius/2.0;\n"
    "\t\t\t\t\tfloat weightSum = gaussianPdf(0.0, sigma);\n"
    "\t\t\t\t\tvec4 diffuseSum = texture2D( colorTexture, vUv) * weightSum;\n"
    "\t\t\t\t\tvec2 delta = direction * invSize * kernelRadius/float(MAX_RADIUS);\n"
    "\t\t\t\t\tvec2 uvOffset = delta;\n"
    "\t\t\t\t\tfor( int i = 1; i <= MAX_RADIUS; i ++ ) {\n"
    "\t\t\t\t\t\tfloat x = kernelRadius * float(i) / float(MAX_RADIUS);\n"
    "\t\t\t\t\t\tfloat w = gaussianPdf(x, sigma);\n"
    "\t\t\t\t\t\tvec4 sample1 = texture2D( colorTexture, vUv + uvOffset);\n"
    "\t\t\t\t\t\tvec4 sample2 = texture2D( colorTexture, vUv - uvOffset);\n"
    "\t\t\t\t\t\tdiffuseSum += ((sample1 + sample2) * w);\n"
    "\t\t\t\t\t\tweightSum += (2.0 * w);\n"
    "\t\t\t\t\t\tuvOffset += delta;\n"
    "\t\t\t\t\t}\n"
    "\t\t\t\t\tgl_FragColor = diffuseSum/weightSum;\n"
    "\t\t\t\t}";

constexpr auto overlayFragmentShader =
    "varying vec2 vUv;\n"
    "\n"
    "\t\t\t\tuniform sampler2D maskTexture;\n"
    "\t\t\t\tuniform sampler2D edgeTexture1;\n"
    "\t\t\t\tuniform sampler2D edgeTexture2;\n"
    "\t\t\t\tuniform sampler2D patternTexture;\n"
    "\t\t\t\tuniform float edgeStrength;\n"
    "\t\t\t\tuniform float edgeGlow;\n"
    "\t\t\t\tuniform bool usePatternTexture;\n"
    "\n"
    "\t\t\t\tvoid main() {\n"
    "\t\t\t\t\tvec4 edgeValue1 = texture2D(edgeTexture1, vUv);\n"
    "\t\t\t\t\tvec4 edgeValue2 = texture2D(edgeTexture2, vUv);\n"
    "\t\t\t\t\tvec4 maskColor = texture2D(maskTexture, vUv);\n"
    "\t\t\t\t\tvec4 patternColor = texture2D(patternTexture, 6.0 * vUv);\n"
    "\t\t\t\t\tfloat visibilityFactor = 1.0 - maskColor.g > 0.0 ? 1.0 : 0.5;\n"
    "\t\t\t\t\tvec4 edgeValue = edgeValue1 + edgeValue2 * edgeGlow;\n"
    "\t\t\t\t\tvec4 finalColor = edgeStrength * maskColor.r * edgeValue;\n"
    "\t\t\t\t\tif(usePatternTexture)\n"
    "\t\t\t\t\t\tfinalColor += + visibilityFactor * (1.0 - maskColor.r) * (1.0 - patternColor.r);\n"
    "\t\t\t\t\tgl_FragColor = finalColor;\n"
    "\t\t\t\t}";

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue fields(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) own(result, name, value);
    return result;
}

JSValue uniforms(std::initializer_list<std::pair<const char*, JSValue>> entries) {
    auto result = JSValue::object();
    for (const auto& [name, value] : entries) own(result, name, fields({{"value", value}}));
    return result;
}

JSValue scaledSize(const JSValue& size, const JSValue& ratio) {
    return call(nativeGlobalBinding("Math"), "round", {binary("/", size, ratio)});
}

void setUniform(const JSValue& uniforms, const char* name, const JSValue& value) {
    uniforms.get(name).set("value", value);
}

JSValue texture(const JSValue& self, const char* target) {
    return self.get(target).get("texture");
}

JSValue makeTarget(const JSValue& width, const JSValue& height, const char* name,
                   const JSValue& options = {}) {
    const auto constructor = nativeWebGLRenderTargetConstructor();
    const auto target = options.isUndefined()
        ? constructor.construct({width, height})
        : constructor.construct({width, height, options});
    target.get("texture").set("name", name);
    target.get("texture").set("generateMipmaps", false);
    return target;
}

JSValue getPrepareMaskMaterial(const JSValue&, const Args&, const Args&) {
    return nativeShaderMaterialConstructor().construct({fields({
        {"uniforms", uniforms({
            {"depthTexture", nullptr},
            {"cameraNearFar", nativeVector2Constructor().construct({0.5, 0.5})},
            {"textureMatrix", nullptr}
        })},
        {"vertexShader", prepareMaskVertexShader}, {"fragmentShader", prepareMaskFragmentShader}
    })});
}

JSValue getEdgeDetectionMaterial(const JSValue&, const Args&, const Args&) {
    const auto vector3 = nativeVector3Constructor();
    return nativeShaderMaterialConstructor().construct({fields({
        {"uniforms", uniforms({
            {"maskTexture", nullptr}, {"texSize", nativeVector2Constructor().construct({0.5, 0.5})},
            {"visibleEdgeColor", vector3.construct({1, 1, 1})},
            {"hiddenEdgeColor", vector3.construct({1, 1, 1})}
        })},
        {"vertexShader", quadVertexShader}, {"fragmentShader", edgeDetectionFragmentShader}
    })});
}

JSValue getSeparableBlurMaterial(const JSValue&, const Args& args, const Args&) {
    const auto vector2 = nativeVector2Constructor();
    return nativeShaderMaterialConstructor().construct({fields({
        {"defines", fields({{"MAX_RADIUS", arg(args, 0)}})},
        {"uniforms", uniforms({
            {"colorTexture", nullptr}, {"texSize", vector2.construct({0.5, 0.5})},
            {"direction", vector2.construct({0.5, 0.5})}, {"kernelRadius", 1}
        })},
        {"vertexShader", quadVertexShader}, {"fragmentShader", separableBlurFragmentShader}
    })});
}

JSValue getOverlayMaterial(const JSValue&, const Args&, const Args&) {
    return nativeShaderMaterialConstructor().construct({fields({
        {"uniforms", uniforms({
            {"maskTexture", nullptr}, {"edgeTexture1", nullptr}, {"edgeTexture2", nullptr},
            {"patternTexture", nullptr}, {"edgeStrength", 1}, {"edgeGlow", 1},
            {"usePatternTexture", 0}
        })},
        {"vertexShader", quadVertexShader}, {"fragmentShader", overlayFragmentShader},
        {"blending", AdditiveBlending}, {"depthTest", false}, {"depthWrite", false}, {"transparent", true}
    })});
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto home = captures[0].getInternalSlot("constructor");
    auto self = home.getPrototype().construct({}, newTarget);
    const auto resolution = arg(args, 0);
    const auto selectedObjects = arg(args, 3);
    self.set("renderScene", arg(args, 1));
    self.set("renderCamera", arg(args, 2));
    self.set("selectedObjects", selectedObjects.isUndefined() ? JSValue::array() : selectedObjects);

    const auto color = nativeColorConstructor();
    self.set("visibleEdgeColor", color.construct({1, 1, 1}));
    self.set("hiddenEdgeColor", color.construct({0.1, 0.04, 0.02}));
    self.set("edgeGlow", 0);
    self.set("usePatternTexture", false);
    self.set("patternTexture", nullptr);
    self.set("edgeThickness", 1);
    self.set("edgeStrength", 3);
    self.set("downSampleRatio", 2);
    self.set("pulsePeriod", 0);
    self.set("_visibilityCache", nativeGlobalBinding("Map").construct({}));
    self.set("_selectionCache", nativeGlobalBinding("Set").construct({}));

    const auto vector2 = nativeVector2Constructor();
    self.set("resolution", resolution.isUndefined()
        ? vector2.construct({256, 256})
        : vector2.construct({resolution.get("x"), resolution.get("y")}));
    const auto x = scaledSize(self.get("resolution").get("x"), self.get("downSampleRatio"));
    const auto y = scaledSize(self.get("resolution").get("y"), self.get("downSampleRatio"));
    const auto nextSize = [&](const JSValue& size) { return scaledSize(size, 2); };
    const auto makeDownsampledTarget = [&](const JSValue& w, const JSValue& h, const char* name) {
        return makeTarget(w, h, name, fields({{"type", HalfFloatType}, {"depthBuffer", false}}));
    };

    self.set("renderTargetMaskBuffer", makeTarget(
        self.get("resolution").get("x"), self.get("resolution").get("y"), "OutlinePass.mask"));

    self.set("depthMaterial", nativeMeshDepthMaterialConstructor().construct({}));
    self.get("depthMaterial").set("side", DoubleSide);
    self.get("depthMaterial").set("depthPacking", RGBADepthPacking);
    self.get("depthMaterial").set("blending", NoBlending);

    self.set("prepareMaskMaterial", call(self, "_getPrepareMaskMaterial"));
    self.get("prepareMaskMaterial").set("side", DoubleSide);
    auto maskMaterial = self.get("prepareMaskMaterial");
    const auto shader = maskMaterial.get("fragmentShader");
    const auto replacement = self.get("renderCamera").get("isPerspectiveCamera").toBoolean()
        ? "perspectiveDepthToViewZ" : "orthographicDepthToViewZ";
    maskMaterial.set("fragmentShader", call(shader, "replace", {createNativeRegExp("DEPTH_TO_VIEW_Z", "g"), replacement}));

    self.set("renderTargetDepthBuffer", makeTarget(
        self.get("resolution").get("x"), self.get("resolution").get("y"), "OutlinePass.depth",
        fields({{"type", HalfFloatType}})));
    self.set("renderTargetMaskDownSampleBuffer", makeDownsampledTarget(x, y, "OutlinePass.depthDownSample"));
    self.set("renderTargetBlurBuffer1", makeDownsampledTarget(x, y, "OutlinePass.blur1"));
    self.set("renderTargetBlurBuffer2", makeDownsampledTarget(nextSize(x), nextSize(y), "OutlinePass.blur2"));
    self.set("edgeDetectionMaterial", call(self, "_getEdgeDetectionMaterial"));
    self.set("renderTargetEdgeBuffer1", makeDownsampledTarget(x, y, "OutlinePass.edge1"));
    self.set("renderTargetEdgeBuffer2", makeDownsampledTarget(nextSize(x), nextSize(y), "OutlinePass.edge2"));

    const auto setBlurSize = [&](const char* material, const JSValue& w, const JSValue& h) {
        call(self.get(material).get("uniforms").get("texSize").get("value"), "set", {w, h});
    };
    constexpr int maxEdgeThickness = 4;
    constexpr int maxEdgeGlow = 4;
    self.set("separableBlurMaterial1", call(self, "_getSeparableBlurMaterial", {maxEdgeThickness}));
    setBlurSize("separableBlurMaterial1", x, y);
    setUniform(self.get("separableBlurMaterial1").get("uniforms"), "kernelRadius", 1);
    self.set("separableBlurMaterial2", call(self, "_getSeparableBlurMaterial", {maxEdgeGlow}));
    setBlurSize("separableBlurMaterial2", nextSize(x), nextSize(y));
    setUniform(self.get("separableBlurMaterial2").get("uniforms"), "kernelRadius", maxEdgeGlow);

    self.set("overlayMaterial", call(self, "_getOverlayMaterial"));
    const auto& copy = captures[1];
    self.set("copyUniforms", call(nativeUniformsUtils(), "clone", {copy.get("uniforms")}));
    self.set("materialCopy", nativeShaderMaterialConstructor().construct({fields({
        {"uniforms", self.get("copyUniforms")},
        {"vertexShader", copy.get("vertexShader")}, {"fragmentShader", copy.get("fragmentShader")},
        {"blending", NoBlending}, {"depthTest", false}, {"depthWrite", false}
    })}));

    self.set("enabled", true);
    self.set("needsSwap", false);
    self.set("_oldClearColor", color.construct({}));
    self.set("oldClearAlpha", 1);
    self.set("_fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    self.set("tempPulseColor1", color.construct({}));
    self.set("tempPulseColor2", color.construct({}));
    self.set("textureMatrix", nativeMatrix4Constructor().construct({}));
    return self;
}

JSValue dispose(const JSValue& self, const Args&, const Args&) {
    for (const char* name : {
             "renderTargetMaskBuffer", "renderTargetDepthBuffer", "renderTargetMaskDownSampleBuffer",
             "renderTargetBlurBuffer1", "renderTargetBlurBuffer2", "renderTargetEdgeBuffer1",
             "renderTargetEdgeBuffer2", "depthMaterial", "prepareMaskMaterial", "edgeDetectionMaterial",
             "separableBlurMaterial1", "separableBlurMaterial2", "overlayMaterial", "materialCopy", "_fsQuad"}) {
        call(self.get(name), "dispose");
    }
    return {};
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    const auto resizeTarget = [&](const char* name, const JSValue& x, const JSValue& y) {
        call(self.get(name), "setSize", {x, y});
    };
    const auto resizeBlur = [&](const char* name, const JSValue& x, const JSValue& y) {
        call(self.get(name).get("uniforms").get("texSize").get("value"), "set", {x, y});
    };
    resizeTarget("renderTargetMaskBuffer", width, height);
    resizeTarget("renderTargetDepthBuffer", width, height);
    auto x = scaledSize(width, self.get("downSampleRatio"));
    auto y = scaledSize(height, self.get("downSampleRatio"));
    resizeTarget("renderTargetMaskDownSampleBuffer", x, y);
    resizeTarget("renderTargetBlurBuffer1", x, y);
    resizeTarget("renderTargetEdgeBuffer1", x, y);
    resizeBlur("separableBlurMaterial1", x, y);
    x = scaledSize(x, 2);
    y = scaledSize(y, 2);
    resizeTarget("renderTargetBlurBuffer2", x, y);
    resizeTarget("renderTargetEdgeBuffer2", x, y);
    resizeBlur("separableBlurMaterial2", x, y);
    return {};
}

JSValue updateSelectionCache(const JSValue& self, const Args&, const Args&) {
    const auto cache = self.get("_selectionCache");
    const auto gather = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        const auto object = arg(args, 0);
        if (object.get("isMesh").toBoolean()) call(captures[0], "add", {object});
        return {};
    }, {cache}, "gatherSelectedMeshesCallBack", 1);
    call(cache, "clear");
    for (double i = 0; binary("<", i, self.get("selectedObjects").get("length")).toBoolean(); ++i) {
        call(self.get("selectedObjects").get(JSValue(i)), "traverse", {gather});
    }
    return {};
}

JSValue changeVisibilityOfSelectedObjects(const JSValue& self, const Args& args, const Args&) {
    const auto visible = arg(args, 0);
    const auto cache = self.get("_visibilityCache");
    auto iterator = getJSIterator(self.get("_selectionCache"));
    while (auto mesh = stepJSIterator(iterator)) {
        try {
            if (visible.strictEquals(true)) {
                mesh->set("visible", call(cache, "get", {*mesh}));
            } else {
                call(cache, "set", {*mesh, mesh->get("visible")});
                mesh->set("visible", visible);
            }
        } catch (...) {
            closeJSIterator(iterator, std::current_exception());
        }
    }
    return {};
}

JSValue changeVisibilityOfNonSelectedObjects(const JSValue& self, const Args& args, const Args&) {
    const auto changeVisibility = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto object = arg(args, 0);
        const auto& visible = captures[0];
        const auto& visibilityCache = captures[1];
        const auto& selectionCache = captures[2];
        if (object.get("isPoints").toBoolean() || object.get("isLine").toBoolean() ||
            object.get("isLine2").toBoolean()) {
            if (visible.strictEquals(true)) {
                object.set("visible", call(visibilityCache, "get", {object}));
            } else {
                call(visibilityCache, "set", {object, object.get("visible")});
                object.set("visible", visible);
            }
        } else if (object.get("isMesh").toBoolean() || object.get("isSprite").toBoolean()) {
            if (!call(selectionCache, "has", {object}).toBoolean()) {
                const auto previous = object.get("visible");
                if (visible.strictEquals(false) || call(visibilityCache, "get", {object}).strictEquals(true)) {
                    object.set("visible", visible);
                }
                call(visibilityCache, "set", {object, previous});
            }
        }
        return {};
    }, {arg(args, 0), self.get("_visibilityCache"), self.get("_selectionCache")}, "VisibilityChangeCallBack", 1);
    call(self.get("renderScene"), "traverse", {changeVisibility});
    return {};
}

JSValue updateTextureMatrix(const JSValue& self, const Args&, const Args&) {
    call(self.get("textureMatrix"), "set", {
        0.5, 0, 0, 0.5,
        0, 0.5, 0, 0.5,
        0, 0, 0.5, 0.5,
        0, 0, 0, 1
    });
    call(self.get("textureMatrix"), "multiply", {self.get("renderCamera").get("projectionMatrix")});
    call(self.get("textureMatrix"), "multiply", {self.get("renderCamera").get("matrixWorldInverse")});
    return {};
}

JSValue render(const JSValue& receiver, const Args& args, const Args& captures) {
    auto self = receiver;
    auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);
    const auto maskActive = arg(args, 4);
    const auto setStencilTest = [&](bool enabled) {
        call(renderer.get("state").get("buffers").get("stencil"), "setTest", {enabled});
    };
    const auto draw = [&](const JSValue& target, bool clear) {
        call(renderer, "setRenderTarget", {target});
        if (clear) call(renderer, "clear");
        call(self.get("_fsQuad"), "render", {renderer});
    };
    const auto drawScene = [&](const char* target) {
        call(renderer, "setRenderTarget", {self.get(target)});
        call(renderer, "clear");
        call(renderer, "render", {self.get("renderScene"), self.get("renderCamera")});
    };
    const auto useMaterial = [&](const char* name) {
        self.get("_fsQuad").set("material", self.get(name));
    };
    const auto setMaterialUniform = [&](const char* material, const char* name, const JSValue& value) {
        setUniform(self.get(material).get("uniforms"), name, value);
    };

    if (binary(">", self.get("selectedObjects").get("length"), 0).toBoolean()) {
        call(renderer, "getClearColor", {self.get("_oldClearColor")});
        self.set("oldClearAlpha", call(renderer, "getClearAlpha"));
        const auto oldAutoClear = renderer.get("autoClear");
        renderer.set("autoClear", false);
        if (maskActive.toBoolean()) setStencilTest(false);
        call(renderer, "setClearColor", {0xffffff, 1});

        call(self, "_updateSelectionCache");
        call(self, "_changeVisibilityOfSelectedObjects", {false});
        const auto background = self.get("renderScene").get("background");
        const auto overrideMaterial = self.get("renderScene").get("overrideMaterial");
        self.get("renderScene").set("background", nullptr);
        self.get("renderScene").set("overrideMaterial", self.get("depthMaterial"));
        drawScene("renderTargetDepthBuffer");
        call(self, "_changeVisibilityOfSelectedObjects", {true});
        call(self.get("_visibilityCache"), "clear");

        call(self, "_updateTextureMatrix");
        call(self, "_changeVisibilityOfNonSelectedObjects", {false});
        self.get("renderScene").set("overrideMaterial", self.get("prepareMaskMaterial"));
        call(self.get("prepareMaskMaterial").get("uniforms").get("cameraNearFar").get("value"), "set",
             {self.get("renderCamera").get("near"), self.get("renderCamera").get("far")});
        setMaterialUniform("prepareMaskMaterial", "depthTexture", texture(self, "renderTargetDepthBuffer"));
        setMaterialUniform("prepareMaskMaterial", "textureMatrix", self.get("textureMatrix"));
        drawScene("renderTargetMaskBuffer");
        call(self, "_changeVisibilityOfNonSelectedObjects", {true});
        call(self.get("_visibilityCache"), "clear");
        call(self.get("_selectionCache"), "clear");
        self.get("renderScene").set("background", background);
        self.get("renderScene").set("overrideMaterial", overrideMaterial);

        useMaterial("materialCopy");
        setUniform(self.get("copyUniforms"), "tDiffuse", texture(self, "renderTargetMaskBuffer"));
        draw(self.get("renderTargetMaskDownSampleBuffer"), true);

        call(self.get("tempPulseColor1"), "copy", {self.get("visibleEdgeColor")});
        call(self.get("tempPulseColor2"), "copy", {self.get("hiddenEdgeColor")});
        if (binary(">", self.get("pulsePeriod"), 0).toBoolean()) {
            const auto now = call(nativeGlobalBinding("performance"), "now");
            const auto phase = binary("/", binary("*", now, 0.01), self.get("pulsePeriod"));
            const double scalar = (1 + 0.25) / 2 +
                call(nativeGlobalBinding("Math"), "cos", {phase}).toNumber() * (1.0 - 0.25) / 2;
            call(self.get("tempPulseColor1"), "multiplyScalar", {scalar});
            call(self.get("tempPulseColor2"), "multiplyScalar", {scalar});
        }

        useMaterial("edgeDetectionMaterial");
        setMaterialUniform("edgeDetectionMaterial", "maskTexture", texture(self, "renderTargetMaskDownSampleBuffer"));
        call(self.get("edgeDetectionMaterial").get("uniforms").get("texSize").get("value"), "set",
             {self.get("renderTargetMaskDownSampleBuffer").get("width"),
              self.get("renderTargetMaskDownSampleBuffer").get("height")});
        setMaterialUniform("edgeDetectionMaterial", "visibleEdgeColor", self.get("tempPulseColor1"));
        setMaterialUniform("edgeDetectionMaterial", "hiddenEdgeColor", self.get("tempPulseColor2"));
        draw(self.get("renderTargetEdgeBuffer1"), true);

        const auto home = captures[0].getInternalSlot("constructor");
        useMaterial("separableBlurMaterial1");
        setMaterialUniform("separableBlurMaterial1", "colorTexture", texture(self, "renderTargetEdgeBuffer1"));
        setMaterialUniform("separableBlurMaterial1", "direction", home.get("BlurDirectionX"));
        setMaterialUniform("separableBlurMaterial1", "kernelRadius", self.get("edgeThickness"));
        draw(self.get("renderTargetBlurBuffer1"), true);
        setMaterialUniform("separableBlurMaterial1", "colorTexture", texture(self, "renderTargetBlurBuffer1"));
        setMaterialUniform("separableBlurMaterial1", "direction", home.get("BlurDirectionY"));
        draw(self.get("renderTargetEdgeBuffer1"), true);

        useMaterial("separableBlurMaterial2");
        setMaterialUniform("separableBlurMaterial2", "colorTexture", texture(self, "renderTargetEdgeBuffer1"));
        setMaterialUniform("separableBlurMaterial2", "direction", home.get("BlurDirectionX"));
        draw(self.get("renderTargetBlurBuffer2"), true);
        setMaterialUniform("separableBlurMaterial2", "colorTexture", texture(self, "renderTargetBlurBuffer2"));
        setMaterialUniform("separableBlurMaterial2", "direction", home.get("BlurDirectionY"));
        draw(self.get("renderTargetEdgeBuffer2"), true);

        useMaterial("overlayMaterial");
        setMaterialUniform("overlayMaterial", "maskTexture", texture(self, "renderTargetMaskBuffer"));
        setMaterialUniform("overlayMaterial", "edgeTexture1", texture(self, "renderTargetEdgeBuffer1"));
        setMaterialUniform("overlayMaterial", "edgeTexture2", texture(self, "renderTargetEdgeBuffer2"));
        setMaterialUniform("overlayMaterial", "patternTexture", self.get("patternTexture"));
        setMaterialUniform("overlayMaterial", "edgeStrength", self.get("edgeStrength"));
        setMaterialUniform("overlayMaterial", "edgeGlow", self.get("edgeGlow"));
        setMaterialUniform("overlayMaterial", "usePatternTexture", self.get("usePatternTexture"));

        if (maskActive.toBoolean()) setStencilTest(true);
        draw(readBuffer, false);
        call(renderer, "setClearColor", {self.get("_oldClearColor"), self.get("oldClearAlpha")});
        renderer.set("autoClear", oldAutoClear);
    }

    if (self.get("renderToScreen").toBoolean()) {
        useMaterial("materialCopy");
        setUniform(self.get("copyUniforms"), "tDiffuse", readBuffer.get("texture"));
        draw(nullptr, false);
    }
    return {};
}

constexpr auto classSource =
    "class OutlinePass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new outline pass.\r\n"
    "\t *\r\n"
    "\t * @param {Vector2} [resolution] - The effect's resolution.\r\n"
    "\t * @param {Scene} scene - The scene to render.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {Array<Object3D>} [selectedObjects] - The selected 3D objects that should receive an outline.\r\n"
    "\t *\r\n"
    "\t */\r\n"
    "\tconstructor( resolution, scene, camera, selectedObjects ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.renderScene = scene;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The camera.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Object}\r\n"
    "\t\t */\r\n"
    "\t\tthis.renderCamera = camera;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The selected 3D objects that should receive an outline.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Array<Object3D>}\r\n"
    "\t\t */\r\n"
    "\t\tthis.selectedObjects = selectedObjects !== undefined ? selectedObjects : [];\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The visible edge color.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Color}\r\n"
    "\t\t * @default (1,1,1)\r\n"
    "\t\t */\r\n"
    "\t\tthis.visibleEdgeColor = new Color( 1, 1, 1 );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The hidden edge color.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Color}\r\n"
    "\t\t * @default (0.1,0.04,0.02)\r\n"
    "\t\t */\r\n"
    "\t\tthis.hiddenEdgeColor = new Color( 0.1, 0.04, 0.02 );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Can be used for an animated glow/pulse effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.edgeGlow = 0.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Whether to use a pattern texture for to highlight selected\r\n"
    "\t\t * 3D objects or not.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.usePatternTexture = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Can be used to highlight selected 3D objects. Requires to set\r\n"
    "\t\t * {@link OutlinePass#usePatternTexture} to `true`.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {?Texture}\r\n"
    "\t\t * @default null\r\n"
    "\t\t */\r\n"
    "\t\tthis.patternTexture = null;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The edge thickness.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.edgeThickness = 1.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The edge strength.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 3\r\n"
    "\t\t */\r\n"
    "\t\tthis.edgeStrength = 3.0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The downsample ratio. The effect can be rendered in a much\r\n"
    "\t\t * lower resolution than the beauty pass.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 2\r\n"
    "\t\t */\r\n"
    "\t\tthis.downSampleRatio = 2;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The pulse period.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.pulsePeriod = 0;\r\n"
    "\r\n"
    "\t\tthis._visibilityCache = new Map();\r\n"
    "\t\tthis._selectionCache = new Set();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The effect's resolution.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Vector2}\r\n"
    "\t\t * @default (256,256)\r\n"
    "\t\t */\r\n"
    "\t\tthis.resolution = ( resolution !== undefined ) ? new Vector2( resolution.x, resolution.y ) : new Vector2( 256, 256 );\r\n"
    "\r\n"
    "\t\tconst resx = Math.round( this.resolution.x / this.downSampleRatio );\r\n"
    "\t\tconst resy = Math.round( this.resolution.y / this.downSampleRatio );\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskBuffer = new WebGLRenderTarget( this.resolution.x, this.resolution.y );\r\n"
    "\t\tthis.renderTargetMaskBuffer.texture.name = 'OutlinePass.mask';\r\n"
    "\t\tthis.renderTargetMaskBuffer.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tthis.depthMaterial = new MeshDepthMaterial();\r\n"
    "\t\tthis.depthMaterial.side = DoubleSide;\r\n"
    "\t\tthis.depthMaterial.depthPacking = RGBADepthPacking;\r\n"
    "\t\tthis.depthMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\tthis.prepareMaskMaterial = this._getPrepareMaskMaterial();\r\n"
    "\t\tthis.prepareMaskMaterial.side = DoubleSide;\r\n"
    "\t\tthis.prepareMaskMaterial.fragmentShader = replaceDepthToViewZ( this.prepareMaskMaterial.fragmentShader, this.renderCamera );\r\n"
    "\r\n"
    "\t\tthis.renderTargetDepthBuffer = new WebGLRenderTarget( this.resolution.x, this.resolution.y, { type: HalfFloatType } );\r\n"
    "\t\tthis.renderTargetDepthBuffer.texture.name = 'OutlinePass.depth';\r\n"
    "\t\tthis.renderTargetDepthBuffer.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.texture.name = 'OutlinePass.depthDownSample';\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tthis.renderTargetBlurBuffer1 = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetBlurBuffer1.texture.name = 'OutlinePass.blur1';\r\n"
    "\t\tthis.renderTargetBlurBuffer1.texture.generateMipmaps = false;\r\n"
    "\t\tthis.renderTargetBlurBuffer2 = new WebGLRenderTarget( Math.round( resx / 2 ), Math.round( resy / 2 ), { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetBlurBuffer2.texture.name = 'OutlinePass.blur2';\r\n"
    "\t\tthis.renderTargetBlurBuffer2.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tthis.edgeDetectionMaterial = this._getEdgeDetectionMaterial();\r\n"
    "\t\tthis.renderTargetEdgeBuffer1 = new WebGLRenderTarget( resx, resy, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.texture.name = 'OutlinePass.edge1';\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.texture.generateMipmaps = false;\r\n"
    "\t\tthis.renderTargetEdgeBuffer2 = new WebGLRenderTarget( Math.round( resx / 2 ), Math.round( resy / 2 ), { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.texture.name = 'OutlinePass.edge2';\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.texture.generateMipmaps = false;\r\n"
    "\r\n"
    "\t\tconst MAX_EDGE_THICKNESS = 4;\r\n"
    "\t\tconst MAX_EDGE_GLOW = 4;\r\n"
    "\r\n"
    "\t\tthis.separableBlurMaterial1 = this._getSeparableBlurMaterial( MAX_EDGE_THICKNESS );\r\n"
    "\t\tthis.separableBlurMaterial1.uniforms[ 'texSize' ].value.set( resx, resy );\r\n"
    "\t\tthis.separableBlurMaterial1.uniforms[ 'kernelRadius' ].value = 1;\r\n"
    "\t\tthis.separableBlurMaterial2 = this._getSeparableBlurMaterial( MAX_EDGE_GLOW );\r\n"
    "\t\tthis.separableBlurMaterial2.uniforms[ 'texSize' ].value.set( Math.round( resx / 2 ), Math.round( resy / 2 ) );\r\n"
    "\t\tthis.separableBlurMaterial2.uniforms[ 'kernelRadius' ].value = MAX_EDGE_GLOW;\r\n"
    "\r\n"
    "\t\t// Overlay material\r\n"
    "\t\tthis.overlayMaterial = this._getOverlayMaterial();\r\n"
    "\r\n"
    "\t\t// copy material\r\n"
    "\r\n"
    "\t\tconst copyShader = CopyShader;\r\n"
    "\r\n"
    "\t\tthis.copyUniforms = UniformsUtils.clone( copyShader.uniforms );\r\n"
    "\r\n"
    "\t\tthis.materialCopy = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: this.copyUniforms,\r\n"
    "\t\t\tvertexShader: copyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: copyShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis.enabled = true;\r\n"
    "\t\tthis.needsSwap = false;\r\n"
    "\r\n"
    "\t\tthis._oldClearColor = new Color();\r\n"
    "\t\tthis.oldClearAlpha = 1;\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t\tthis.tempPulseColor1 = new Color();\r\n"
    "\t\tthis.tempPulseColor2 = new Color();\r\n"
    "\t\tthis.textureMatrix = new Matrix4();\r\n"
    "\r\n"
    "\t\tfunction replaceDepthToViewZ( string, camera ) {\r\n"
    "\r\n"
    "\t\t\tconst type = camera.isPerspectiveCamera ? 'perspective' : 'orthographic';\r\n"
    "\r\n"
    "\t\t\treturn string.replace( /DEPTH_TO_VIEW_Z/g, type + 'DepthToViewZ' );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskBuffer.dispose();\r\n"
    "\t\tthis.renderTargetDepthBuffer.dispose();\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.dispose();\r\n"
    "\t\tthis.renderTargetBlurBuffer1.dispose();\r\n"
    "\t\tthis.renderTargetBlurBuffer2.dispose();\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.dispose();\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.dispose();\r\n"
    "\r\n"
    "\t\tthis.depthMaterial.dispose();\r\n"
    "\t\tthis.prepareMaskMaterial.dispose();\r\n"
    "\t\tthis.edgeDetectionMaterial.dispose();\r\n"
    "\t\tthis.separableBlurMaterial1.dispose();\r\n"
    "\t\tthis.separableBlurMaterial2.dispose();\r\n"
    "\t\tthis.overlayMaterial.dispose();\r\n"
    "\t\tthis.materialCopy.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the size of the pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} width - The width to set.\r\n"
    "\t * @param {number} height - The height to set.\r\n"
    "\t */\r\n"
    "\tsetSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskBuffer.setSize( width, height );\r\n"
    "\t\tthis.renderTargetDepthBuffer.setSize( width, height );\r\n"
    "\r\n"
    "\t\tlet resx = Math.round( width / this.downSampleRatio );\r\n"
    "\t\tlet resy = Math.round( height / this.downSampleRatio );\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetBlurBuffer1.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.setSize( resx, resy );\r\n"
    "\t\tthis.separableBlurMaterial1.uniforms[ 'texSize' ].value.set( resx, resy );\r\n"
    "\r\n"
    "\t\tresx = Math.round( resx / 2 );\r\n"
    "\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\tthis.renderTargetBlurBuffer2.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.setSize( resx, resy );\r\n"
    "\r\n"
    "\t\tthis.separableBlurMaterial2.uniforms[ 'texSize' ].value.set( resx, resy );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the Outline pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer, deltaTime, maskActive ) {\r\n"
    "\r\n"
    "\t\tif ( this.selectedObjects.length > 0 ) {\r\n"
    "\r\n"
    "\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\t\tthis.oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( 0xffffff, 1 );\r\n"
    "\r\n"
    "\t\t\tthis._updateSelectionCache();\r\n"
    "\r\n"
    "\t\t\t// Make selected objects invisible\r\n"
    "\t\t\tthis._changeVisibilityOfSelectedObjects( false );\r\n"
    "\r\n"
    "\t\t\tconst currentBackground = this.renderScene.background;\r\n"
    "\t\t\tconst currentOverrideMaterial = this.renderScene.overrideMaterial;\r\n"
    "\t\t\tthis.renderScene.background = null;\r\n"
    "\r\n"
    "\t\t\t// 1. Draw Non Selected objects in the depth buffer\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = this.depthMaterial;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetDepthBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\trenderer.render( this.renderScene, this.renderCamera );\r\n"
    "\r\n"
    "\t\t\t// Make selected objects visible\r\n"
    "\t\t\tthis._changeVisibilityOfSelectedObjects( true );\r\n"
    "\t\t\tthis._visibilityCache.clear();\r\n"
    "\r\n"
    "\t\t\t// Update Texture Matrix for Depth compare\r\n"
    "\t\t\tthis._updateTextureMatrix();\r\n"
    "\r\n"
    "\t\t\t// Make non selected objects invisible, and draw only the selected objects, by comparing the depth buffer of non selected objects\r\n"
    "\t\t\tthis._changeVisibilityOfNonSelectedObjects( false );\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = this.prepareMaskMaterial;\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'cameraNearFar' ].value.set( this.renderCamera.near, this.renderCamera.far );\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'depthTexture' ].value = this.renderTargetDepthBuffer.texture;\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'textureMatrix' ].value = this.textureMatrix;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetMaskBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\trenderer.render( this.renderScene, this.renderCamera );\r\n"
    "\t\t\tthis._changeVisibilityOfNonSelectedObjects( true );\r\n"
    "\t\t\tthis._visibilityCache.clear();\r\n"
    "\t\t\tthis._selectionCache.clear();\r\n"
    "\r\n"
    "\t\t\tthis.renderScene.background = currentBackground;\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = currentOverrideMaterial;\r\n"
    "\r\n"
    "\t\t\t// 2. Downsample to Half resolution\r\n"
    "\t\t\tthis._fsQuad.material = this.materialCopy;\r\n"
    "\t\t\tthis.copyUniforms[ 'tDiffuse' ].value = this.renderTargetMaskBuffer.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetMaskDownSampleBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tthis.tempPulseColor1.copy( this.visibleEdgeColor );\r\n"
    "\t\t\tthis.tempPulseColor2.copy( this.hiddenEdgeColor );\r\n"
    "\r\n"
    "\t\t\tif ( this.pulsePeriod > 0 ) {\r\n"
    "\r\n"
    "\t\t\t\tconst scalar = ( 1 + 0.25 ) / 2 + Math.cos( performance.now() * 0.01 / this.pulsePeriod ) * ( 1.0 - 0.25 ) / 2;\r\n"
    "\t\t\t\tthis.tempPulseColor1.multiplyScalar( scalar );\r\n"
    "\t\t\t\tthis.tempPulseColor2.multiplyScalar( scalar );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\t// 3. Apply Edge Detection Pass\r\n"
    "\t\t\tthis._fsQuad.material = this.edgeDetectionMaterial;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'maskTexture' ].value = this.renderTargetMaskDownSampleBuffer.texture;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'texSize' ].value.set( this.renderTargetMaskDownSampleBuffer.width, this.renderTargetMaskDownSampleBuffer.height );\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'visibleEdgeColor' ].value = this.tempPulseColor1;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'hiddenEdgeColor' ].value = this.tempPulseColor2;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// 4. Apply Blur on Half res\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterial1;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'colorTexture' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionX;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'kernelRadius' ].value = this.edgeThickness;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetBlurBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'colorTexture' ].value = this.renderTargetBlurBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// Apply Blur on quarter res\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterial2;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'colorTexture' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionX;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetBlurBuffer2 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'colorTexture' ].value = this.renderTargetBlurBuffer2.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer2 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// Blend it additively over the input texture\r\n"
    "\t\t\tthis._fsQuad.material = this.overlayMaterial;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'maskTexture' ].value = this.renderTargetMaskBuffer.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeTexture1' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeTexture2' ].value = this.renderTargetEdgeBuffer2.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'patternTexture' ].value = this.patternTexture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeStrength' ].value = this.edgeStrength;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeGlow' ].value = this.edgeGlow;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'usePatternTexture' ].value = this.usePatternTexture;\r\n"
    "\r\n"
    "\r\n"
    "\t\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( readBuffer );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this._oldClearColor, this.oldClearAlpha );\r\n"
    "\t\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this.materialCopy;\r\n"
    "\t\t\tthis.copyUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_updateSelectionCache() {\r\n"
    "\r\n"
    "\t\tconst cache = this._selectionCache;\r\n"
    "\r\n"
    "\t\tfunction gatherSelectedMeshesCallBack( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( object.isMesh ) cache.add( object );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tcache.clear();\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.selectedObjects.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst selectedObject = this.selectedObjects[ i ];\r\n"
    "\t\t\tselectedObject.traverse( gatherSelectedMeshesCallBack );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_changeVisibilityOfSelectedObjects( bVisible ) {\r\n"
    "\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tfor ( const mesh of this._selectionCache ) {\r\n"
    "\r\n"
    "\t\t\tif ( bVisible === true ) {\r\n"
    "\r\n"
    "\t\t\t\tmesh.visible = cache.get( mesh );\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tcache.set( mesh, mesh.visible );\r\n"
    "\t\t\t\tmesh.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_changeVisibilityOfNonSelectedObjects( bVisible ) {\r\n"
    "\r\n"
    "\t\tconst visibilityCache = this._visibilityCache;\r\n"
    "\t\tconst selectionCache = this._selectionCache;\r\n"
    "\r\n"
    "\t\tfunction VisibilityChangeCallBack( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( object.isPoints || object.isLine || object.isLine2 ) {\r\n"
    "\r\n"
    "\t\t\t\t// the visibility of points and lines is always set to false in order to\r\n"
    "\t\t\t\t// not affect the outline computation\r\n"
    "\r\n"
    "\t\t\t\tif ( bVisible === true ) {\r\n"
    "\r\n"
    "\t\t\t\t\tobject.visible = visibilityCache.get( object ); // restore\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tvisibilityCache.set( object, object.visible );\r\n"
    "\t\t\t\t\tobject.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t} else if ( object.isMesh || object.isSprite ) {\r\n"
    "\r\n"
    "\t\t\t\t// only meshes and sprites are supported by OutlinePass\r\n"
    "\r\n"
    "\t\t\t\tif ( ! selectionCache.has( object ) ) {\r\n"
    "\r\n"
    "\t\t\t\t\tconst visibility = object.visible;\r\n"
    "\r\n"
    "\t\t\t\t\tif ( bVisible === false || visibilityCache.get( object ) === true ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tobject.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tvisibilityCache.set( object, visibility );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.renderScene.traverse( VisibilityChangeCallBack );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_updateTextureMatrix() {\r\n"
    "\r\n"
    "\t\tthis.textureMatrix.set( 0.5, 0.0, 0.0, 0.5,\r\n"
    "\t\t\t0.0, 0.5, 0.0, 0.5,\r\n"
    "\t\t\t0.0, 0.0, 0.5, 0.5,\r\n"
    "\t\t\t0.0, 0.0, 0.0, 1.0 );\r\n"
    "\t\tthis.textureMatrix.multiply( this.renderCamera.projectionMatrix );\r\n"
    "\t\tthis.textureMatrix.multiply( this.renderCamera.matrixWorldInverse );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getPrepareMaskMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'depthTexture': { value: null },\r\n"
    "\t\t\t\t'cameraNearFar': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'textureMatrix': { value: null }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`#include <batching_pars_vertex>\r\n"
    "\t\t\t\t#include <morphtarget_pars_vertex>\r\n"
    "\t\t\t\t#include <skinning_pars_vertex>\r\n"
    "\r\n"
    "\t\t\t\tvarying vec4 projTexCoord;\r\n"
    "\t\t\t\tvarying vec4 vPosition;\r\n"
    "\t\t\t\tuniform mat4 textureMatrix;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\t#include <batching_vertex>\r\n"
    "\t\t\t\t\t#include <skinbase_vertex>\r\n"
    "\t\t\t\t\t#include <begin_vertex>\r\n"
    "\t\t\t\t\t#include <morphtarget_vertex>\r\n"
    "\t\t\t\t\t#include <skinning_vertex>\r\n"
    "\t\t\t\t\t#include <project_vertex>\r\n"
    "\r\n"
    "\t\t\t\t\tvPosition = mvPosition;\r\n"
    "\r\n"
    "\t\t\t\t\tvec4 worldPosition = vec4( transformed, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t\t#ifdef USE_INSTANCING\r\n"
    "\r\n"
    "\t\t\t\t\t\tworldPosition = instanceMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t\t#endif\r\n"
    "\r\n"
    "\t\t\t\t\tworldPosition = modelMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t\tprojTexCoord = textureMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`#include <packing>\r\n"
    "\t\t\t\tvarying vec4 vPosition;\r\n"
    "\t\t\t\tvarying vec4 projTexCoord;\r\n"
    "\t\t\t\tuniform sampler2D depthTexture;\r\n"
    "\t\t\t\tuniform vec2 cameraNearFar;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat depth = unpackRGBAToDepth(texture2DProj( depthTexture, projTexCoord ));\r\n"
    "\t\t\t\t\tfloat viewZ = - DEPTH_TO_VIEW_Z( depth, cameraNearFar.x, cameraNearFar.y );\r\n"
    "\t\t\t\t\tfloat depthTest = (-vPosition.z > viewZ) ? 1.0 : 0.0;\r\n"
    "\t\t\t\t\tgl_FragColor = vec4(0.0, depthTest, 1.0, 1.0);\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getEdgeDetectionMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'maskTexture': { value: null },\r\n"
    "\t\t\t\t'texSize': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'visibleEdgeColor': { value: new Vector3( 1.0, 1.0, 1.0 ) },\r\n"
    "\t\t\t\t'hiddenEdgeColor': { value: new Vector3( 1.0, 1.0, 1.0 ) },\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D maskTexture;\r\n"
    "\t\t\t\tuniform vec2 texSize;\r\n"
    "\t\t\t\tuniform vec3 visibleEdgeColor;\r\n"
    "\t\t\t\tuniform vec3 hiddenEdgeColor;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\r\n"
    "\t\t\t\t\tvec4 uvOffset = vec4(1.0, 0.0, 0.0, 1.0) * vec4(invSize, invSize);\r\n"
    "\t\t\t\t\tvec4 c1 = texture2D( maskTexture, vUv + uvOffset.xy);\r\n"
    "\t\t\t\t\tvec4 c2 = texture2D( maskTexture, vUv - uvOffset.xy);\r\n"
    "\t\t\t\t\tvec4 c3 = texture2D( maskTexture, vUv + uvOffset.yw);\r\n"
    "\t\t\t\t\tvec4 c4 = texture2D( maskTexture, vUv - uvOffset.yw);\r\n"
    "\t\t\t\t\tfloat diff1 = (c1.r - c2.r)*0.5;\r\n"
    "\t\t\t\t\tfloat diff2 = (c3.r - c4.r)*0.5;\r\n"
    "\t\t\t\t\tfloat d = length( vec2(diff1, diff2) );\r\n"
    "\t\t\t\t\tfloat a1 = min(c1.g, c2.g);\r\n"
    "\t\t\t\t\tfloat a2 = min(c3.g, c4.g);\r\n"
    "\t\t\t\t\tfloat visibilityFactor = min(a1, a2);\r\n"
    "\t\t\t\t\tvec3 edgeColor = 1.0 - visibilityFactor > 0.001 ? visibleEdgeColor : hiddenEdgeColor;\r\n"
    "\t\t\t\t\tgl_FragColor = vec4(edgeColor, 1.0) * vec4(d);\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getSeparableBlurMaterial( maxRadius ) {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'MAX_RADIUS': maxRadius,\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'colorTexture': { value: null },\r\n"
    "\t\t\t\t'texSize': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'direction': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'kernelRadius': { value: 1.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`#include <common>\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\t\t\t\tuniform sampler2D colorTexture;\r\n"
    "\t\t\t\tuniform vec2 texSize;\r\n"
    "\t\t\t\tuniform vec2 direction;\r\n"
    "\t\t\t\tuniform float kernelRadius;\r\n"
    "\r\n"
    "\t\t\t\tfloat gaussianPdf(in float x, in float sigma) {\r\n"
    "\t\t\t\t\treturn 0.39894 * exp( -0.5 * x * x/( sigma * sigma))/sigma;\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\r\n"
    "\t\t\t\t\tfloat sigma = kernelRadius/2.0;\r\n"
    "\t\t\t\t\tfloat weightSum = gaussianPdf(0.0, sigma);\r\n"
    "\t\t\t\t\tvec4 diffuseSum = texture2D( colorTexture, vUv) * weightSum;\r\n"
    "\t\t\t\t\tvec2 delta = direction * invSize * kernelRadius/float(MAX_RADIUS);\r\n"
    "\t\t\t\t\tvec2 uvOffset = delta;\r\n"
    "\t\t\t\t\tfor( int i = 1; i <= MAX_RADIUS; i ++ ) {\r\n"
    "\t\t\t\t\t\tfloat x = kernelRadius * float(i) / float(MAX_RADIUS);\r\n"
    "\t\t\t\t\t\tfloat w = gaussianPdf(x, sigma);\r\n"
    "\t\t\t\t\t\tvec4 sample1 = texture2D( colorTexture, vUv + uvOffset);\r\n"
    "\t\t\t\t\t\tvec4 sample2 = texture2D( colorTexture, vUv - uvOffset);\r\n"
    "\t\t\t\t\t\tdiffuseSum += ((sample1 + sample2) * w);\r\n"
    "\t\t\t\t\t\tweightSum += (2.0 * w);\r\n"
    "\t\t\t\t\t\tuvOffset += delta;\r\n"
    "\t\t\t\t\t}\r\n"
    "\t\t\t\t\tgl_FragColor = diffuseSum/weightSum;\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_getOverlayMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'maskTexture': { value: null },\r\n"
    "\t\t\t\t'edgeTexture1': { value: null },\r\n"
    "\t\t\t\t'edgeTexture2': { value: null },\r\n"
    "\t\t\t\t'patternTexture': { value: null },\r\n"
    "\t\t\t\t'edgeStrength': { value: 1.0 },\r\n"
    "\t\t\t\t'edgeGlow': { value: 1.0 },\r\n"
    "\t\t\t\t'usePatternTexture': { value: 0.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D maskTexture;\r\n"
    "\t\t\t\tuniform sampler2D edgeTexture1;\r\n"
    "\t\t\t\tuniform sampler2D edgeTexture2;\r\n"
    "\t\t\t\tuniform sampler2D patternTexture;\r\n"
    "\t\t\t\tuniform float edgeStrength;\r\n"
    "\t\t\t\tuniform float edgeGlow;\r\n"
    "\t\t\t\tuniform bool usePatternTexture;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec4 edgeValue1 = texture2D(edgeTexture1, vUv);\r\n"
    "\t\t\t\t\tvec4 edgeValue2 = texture2D(edgeTexture2, vUv);\r\n"
    "\t\t\t\t\tvec4 maskColor = texture2D(maskTexture, vUv);\r\n"
    "\t\t\t\t\tvec4 patternColor = texture2D(patternTexture, 6.0 * vUv);\r\n"
    "\t\t\t\t\tfloat visibilityFactor = 1.0 - maskColor.g > 0.0 ? 1.0 : 0.5;\r\n"
    "\t\t\t\t\tvec4 edgeValue = edgeValue1 + edgeValue2 * edgeGlow;\r\n"
    "\t\t\t\t\tvec4 finalColor = edgeStrength * maskColor.r * edgeValue;\r\n"
    "\t\t\t\t\tif(usePatternTexture)\r\n"
    "\t\t\t\t\t\tfinalColor += + visibilityFactor * (1.0 - maskColor.r) * (1.0 - patternColor.r);\r\n"
    "\t\t\t\t\tgl_FragColor = finalColor;\r\n"
    "\t\t\t\t}`,\r\n"
    "\t\t\tblending: AdditiveBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\ttransparent: true\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto disposeSource =
    "dispose() {\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskBuffer.dispose();\r\n"
    "\t\tthis.renderTargetDepthBuffer.dispose();\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.dispose();\r\n"
    "\t\tthis.renderTargetBlurBuffer1.dispose();\r\n"
    "\t\tthis.renderTargetBlurBuffer2.dispose();\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.dispose();\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.dispose();\r\n"
    "\r\n"
    "\t\tthis.depthMaterial.dispose();\r\n"
    "\t\tthis.prepareMaskMaterial.dispose();\r\n"
    "\t\tthis.edgeDetectionMaterial.dispose();\r\n"
    "\t\tthis.separableBlurMaterial1.dispose();\r\n"
    "\t\tthis.separableBlurMaterial2.dispose();\r\n"
    "\t\tthis.overlayMaterial.dispose();\r\n"
    "\t\tthis.materialCopy.dispose();\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}";

constexpr auto setSizeSource =
    "setSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.renderTargetMaskBuffer.setSize( width, height );\r\n"
    "\t\tthis.renderTargetDepthBuffer.setSize( width, height );\r\n"
    "\r\n"
    "\t\tlet resx = Math.round( width / this.downSampleRatio );\r\n"
    "\t\tlet resy = Math.round( height / this.downSampleRatio );\r\n"
    "\t\tthis.renderTargetMaskDownSampleBuffer.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetBlurBuffer1.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetEdgeBuffer1.setSize( resx, resy );\r\n"
    "\t\tthis.separableBlurMaterial1.uniforms[ 'texSize' ].value.set( resx, resy );\r\n"
    "\r\n"
    "\t\tresx = Math.round( resx / 2 );\r\n"
    "\t\tresy = Math.round( resy / 2 );\r\n"
    "\r\n"
    "\t\tthis.renderTargetBlurBuffer2.setSize( resx, resy );\r\n"
    "\t\tthis.renderTargetEdgeBuffer2.setSize( resx, resy );\r\n"
    "\r\n"
    "\t\tthis.separableBlurMaterial2.uniforms[ 'texSize' ].value.set( resx, resy );\r\n"
    "\r\n"
    "\t}";

constexpr auto renderSource =
    "render( renderer, writeBuffer, readBuffer, deltaTime, maskActive ) {\r\n"
    "\r\n"
    "\t\tif ( this.selectedObjects.length > 0 ) {\r\n"
    "\r\n"
    "\t\t\trenderer.getClearColor( this._oldClearColor );\r\n"
    "\t\t\tthis.oldClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\t\tconst oldAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( false );\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( 0xffffff, 1 );\r\n"
    "\r\n"
    "\t\t\tthis._updateSelectionCache();\r\n"
    "\r\n"
    "\t\t\t// Make selected objects invisible\r\n"
    "\t\t\tthis._changeVisibilityOfSelectedObjects( false );\r\n"
    "\r\n"
    "\t\t\tconst currentBackground = this.renderScene.background;\r\n"
    "\t\t\tconst currentOverrideMaterial = this.renderScene.overrideMaterial;\r\n"
    "\t\t\tthis.renderScene.background = null;\r\n"
    "\r\n"
    "\t\t\t// 1. Draw Non Selected objects in the depth buffer\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = this.depthMaterial;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetDepthBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\trenderer.render( this.renderScene, this.renderCamera );\r\n"
    "\r\n"
    "\t\t\t// Make selected objects visible\r\n"
    "\t\t\tthis._changeVisibilityOfSelectedObjects( true );\r\n"
    "\t\t\tthis._visibilityCache.clear();\r\n"
    "\r\n"
    "\t\t\t// Update Texture Matrix for Depth compare\r\n"
    "\t\t\tthis._updateTextureMatrix();\r\n"
    "\r\n"
    "\t\t\t// Make non selected objects invisible, and draw only the selected objects, by comparing the depth buffer of non selected objects\r\n"
    "\t\t\tthis._changeVisibilityOfNonSelectedObjects( false );\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = this.prepareMaskMaterial;\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'cameraNearFar' ].value.set( this.renderCamera.near, this.renderCamera.far );\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'depthTexture' ].value = this.renderTargetDepthBuffer.texture;\r\n"
    "\t\t\tthis.prepareMaskMaterial.uniforms[ 'textureMatrix' ].value = this.textureMatrix;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetMaskBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\trenderer.render( this.renderScene, this.renderCamera );\r\n"
    "\t\t\tthis._changeVisibilityOfNonSelectedObjects( true );\r\n"
    "\t\t\tthis._visibilityCache.clear();\r\n"
    "\t\t\tthis._selectionCache.clear();\r\n"
    "\r\n"
    "\t\t\tthis.renderScene.background = currentBackground;\r\n"
    "\t\t\tthis.renderScene.overrideMaterial = currentOverrideMaterial;\r\n"
    "\r\n"
    "\t\t\t// 2. Downsample to Half resolution\r\n"
    "\t\t\tthis._fsQuad.material = this.materialCopy;\r\n"
    "\t\t\tthis.copyUniforms[ 'tDiffuse' ].value = this.renderTargetMaskBuffer.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetMaskDownSampleBuffer );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\tthis.tempPulseColor1.copy( this.visibleEdgeColor );\r\n"
    "\t\t\tthis.tempPulseColor2.copy( this.hiddenEdgeColor );\r\n"
    "\r\n"
    "\t\t\tif ( this.pulsePeriod > 0 ) {\r\n"
    "\r\n"
    "\t\t\t\tconst scalar = ( 1 + 0.25 ) / 2 + Math.cos( performance.now() * 0.01 / this.pulsePeriod ) * ( 1.0 - 0.25 ) / 2;\r\n"
    "\t\t\t\tthis.tempPulseColor1.multiplyScalar( scalar );\r\n"
    "\t\t\t\tthis.tempPulseColor2.multiplyScalar( scalar );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t\t// 3. Apply Edge Detection Pass\r\n"
    "\t\t\tthis._fsQuad.material = this.edgeDetectionMaterial;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'maskTexture' ].value = this.renderTargetMaskDownSampleBuffer.texture;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'texSize' ].value.set( this.renderTargetMaskDownSampleBuffer.width, this.renderTargetMaskDownSampleBuffer.height );\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'visibleEdgeColor' ].value = this.tempPulseColor1;\r\n"
    "\t\t\tthis.edgeDetectionMaterial.uniforms[ 'hiddenEdgeColor' ].value = this.tempPulseColor2;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// 4. Apply Blur on Half res\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterial1;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'colorTexture' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionX;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'kernelRadius' ].value = this.edgeThickness;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetBlurBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'colorTexture' ].value = this.renderTargetBlurBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial1.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer1 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// Apply Blur on quarter res\r\n"
    "\t\t\tthis._fsQuad.material = this.separableBlurMaterial2;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'colorTexture' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionX;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetBlurBuffer2 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'colorTexture' ].value = this.renderTargetBlurBuffer2.texture;\r\n"
    "\t\t\tthis.separableBlurMaterial2.uniforms[ 'direction' ].value = OutlinePass.BlurDirectionY;\r\n"
    "\t\t\trenderer.setRenderTarget( this.renderTargetEdgeBuffer2 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\t// Blend it additively over the input texture\r\n"
    "\t\t\tthis._fsQuad.material = this.overlayMaterial;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'maskTexture' ].value = this.renderTargetMaskBuffer.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeTexture1' ].value = this.renderTargetEdgeBuffer1.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeTexture2' ].value = this.renderTargetEdgeBuffer2.texture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'patternTexture' ].value = this.patternTexture;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeStrength' ].value = this.edgeStrength;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'edgeGlow' ].value = this.edgeGlow;\r\n"
    "\t\t\tthis.overlayMaterial.uniforms[ 'usePatternTexture' ].value = this.usePatternTexture;\r\n"
    "\r\n"
    "\r\n"
    "\t\t\tif ( maskActive ) renderer.state.buffers.stencil.setTest( true );\r\n"
    "\r\n"
    "\t\t\trenderer.setRenderTarget( readBuffer );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( this._oldClearColor, this.oldClearAlpha );\r\n"
    "\t\t\trenderer.autoClear = oldAutoClear;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tif ( this.renderToScreen ) {\r\n"
    "\r\n"
    "\t\t\tthis._fsQuad.material = this.materialCopy;\r\n"
    "\t\t\tthis.copyUniforms[ 'tDiffuse' ].value = readBuffer.texture;\r\n"
    "\t\t\trenderer.setRenderTarget( null );\r\n"
    "\t\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto updateSelectionCacheSource =
    "_updateSelectionCache() {\r\n"
    "\r\n"
    "\t\tconst cache = this._selectionCache;\r\n"
    "\r\n"
    "\t\tfunction gatherSelectedMeshesCallBack( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( object.isMesh ) cache.add( object );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tcache.clear();\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < this.selectedObjects.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst selectedObject = this.selectedObjects[ i ];\r\n"
    "\t\t\tselectedObject.traverse( gatherSelectedMeshesCallBack );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto changeVisibilityOfSelectedObjectsSource =
    "_changeVisibilityOfSelectedObjects( bVisible ) {\r\n"
    "\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tfor ( const mesh of this._selectionCache ) {\r\n"
    "\r\n"
    "\t\t\tif ( bVisible === true ) {\r\n"
    "\r\n"
    "\t\t\t\tmesh.visible = cache.get( mesh );\r\n"
    "\r\n"
    "\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\tcache.set( mesh, mesh.visible );\r\n"
    "\t\t\t\tmesh.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto changeVisibilityOfNonSelectedObjectsSource =
    "_changeVisibilityOfNonSelectedObjects( bVisible ) {\r\n"
    "\r\n"
    "\t\tconst visibilityCache = this._visibilityCache;\r\n"
    "\t\tconst selectionCache = this._selectionCache;\r\n"
    "\r\n"
    "\t\tfunction VisibilityChangeCallBack( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( object.isPoints || object.isLine || object.isLine2 ) {\r\n"
    "\r\n"
    "\t\t\t\t// the visibility of points and lines is always set to false in order to\r\n"
    "\t\t\t\t// not affect the outline computation\r\n"
    "\r\n"
    "\t\t\t\tif ( bVisible === true ) {\r\n"
    "\r\n"
    "\t\t\t\t\tobject.visible = visibilityCache.get( object ); // restore\r\n"
    "\r\n"
    "\t\t\t\t} else {\r\n"
    "\r\n"
    "\t\t\t\t\tvisibilityCache.set( object, object.visible );\r\n"
    "\t\t\t\t\tobject.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t} else if ( object.isMesh || object.isSprite ) {\r\n"
    "\r\n"
    "\t\t\t\t// only meshes and sprites are supported by OutlinePass\r\n"
    "\r\n"
    "\t\t\t\tif ( ! selectionCache.has( object ) ) {\r\n"
    "\r\n"
    "\t\t\t\t\tconst visibility = object.visible;\r\n"
    "\r\n"
    "\t\t\t\t\tif ( bVisible === false || visibilityCache.get( object ) === true ) {\r\n"
    "\r\n"
    "\t\t\t\t\t\tobject.visible = bVisible;\r\n"
    "\r\n"
    "\t\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\t\tvisibilityCache.set( object, visibility );\r\n"
    "\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.renderScene.traverse( VisibilityChangeCallBack );\r\n"
    "\r\n"
    "\t}";

constexpr auto updateTextureMatrixSource =
    "_updateTextureMatrix() {\r\n"
    "\r\n"
    "\t\tthis.textureMatrix.set( 0.5, 0.0, 0.0, 0.5,\r\n"
    "\t\t\t0.0, 0.5, 0.0, 0.5,\r\n"
    "\t\t\t0.0, 0.0, 0.5, 0.5,\r\n"
    "\t\t\t0.0, 0.0, 0.0, 1.0 );\r\n"
    "\t\tthis.textureMatrix.multiply( this.renderCamera.projectionMatrix );\r\n"
    "\t\tthis.textureMatrix.multiply( this.renderCamera.matrixWorldInverse );\r\n"
    "\r\n"
    "\t}";

constexpr auto getPrepareMaskMaterialSource =
    "_getPrepareMaskMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'depthTexture': { value: null },\r\n"
    "\t\t\t\t'cameraNearFar': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'textureMatrix': { value: null }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`#include <batching_pars_vertex>\r\n"
    "\t\t\t\t#include <morphtarget_pars_vertex>\r\n"
    "\t\t\t\t#include <skinning_pars_vertex>\r\n"
    "\r\n"
    "\t\t\t\tvarying vec4 projTexCoord;\r\n"
    "\t\t\t\tvarying vec4 vPosition;\r\n"
    "\t\t\t\tuniform mat4 textureMatrix;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\t#include <batching_vertex>\r\n"
    "\t\t\t\t\t#include <skinbase_vertex>\r\n"
    "\t\t\t\t\t#include <begin_vertex>\r\n"
    "\t\t\t\t\t#include <morphtarget_vertex>\r\n"
    "\t\t\t\t\t#include <skinning_vertex>\r\n"
    "\t\t\t\t\t#include <project_vertex>\r\n"
    "\r\n"
    "\t\t\t\t\tvPosition = mvPosition;\r\n"
    "\r\n"
    "\t\t\t\t\tvec4 worldPosition = vec4( transformed, 1.0 );\r\n"
    "\r\n"
    "\t\t\t\t\t#ifdef USE_INSTANCING\r\n"
    "\r\n"
    "\t\t\t\t\t\tworldPosition = instanceMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t\t#endif\r\n"
    "\r\n"
    "\t\t\t\t\tworldPosition = modelMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t\tprojTexCoord = textureMatrix * worldPosition;\r\n"
    "\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`#include <packing>\r\n"
    "\t\t\t\tvarying vec4 vPosition;\r\n"
    "\t\t\t\tvarying vec4 projTexCoord;\r\n"
    "\t\t\t\tuniform sampler2D depthTexture;\r\n"
    "\t\t\t\tuniform vec2 cameraNearFar;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\r\n"
    "\t\t\t\t\tfloat depth = unpackRGBAToDepth(texture2DProj( depthTexture, projTexCoord ));\r\n"
    "\t\t\t\t\tfloat viewZ = - DEPTH_TO_VIEW_Z( depth, cameraNearFar.x, cameraNearFar.y );\r\n"
    "\t\t\t\t\tfloat depthTest = (-vPosition.z > viewZ) ? 1.0 : 0.0;\r\n"
    "\t\t\t\t\tgl_FragColor = vec4(0.0, depthTest, 1.0, 1.0);\r\n"
    "\r\n"
    "\t\t\t\t}`\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";

constexpr auto getEdgeDetectionMaterialSource =
    "_getEdgeDetectionMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'maskTexture': { value: null },\r\n"
    "\t\t\t\t'texSize': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'visibleEdgeColor': { value: new Vector3( 1.0, 1.0, 1.0 ) },\r\n"
    "\t\t\t\t'hiddenEdgeColor': { value: new Vector3( 1.0, 1.0, 1.0 ) },\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D maskTexture;\r\n"
    "\t\t\t\tuniform vec2 texSize;\r\n"
    "\t\t\t\tuniform vec3 visibleEdgeColor;\r\n"
    "\t\t\t\tuniform vec3 hiddenEdgeColor;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\r\n"
    "\t\t\t\t\tvec4 uvOffset = vec4(1.0, 0.0, 0.0, 1.0) * vec4(invSize, invSize);\r\n"
    "\t\t\t\t\tvec4 c1 = texture2D( maskTexture, vUv + uvOffset.xy);\r\n"
    "\t\t\t\t\tvec4 c2 = texture2D( maskTexture, vUv - uvOffset.xy);\r\n"
    "\t\t\t\t\tvec4 c3 = texture2D( maskTexture, vUv + uvOffset.yw);\r\n"
    "\t\t\t\t\tvec4 c4 = texture2D( maskTexture, vUv - uvOffset.yw);\r\n"
    "\t\t\t\t\tfloat diff1 = (c1.r - c2.r)*0.5;\r\n"
    "\t\t\t\t\tfloat diff2 = (c3.r - c4.r)*0.5;\r\n"
    "\t\t\t\t\tfloat d = length( vec2(diff1, diff2) );\r\n"
    "\t\t\t\t\tfloat a1 = min(c1.g, c2.g);\r\n"
    "\t\t\t\t\tfloat a2 = min(c3.g, c4.g);\r\n"
    "\t\t\t\t\tfloat visibilityFactor = min(a1, a2);\r\n"
    "\t\t\t\t\tvec3 edgeColor = 1.0 - visibilityFactor > 0.001 ? visibleEdgeColor : hiddenEdgeColor;\r\n"
    "\t\t\t\t\tgl_FragColor = vec4(edgeColor, 1.0) * vec4(d);\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";

constexpr auto getSeparableBlurMaterialSource =
    "_getSeparableBlurMaterial( maxRadius ) {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tdefines: {\r\n"
    "\t\t\t\t'MAX_RADIUS': maxRadius,\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'colorTexture': { value: null },\r\n"
    "\t\t\t\t'texSize': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'direction': { value: new Vector2( 0.5, 0.5 ) },\r\n"
    "\t\t\t\t'kernelRadius': { value: 1.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`#include <common>\r\n"
    "\t\t\t\tvarying vec2 vUv;\r\n"
    "\t\t\t\tuniform sampler2D colorTexture;\r\n"
    "\t\t\t\tuniform vec2 texSize;\r\n"
    "\t\t\t\tuniform vec2 direction;\r\n"
    "\t\t\t\tuniform float kernelRadius;\r\n"
    "\r\n"
    "\t\t\t\tfloat gaussianPdf(in float x, in float sigma) {\r\n"
    "\t\t\t\t\treturn 0.39894 * exp( -0.5 * x * x/( sigma * sigma))/sigma;\r\n"
    "\t\t\t\t}\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec2 invSize = 1.0 / texSize;\r\n"
    "\t\t\t\t\tfloat sigma = kernelRadius/2.0;\r\n"
    "\t\t\t\t\tfloat weightSum = gaussianPdf(0.0, sigma);\r\n"
    "\t\t\t\t\tvec4 diffuseSum = texture2D( colorTexture, vUv) * weightSum;\r\n"
    "\t\t\t\t\tvec2 delta = direction * invSize * kernelRadius/float(MAX_RADIUS);\r\n"
    "\t\t\t\t\tvec2 uvOffset = delta;\r\n"
    "\t\t\t\t\tfor( int i = 1; i <= MAX_RADIUS; i ++ ) {\r\n"
    "\t\t\t\t\t\tfloat x = kernelRadius * float(i) / float(MAX_RADIUS);\r\n"
    "\t\t\t\t\t\tfloat w = gaussianPdf(x, sigma);\r\n"
    "\t\t\t\t\t\tvec4 sample1 = texture2D( colorTexture, vUv + uvOffset);\r\n"
    "\t\t\t\t\t\tvec4 sample2 = texture2D( colorTexture, vUv - uvOffset);\r\n"
    "\t\t\t\t\t\tdiffuseSum += ((sample1 + sample2) * w);\r\n"
    "\t\t\t\t\t\tweightSum += (2.0 * w);\r\n"
    "\t\t\t\t\t\tuvOffset += delta;\r\n"
    "\t\t\t\t\t}\r\n"
    "\t\t\t\t\tgl_FragColor = diffuseSum/weightSum;\r\n"
    "\t\t\t\t}`\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";

constexpr auto getOverlayMaterialSource =
    "_getOverlayMaterial() {\r\n"
    "\r\n"
    "\t\treturn new ShaderMaterial( {\r\n"
    "\r\n"
    "\t\t\tuniforms: {\r\n"
    "\t\t\t\t'maskTexture': { value: null },\r\n"
    "\t\t\t\t'edgeTexture1': { value: null },\r\n"
    "\t\t\t\t'edgeTexture2': { value: null },\r\n"
    "\t\t\t\t'patternTexture': { value: null },\r\n"
    "\t\t\t\t'edgeStrength': { value: 1.0 },\r\n"
    "\t\t\t\t'edgeGlow': { value: 1.0 },\r\n"
    "\t\t\t\t'usePatternTexture': { value: 0.0 }\r\n"
    "\t\t\t},\r\n"
    "\r\n"
    "\t\t\tvertexShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvUv = uv;\r\n"
    "\t\t\t\t\tgl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );\r\n"
    "\t\t\t\t}`,\r\n"
    "\r\n"
    "\t\t\tfragmentShader:\r\n"
    "\t\t\t\t`varying vec2 vUv;\r\n"
    "\r\n"
    "\t\t\t\tuniform sampler2D maskTexture;\r\n"
    "\t\t\t\tuniform sampler2D edgeTexture1;\r\n"
    "\t\t\t\tuniform sampler2D edgeTexture2;\r\n"
    "\t\t\t\tuniform sampler2D patternTexture;\r\n"
    "\t\t\t\tuniform float edgeStrength;\r\n"
    "\t\t\t\tuniform float edgeGlow;\r\n"
    "\t\t\t\tuniform bool usePatternTexture;\r\n"
    "\r\n"
    "\t\t\t\tvoid main() {\r\n"
    "\t\t\t\t\tvec4 edgeValue1 = texture2D(edgeTexture1, vUv);\r\n"
    "\t\t\t\t\tvec4 edgeValue2 = texture2D(edgeTexture2, vUv);\r\n"
    "\t\t\t\t\tvec4 maskColor = texture2D(maskTexture, vUv);\r\n"
    "\t\t\t\t\tvec4 patternColor = texture2D(patternTexture, 6.0 * vUv);\r\n"
    "\t\t\t\t\tfloat visibilityFactor = 1.0 - maskColor.g > 0.0 ? 1.0 : 0.5;\r\n"
    "\t\t\t\t\tvec4 edgeValue = edgeValue1 + edgeValue2 * edgeGlow;\r\n"
    "\t\t\t\t\tvec4 finalColor = edgeStrength * maskColor.r * edgeValue;\r\n"
    "\t\t\t\t\tif(usePatternTexture)\r\n"
    "\t\t\t\t\t\tfinalColor += + visibilityFactor * (1.0 - maskColor.r) * (1.0 - patternColor.r);\r\n"
    "\t\t\t\t\tgl_FragColor = finalColor;\r\n"
    "\t\t\t\t}`,\r\n"
    "\t\t\tblending: AdditiveBlending,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\ttransparent: true\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}";

void method(JSValue prototype, const char* name, unsigned arity, JSValue::NativeFunction body,
            const char* source, const Args& captures = {}) {
    auto function = JSValue::function(body, captures, name, arity);
    function.setFunctionSourceText(source);
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeOutlinePassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "OutlinePass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {
        home, CopyShader::nativeCopyShader().get("CopyShader")
    }, "OutlinePass", 4);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "dispose", 0, dispose, disposeSource);
    method(prototype, "setSize", 2, setSize, setSizeSource);
    method(prototype, "render", 5, render, renderSource, {home});
    method(prototype, "_updateSelectionCache", 0, updateSelectionCache, updateSelectionCacheSource);
    method(prototype, "_changeVisibilityOfSelectedObjects", 1, changeVisibilityOfSelectedObjects,
           changeVisibilityOfSelectedObjectsSource);
    method(prototype, "_changeVisibilityOfNonSelectedObjects", 1, changeVisibilityOfNonSelectedObjects,
           changeVisibilityOfNonSelectedObjectsSource);
    method(prototype, "_updateTextureMatrix", 0, updateTextureMatrix, updateTextureMatrixSource);
    method(prototype, "_getPrepareMaskMaterial", 0, getPrepareMaskMaterial, getPrepareMaskMaterialSource);
    method(prototype, "_getEdgeDetectionMaterial", 0, getEdgeDetectionMaterial, getEdgeDetectionMaterialSource);
    method(prototype, "_getSeparableBlurMaterial", 1, getSeparableBlurMaterial, getSeparableBlurMaterialSource);
    method(prototype, "_getOverlayMaterial", 0, getOverlayMaterial, getOverlayMaterialSource);
    const auto vector2 = nativeVector2Constructor();
    constructor.set("BlurDirectionX", vector2.construct({1, 0}));
    constructor.set("BlurDirectionY", vector2.construct({0, 1}));

    auto module = JSValue::object();
    module.set("OutlinePass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeOutlinePassBinding(const std::string& name) {
    return nativeOutlinePassModule().get(name);
}

JSValue nativeOutlinePassConstructor() {
    return nativeOutlinePassBinding("OutlinePass");
}
