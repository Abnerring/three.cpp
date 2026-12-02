#include "animation/AnimationUtils.h"
#include "math/Matrix4.h"
#include "math/Plane.h"
#include "math/Vector3.h"
#include "renderers/common/ClippingContext.h"
#include "renderers/common/RenderContext.h"
#include "renderers/common/RenderContexts.h"

#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (const auto& value : values) result.set(result.length(), value);
    return result;
}

JSValue keys(const JSValue& object) {
    auto result = JSValue::array();
    for (const auto& key : object.keys()) result.set(result.length(), key);
    return result;
}

JSValue defaults(const JSValue& context, const JSValue& other) {
    auto result = JSValue::object();
    auto fields = JSValue::object();
    for (const auto& name : context.keys()) {
        const auto value = context.get(name);
        if (name == "viewportValue" || name == "scissorValue") {
            fields.set(name, array({value.get("isVector4"), call(value, "toArray")}));
        } else {
            fields.set(name, value);
        }
    }
    result.set("fields", fields);
    result.set("keys", keys(context));
    result.set("nextId", other.get("id"));
    result.set("separateValues", array({
        !context.get("clearColorValue").strictEquals(other.get("clearColorValue")),
        !context.get("viewportValue").strictEquals(other.get("viewportValue")),
        !context.get("scissorValue").strictEquals(other.get("scissorValue")),
        !context.get("viewportValue").strictEquals(context.get("scissorValue"))}));
    return result;
}

template<class F> JSValue attemptHash(F&& f) {
    try { return f(); }
    catch (const JSTypeError&) { return "TypeError"; }
}

JSValue hashes(JSValue context, const JSValue& cases) {
    auto result = JSValue::array();
    for (unsigned i = 0; i < cases.length(); ++i) {
        const auto item = cases.get(i);
        for (auto name : {"activeCubeFace", "activeMipmapLevel", "textures"}) context.set(name, item.get(name));
        const auto methodHash = attemptHash([&] { return call(context, "getCacheKey"); });
        const auto functionHash = attemptHash([&] { return nativeRenderContextCacheKey(context); });
        result.set(i, array({methodHash, functionHash}));
    }
    return result;
}

JSValue cache(const JSValue& fixture) {
    auto renderer = JSValue::object();
    for (const auto& [method, field] : {std::pair{"getClearDepth", "clearDepth"}, {"getClearStencil", "clearStencil"}}) {
        renderer.set(method, JSValue::function(+[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
            return receiver.get(captures[0]);
        }, {field}));
    }
    const auto manager = nativeRenderContextsConstructor().construct({renderer});
    auto result = JSValue::object();
    result.set("ownsRenderer", manager.get("renderer").strictEquals(renderer));
    result.set("keys", keys(manager));
    const auto targets = fixture.get("targets"), mrts = fixture.get("mrts"), steps = fixture.get("steps");
    auto observations = JSValue::array();
    JSValue previous;
    for (unsigned i = 0; i < steps.length(); ++i) {
        const auto step = steps.get(i);
        if (step.has("dispose")) {
            const auto oldCache = manager.get("_renderContexts");
            call(manager, "dispose");
            observations.set(i, array({oldCache.strictEquals(manager.get("_renderContexts")),
                                       keys(manager.get("_renderContexts")), keys(oldCache)}));
            continue;
        }
        if (step.has("editPrevious")) {
            const auto edits = step.get("editPrevious");
            for (const auto& field : edits.keys()) previous.set(field, edits.get(field));
        }
        renderer.set("clearDepth", step.get("clearDepth"));
        renderer.set("clearStencil", step.get("clearStencil"));
        const auto indices = step.get("args");
        Args args;
        if (indices.length() > 0) args.push_back(targets.get(indices.get(JSValue(0))));
        if (indices.length() > 1) args.push_back(mrts.get(indices.get(1)));
        if (indices.length() > 2) args.push_back(indices.get(2));
        if (step.has("setSamples")) args.at(0).set("samples", step.get("setSamples"));
        const auto context = call(manager, "get", args), mrt = context.get("mrt");
        int mrtIndex = -1;
        for (unsigned j = 0; j < mrts.length(); ++j) {
            if (mrts.get(j).strictEquals(mrt)) { mrtIndex = static_cast<int>(j); break; }
        }
        observations.set(i, array({context.get("id"), context.strictEquals(previous), mrtIndex,
                                   context.get("sampleCount"), context.get("clearDepthValue"),
                                   context.get("clearStencilValue"), context.get("clearColor")}));
        previous = context;
    }
    result.set("observations", observations);
    result.set("cacheKeys", keys(manager.get("_renderContexts")));
    return result;
}

JSValue makePlanes(const JSValue& inputs) {
    auto planes = JSValue::array();
    for (unsigned i = 0; i < inputs.length(); ++i) {
        const auto values = inputs.get(i);
        const auto normal = nativeVector3Constructor().construct({values.get(JSValue(0)), values.get(1), values.get(2)});
        planes.set(i, nativePlaneConstructor().construct({normal, values.get(3)}));
    }
    return planes;
}

JSValue clipping(const JSValue& fixture) {
    const auto inputs = fixture.get("groups");
    Args groups;
    for (unsigned i = 0; i < inputs.length(); ++i) {
        auto group = JSValue::object();
        group.set("clipIntersection", false);
        group.set("clipShadows", false);
        group.set("clippingPlanes", makePlanes(inputs.get(i)));
        groups.push_back(group);
    }
    auto camera = JSValue::object(), scene = JSValue::object(), contexts = JSValue::object();
    const auto matrix = nativeMatrix4Constructor().construct();
    const auto elements = fixture.get("matrix");
    Args matrixArgs;
    for (unsigned i = 0; i < elements.length(); ++i) matrixArgs.push_back(elements.get(i));
    call(matrix, "set", matrixArgs);
    camera.set("matrixWorldInverse", matrix);
    scene.set("overrideMaterial", nullptr);
    const auto root = nativeClippingContextConstructor().construct();
    contexts.set("root", root);
    call(root, "updateGlobal", {scene, camera});

    Args planeIdentities;
    const auto observePlanes = [&](const JSValue& planes) {
        auto result = JSValue::array();
        for (unsigned i = 0; i < planes.length(); ++i) {
            const auto plane = planes.get(i);
            std::size_t id = 0;
            while (id < planeIdentities.size() && !planeIdentities[id].strictEquals(plane)) ++id;
            if (id == planeIdentities.size()) planeIdentities.push_back(plane);
            result.set(i, array({id, call(plane, "toArray")}));
        }
        return result;
    };
    auto result = JSValue::object();
    result.set("view", call(root.get("viewMatrix"), "toArray"));
    result.set("normal", call(root.get("viewNormalMatrix"), "toArray"));
    const auto steps = fixture.get("steps");
    auto records = JSValue::array();
    for (unsigned i = 0; i < steps.length(); ++i) {
        const auto step = steps.get(i);
        if (step.has("shadow")) {
            JSValue material = nullptr;
            if (step.get("shadow").toBoolean()) {
                material = JSValue::object();
                material.set("isShadowPassMaterial", true);
            }
            scene.set("overrideMaterial", material);
            call(root, "updateGlobal", {scene, camera});
        }
        const auto parent = contexts.get(step.get("parent"));
        auto& group = groups.at(static_cast<std::size_t>(step.get("group").toNumber()));
        if (step.has("intersection")) group.set("clipIntersection", step.get("intersection"));
        if (step.has("shadows")) group.set("clipShadows", step.get("shadows"));
        if (step.has("planes")) group.set("clippingPlanes", makePlanes(step.get("planes")));
        const auto context = call(parent, "getGroupContext", {group});
        if (step.has("save")) contexts.set(step.get("save"), context);
        auto record = JSValue::object();
        for (const auto* key : {"id", "version", "parentVersion"}) record.set(key, context.get(key));
        record.set("key", context.get("cacheKey"));
        record.set("intersection", context.get("clipIntersection"));
        record.set("shadow", context.get("shadowPass"));
        record.set("unionCount", context.get("unionClippingCount"));
        record.set("returnedParent", context.strictEquals(parent));
        record.set("cached", call(root.get("clippingGroupContexts"), "get", {group}).strictEquals(context));
        record.set("sharesView", context.get("viewMatrix").strictEquals(root.get("viewMatrix")));
        record.set("sharesNormal", context.get("viewNormalMatrix").strictEquals(root.get("viewNormalMatrix")));
        record.set("sharesCache", context.get("clippingGroupContexts").strictEquals(root.get("clippingGroupContexts")));
        record.set("intersections", observePlanes(context.get("intersectionPlanes")));
        record.set("unions", observePlanes(context.get("unionPlanes")));
        records.set(i, record);
    }
    result.set("records", records);
    return result;
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        const auto fixture = Animation_detail::parseJSON(input);
        const auto ctor = nativeRenderContextConstructor();
        const auto context = ctor.construct();
        const auto other = ctor.construct();
        auto result = JSValue::object();
        result.set("defaults", defaults(context, other));
        result.set("hashes", hashes(context, fixture.get("hashes")));
        result.set("cache", cache(fixture));
        result.set("clipping", clipping(fixture.get("clipping")));
        std::cout << result.toJSON()->dump() << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
