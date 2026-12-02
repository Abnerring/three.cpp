#include "tsl/lighting/LightProbeGridNode.h"

#include "math/Vector3.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Texture3DNode.h"
#include "nodes/core/ArrayNode.h"
#include "nodes/core/Node.h"
#include "nodes/core/UniformNode.h"
#include "nodes/functions/material/getShIrradianceAt.h"
#include "nodes/lighting/AnalyticLightNode.h"
#include "nodes/lighting/LightingNodeRuntime.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/utils/UtilityNodeRuntime.h"

namespace {
using namespace LightingNodeRuntime;
using namespace UtilityNodeRuntime;

JSValue update(const JSValue& self, const Args&, const Args&) {
    const auto light = self.get("light");
    if (light.isNull() || light.isUndefined()) return {};

    invoke(self.get("_min").get("value"), "copy")({light.get("boundingBox").get("min")});
    invoke(self.get("_max").get("value"), "copy")({light.get("boundingBox").get("max")});
    invoke(self.get("_resolution").get("value"), "copy")({light.get("resolution")});
    self.get("_intensity").set("value", light.get("intensity"));
    self.get("_falloff").set("value", light.get("falloff"));
    return {};
}

JSValue evaluateGridIrradiance(const JSValue& atlas, const JSValue& uvw, const JSValue& resolution,
                               const JSValue& normal) {
    const auto vec3 = nativeTSLBaseBinding("vec3");
    const auto nz = resolution.get("z");
    const auto paddedSlices = invoke(nz, "add")({JSValue(2.0)});
    const auto atlasDepth = invoke(paddedSlices, "mul")({JSValue(7.0)});
    const auto uvZBase = invoke(invoke(uvw.get("z"), "mul")({nz}), "add")({JSValue(1.0)});
    const auto slice = [&](double index) {
        const auto z = invoke(uvZBase, "add")({invoke(paddedSlices, "mul")({JSValue(index)})});
        const auto coordinate = vec3.call({}, {uvw.get("xy"), invoke(z, "div")({atlasDepth})});
        return invoke(atlas, "sample")({coordinate});
    };

    const auto s0 = slice(0.0);
    const auto s1 = slice(1.0);
    const auto s2 = slice(2.0);
    const auto s3 = slice(3.0);
    const auto s4 = slice(4.0);
    const auto s5 = slice(5.0);
    const auto s6 = slice(6.0);

    const auto sh = nativeArrayNodeBinding("array").call({}, {
        s0.get("xyz"),
        vec3.call({}, {s0.get("w"), s1.get("xy")}),
        vec3.call({}, {s1.get("zw"), s2.get("x")}),
        s2.get("yzw"),
        s3.get("xyz"),
        vec3.call({}, {s3.get("w"), s4.get("xy")}),
        vec3.call({}, {s4.get("zw"), s5.get("x")}),
        s5.get("yzw"),
        s6.get("xyz")
    });
    const auto irradiance = nativeGetShIrradianceAt().call({}, {normal, sh});
    const auto zero = vec3.call({}, {JSValue(0.0)});
    return invoke(irradiance, "max")({zero});
}

JSValue setup(const JSValue& self, const Args& args, const Args&) {
    const auto builder = arg(args, 0);
    const auto light = self.get("light");
    if (light.isNull() || light.isUndefined() || light.get("texture").isNull()) return {};

    const auto positionWorld = nativePositionBinding("positionWorld");
    const auto normalWorld = nativeNormalBinding("normalWorld");
    const auto min = self.get("_min");
    const auto max = self.get("_max");
    const auto resolution = self.get("_resolution");
    const auto range = invoke(max, "sub")({min});
    const auto resolutionMinusOne = invoke(resolution, "sub")({JSValue(1.0)});
    const auto spacing = invoke(range, "div")({resolutionMinusOne});
    const auto samplePosition = invoke(
        invoke(positionWorld, "add")({invoke(invoke(normalWorld, "mul")({spacing}), "mul")({JSValue(0.5)})}),
        "sub")({min});
    const auto uvw = invoke(
        invoke(invoke(samplePosition, "div")({range}), "clamp")({JSValue(0.0), JSValue(1.0)}),
        "mul")({resolutionMinusOne});
    const auto centeredUVW = invoke(invoke(uvw, "div")({resolution}), "add")({
        invoke(nativeTSLBaseBinding("vec3").call({}, {JSValue(0.5)}), "div")({resolution})});
    const auto atlas = nativeTexture3DNodeBinding("texture3D").call({}, {light.get("texture")});
    auto irradiance = evaluateGridIrradiance(atlas, centeredUVW, resolution, normalWorld);
    irradiance = invoke(irradiance, "mul")({self.get("_intensity")});

    if (light.get("falloff").toNumber() > 0.0) {
        const auto outside = invoke(
            invoke(min, "sub")({positionWorld}), "max")({JSValue(0.0)});
        const auto other = invoke(
            invoke(positionWorld, "sub")({max}), "max")({JSValue(0.0)});
        const auto distance = invoke(invoke(outside, "add")({other}), "length")();
        const auto weight = invoke(
            invoke(distance, "smoothstep")({JSValue(0.0), self.get("_falloff")}), "oneMinus")();
        irradiance = invoke(irradiance, "mul")({weight});
    }

    invoke(builder.get("context").get("irradiance"), "addAssign")({irradiance});
    return {};
}

}  // namespace

JSValue nativeLightProbeGridNodeModule() {
    static thread_local JSWeakValue cached;
    if (const auto module = cached.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "LightProbeGridNode module");

    nativeAnalyticLightNodeModule();
    nativeArrayNodeModule();
    nativeTexture3DNodeModule();
    nativeGetShIrradianceAtModule();
    nativeNormalModule();
    nativePositionModule();
    const auto base = nativeAnalyticLightNodeBinding("default");
    const auto ctor = makeClass(
        "LightProbeGridNode", 0, base,
        +[](const JSValue& target, const Args& args, const Args& captures) -> JSValue {
            auto self = superConstruct(target, captures, {arg(args, 0, nullptr)});
            self.set("_min", nativeUniformFactory().call({}, {nativeVector3Constructor().construct()}));
            self.set("_max", nativeUniformFactory().call({}, {nativeVector3Constructor().construct()}));
            self.set("_resolution", nativeUniformFactory().call({}, {nativeVector3Constructor().construct()}));
            self.set("_intensity", nativeUniformFactory().call({}, {JSValue(1.0)}));
            self.set("_falloff", nativeUniformFactory().call({}, {JSValue(0.0)}));
            return self;
        },
        {}, "", "");

    const auto prototype = ctor.get("prototype");
    method(prototype, "update", 0, update, {}, "");
    method(prototype, "setup", 1, setup, {}, "");

    auto module = JSValue::object();
    own(module, "default", ctor);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeLightProbeGridNodeBinding(const std::string& name) {
    return nativeLightProbeGridNodeModule().get(name);
}

JSValue nativeLightProbeGridNodeConstructor() {
    return nativeLightProbeGridNodeBinding("default");
}
