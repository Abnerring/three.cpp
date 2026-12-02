#include "cameras/OrthographicCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "core/Object3D.h"
#include "renderers/common/QuadMesh.h"
#include "renderers/common/XRManager.h"
#include "renderers/webgpu/WebGPURenderer.h"
#include <cmath>
#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& owner, const char* method, const Args& args = {}) {
    return owner.get(method).call(owner, args);
}

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (const auto& value : values) result.set(result.length(), value);
    return result;
}

void observe(JSValue owner, const char* method, const char* label, const JSValue& trace) {
    const auto original = owner.get(method);
    owner.set(method, JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        call(captures[0], "push", {array({captures[1], self.strictEquals(captures[2])})});
        return captures[3].call(self, args);
    }, {trace, label, owner, original}));
}

JSValue matrices(const JSValue& camera, std::initializer_list<const char*> names) {
    auto result = JSValue::object();
    for (const auto name : names) {
        auto values = call(camera.get(name), "toArray");
        for (unsigned i = 0; i < values.length(); ++i) {
            const double value = values.get(JSValue(i)).number();
            if (value == 0 && std::signbit(value)) values.set(JSValue(i), "-0");
        }
        result.set(name, values);
    }
    return result;
}

JSValue run(bool stereo, bool orthographic) {
    auto xr = nativeXRManagerConstructor().construct({JSValue::object()});
    auto trace = JSValue::array();
    auto session = JSValue::object();
    session.set("updateRenderState", JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
        const auto depth = args.at(0);
        call(c[0], "push", {array({"depth", self.strictEquals(c[1]), depth.get("depthNear"), depth.get("depthFar")})});
        if (self.get("fail").toBoolean()) throw JSTypeError("depth rejected");
        if (self.get("override").toBoolean()) c[2].get("_cameraXR").set("near", 5);
        return {};
    }, {trace, session, xr}));
    xr.set("_session", session);
    xr.set("_useMultiview", stereo);
    auto user = orthographic ? nativeOrthographicCameraConstructor().construct({-2, 2, 3, -3, 0.2, 150})
                             : nativePerspectiveCameraConstructor().construct({66, 1.2, 0.2, 150});
    user.set("zoom", 1.75);
    user.get("layers").set("mask", 2147483657.0);
    auto rig = call(xr, "getCamera"), left = xr.get("_cameraL"), right = xr.get("_cameraR");
    rig.set("cameras", stereo ? array({left, right}) : array({left}));
    call(rig.get("matrix"), "makeTranslation", {0.25, 1.6, -3});
    call(left.get("matrix"), "makeTranslation", {-0.032, 1.6, -3});
    call(right.get("matrix"), "makeTranslation", {0.04, 1.58, -2.9});
    call(left.get("projectionMatrix"), "makePerspective", {-0.9, 1.1, 1.6, -0.8, 1, 90});
    call(right.get("projectionMatrix"), "makePerspective", {-1.2, 0.8, 1.1, -1.3, 1, 120});
    for (const auto& eye : {left, right})
        call(call(eye.get("projectionMatrixInverse"), "copy", {eye.get("projectionMatrix")}), "invert");

    auto child = nativeObject3DConstructor().construct();
    call(child.get("position"), "set", {0, 1, 2});
    call(user, "add", {child});
    if (stereo) {
        auto parent = nativeObject3DConstructor().construct();
        call(parent.get("position"), "set", {3, 4, -2});
        call(parent.get("quaternion"), "set", {0, 0, 1, 0});
        call(parent.get("scale"), "set", {2, 2, 2});
        call(parent, "add", {user});
        call(parent, "updateMatrixWorld", {true});
    }
    observe(rig.get("matrixWorld"), stereo ? "multiplyMatrices" : "copy", "rig world", trace);
    observe(left.get("matrixWorld"), stereo ? "multiplyMatrices" : "copy", "left world", trace);
    observe(right.get("matrixWorld"), stereo ? "multiplyMatrices" : "copy", "right world", trace);
    observe(user, "updateMatrixWorld", "user world", trace);
    observe(child, "updateMatrixWorld", "child world", trace);
    observe(rig.get("projectionMatrix"), "copy", "rig projection", trace);
    observe(user.get("projectionMatrixInverse"), "copy", "user inverse projection", trace);

    auto result = JSValue::object();
    result.set("returned", call(xr, "updateCamera", {user}).isUndefined());
    auto settings = xr.get("_currentCameraSettings");
    result.set("settings", settings.isNull() ? JSValue(nullptr) :
        array({settings.get("camera").strictEquals(user), settings.get("fov"), settings.get("zoom")}));
    result.set("first", array({rig.get("layers").get("mask"), left.get("layers").get("mask"),
        right.get("layers").get("mask"), rig.get("isMultiViewCamera"), user.get("fov"), user.get("zoom")}));
    result.set("rig", matrices(rig, {"matrixWorld", "matrixWorldInverse", "projectionMatrix", "projectionMatrixInverse"}));
    result.set("left", matrices(left, {"matrixWorld", "matrixWorldInverse"}));
    result.set("right", matrices(right, {"matrixWorld", "matrixWorldInverse"}));
    result.set("user", matrices(user, {"matrix", "matrixWorld", "matrixWorldInverse", "projectionMatrix", "projectionMatrixInverse"}));
    result.set("child", matrices(child, {"matrixWorld"}));
    call(xr, "updateCamera", {user});
    user.set("near", 3);
    user.set("far", 400);
    session.set("override", true);
    xr.set("_useMultiview", false);
    call(xr, "updateCamera", {user});
    result.set("depth", array({xr.get("_currentDepthNear"), xr.get("_currentDepthFar"), left.get("near"),
        right.get("near"), rig.get("near"), left.get("far"), right.get("far"), rig.get("far"),
        rig.get("isMultiViewCamera"), xr.get("_currentCameraSettings").strictEquals(settings)}));
    user.set("near", 9);
    session.set("fail", true);
    bool rejected = false;
    try { call(xr, "updateCamera", {user}); }
    catch (const JSTypeError&) { rejected = true; }
    result.set("rejected", array({rejected, xr.get("_currentDepthNear"), rig.get("near"), left.get("near")}));
    result.set("trace", trace);
    return result;
}

JSValue outputCameraFrames() {
    WebGPURenderer renderer;
    const auto runtime = renderer.object();
    const auto camera = nativeQuadMeshConstructor().construct().get("camera");
    auto frames = JSValue::array();
    // renderOutput disables XR camera substitution, including while presenting.
    renderer.xr.set("enabled", false);
    for (const bool presenting : {true, false, true}) {
        renderer.xr.set("isPresenting", presenting);
        const auto selected = call(runtime, "_updateCamera", {camera, presenting});
        call(frames, "push", {array({selected.strictEquals(camera), camera.get("coordinateSystem"),
                                    camera.get("projectionMatrix").get("elements").get("14")})});
    }
    return frames;
}
}

int main() {
    try {
        std::cout << array({run(false, false), run(true, false), run(false, true), outputCameraFrames()}).toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
