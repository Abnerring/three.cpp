#include "animation/AnimationUtils.h"
#include "renderers/webgpu/WebGPURenderer.h"

#include <iostream>
#include <iterator>
#include <string>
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

void record(const JSValue& output, const Args& values) {
    call(output, "push", {array(values)});
}

JSValue objectWith(const char* key, const JSValue& value) {
    auto result = JSValue::object();
    result.set(key, value);
    return result;
}

JSValue nullable(const JSValue& value) {
    return value.isUndefined() ? JSValue(nullptr) : value;
}

JSValue snapshot(const JSValue& group) {
    const auto linear = group.get("linearVelocity"), angular = group.get("angularVelocity");
    return array({group.get("type"), group.get("isGroup"), group.get("visible"), group.get("matrixAutoUpdate"),
        group.get("matrixWorldNeedsUpdate"), call(group.get("position"), "toArray"),
        call(group.get("quaternion"), "toArray"), call(group.get("scale"), "toArray"), call(group.get("matrix"), "toArray"),
        nullable(group.get("hasLinearVelocity")), linear.isUndefined() ? JSValue(nullptr) : call(linear, "toArray"),
        nullable(group.get("hasAngularVelocity")), angular.isUndefined() ? JSValue(nullptr) : call(angular, "toArray"),
        nullable(group.get("eventsEnabled")), nullable(group.get("jointRadius"))});
}

JSValue jointSnapshots(const JSValue& hand, const JSValue& controller) {
    auto result = JSValue::array();
    const auto joints = hand.get("joints");
    for (const auto& name : joints.keys()) {
        const auto joint = joints.get(name);
        const auto sameJoint = call(controller, "_getHandJoint", {hand, objectWith("jointName", name)});
        record(result, {name, joint.get("parent").strictEquals(hand), call(hand.get("children"), "includes", {joint}),
            sameJoint.strictEquals(joint), snapshot(joint)});
    }
    return result;
}

void listen(const JSValue& group, const char* label, const JSValue& context) {
    const auto listener = JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& group = captures[0];
        const auto& ctx = captures[2];
        const auto events = ctx.get("eventIDs"), event = args.at(0);
        if (!call(events, "includes", {event}).toBoolean()) call(events, "push", {event});
        const auto hand = ctx.get("hand");
        record(ctx.get("trace"), {event.get("type"), captures[1], call(events, "indexOf", {event}), self.strictEquals(group),
            event.get("target").strictEquals(group), event.get("data").strictEquals(ctx.get("source")), nullable(event.get("handedness")),
            ctx.get("ray").get("visible"), ctx.get("grip").get("visible"), hand.get("visible"), hand.get("inputState").get("pinching")});
        return {};
    }, {group, label, context});
    for (const auto* type : {"connected", "disconnected", "move", "gripUpdated", "pinchstart", "pinchend", "probe"})
        call(group, "addEventListener", {type, listener});
}

JSValue provider(JSValue ctx) {
    auto frame = objectWith("session", JSValue::object());
    frame.set("getPose", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& ctx = captures[0];
        const auto space = args.at(0), key = space.get("key");
        const auto expectedSpace = ctx.get("source").get(key.strictEquals("ray") ? "targetRaySpace" : "gripSpace");
        record(ctx.get("trace"), {"pose", self.strictEquals(captures[1]), space.strictEquals(expectedSpace), key,
            args.at(1).strictEquals(ctx.get("reference"))});
        return nullable(ctx.get("current").get(key));
    }, {ctx, frame}));
    frame.set("getJointPose", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        const auto& ctx = captures[0];
        const auto joint = args.at(0), name = joint.get("jointName");
        record(ctx.get("trace"), {"joint pose", self.strictEquals(captures[1]), call(ctx.get("joints"), "includes", {joint}),
            name, args.at(1).strictEquals(ctx.get("reference"))});
        return ctx.get("current").get("hand").get(name);
    }, {ctx, frame}));
    return frame;
}

JSValue probe(const JSValue& steps) {
    WebGPURenderer renderer(VulkanRendererParameters{8, 8});
    auto xr = renderer.xr;
    auto rows = JSValue::array(), trace = JSValue::array(), ctx = JSValue::object();
    const auto ctl = call(xr, "_getController", {5}), controllers = xr.get("_controllers");
    record(rows, {"lazy controller", controllers.length(), controllers.has("0"), controllers.has("4"), controllers.has("5"),
        ctl.get("_targetRay"), ctl.get("_grip"), ctl.get("_hand")});
    auto ray = call(xr, "getController", {5}), grip = call(xr, "getControllerGrip", {5}), hand = call(xr, "getHand", {5});
    ray.set("name", "edited");
    record(rows, {"spaces", ctl.strictEquals(call(xr, "_getController", {5})), ray.strictEquals(call(xr, "getController", {5})),
        grip.strictEquals(call(ctl, "getGripSpace")), hand.strictEquals(call(ctl, "getHandSpace")),
        !ray.strictEquals(grip), !hand.strictEquals(grip), !hand.strictEquals(ray), ctl.get("_targetRay").get("name"),
        !grip.get("linearVelocity").strictEquals(ray.get("linearVelocity")), !grip.get("angularVelocity").strictEquals(ray.get("angularVelocity"))});

    auto source = objectWith("handedness", "left"), reference = JSValue::object();
    source.set("targetRaySpace", objectWith("key", "ray"));
    source.set("gripSpace", objectWith("key", "grip"));
    auto joints = JSValue::array();
    for (const auto* name : {"wrist", "index-finger-tip", "thumb-tip"}) call(joints, "push", {objectWith("jointName", name)});
    ctx.set("trace", trace);
    ctx.set("eventIDs", JSValue::array());
    ctx.set("ray", ray);
    ctx.set("grip", grip);
    ctx.set("hand", hand);
    ctx.set("source", source);
    ctx.set("reference", reference);
    ctx.set("joints", joints);
    auto inputHand = JSValue::object();
    inputHand.set("values", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        record(captures[0], {"joints", self.strictEquals(captures[1])});
        return call(captures[2], "values");
    }, {trace, inputHand, joints}));
    auto frame = provider(ctx);
    listen(ray, "ray", ctx);
    listen(grip, "grip", ctx);
    listen(hand, "hand", ctx);
    auto save = [&](const JSValue& name, const JSValue& returned) {
        record(rows, {name, returned.strictEquals(ctl), call(trace, "splice", {0}), snapshot(ray), snapshot(grip),
            hand.get("visible"), hand.get("inputState").get("pinching"), hand.get("children").length(), jointSnapshots(hand, ctl)});
    };

    save("defaults", ctl);
    Args jointNames;
    for (const auto& key : hand.get("joints").keys()) jointNames.emplace_back(key);
    record(rows, {"hand defaults", snapshot(hand), array(jointNames), hand.get("children").length()});
    auto event = objectWith("type", "probe");
    save("dispatch", call(ctl, "dispatchEvent", {event}));
    record(rows, {"after dispatch", event.get("target")});
    save("connect without hand", call(ctl, "connect", {source}));
    for (unsigned i = 0; i < steps.length(); ++i) {
        const auto step = steps.get(std::to_string(i));
        ctx.set("current", step);
        if (step.get("hand").toBoolean() && !source.get("hand").toBoolean()) {
            source.set("hand", inputHand);
            save("precreate joints", call(ctl, "connect", {source}));
            save("reconnect reuses joints", call(ctl, "connect", {source}));
        }
        if (step.get("gripEvents").toBoolean()) grip.set("eventsEnabled", true);
        const auto visibility = step.get("visibility");
        frame.get("session").set("visibilityState", visibility.isUndefined() ? JSValue("visible") : visibility);
        const auto previousGrip = source.get("gripSpace");
        if (step.get("noGripSpace").toBoolean()) source.set("gripSpace", nullptr);
        const bool noInput = step.get("noInput").toBoolean();
        save(step.get("name"), call(ctl, "update", {noInput ? JSValue(nullptr) : source, noInput ? JSValue(nullptr) : frame, reference}));
        source.set("gripSpace", previousGrip);
    }
    save("disconnect", call(ctl, "disconnect", {source}));
    auto otherRay = call(xr, "getController", {1}), other = call(xr, "_getController", {1});
    listen(otherRay, "second ray", ctx);
    source.erase("hand");
    ctx.set("current", objectWith("ray", steps.get("0").get("ray")));
    const auto returned = call(other, "update", {source, frame, reference});
    record(rows, {"shared move on sparse second controller", returned.strictEquals(other), !other.strictEquals(ctl),
        !otherRay.strictEquals(ray), controllers.length(), controllers.has("0"), controllers.has("1"),
        other.get("_grip"), other.get("_hand"), call(trace, "splice", {0})});
    return rows;
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        auto result = probe(Animation_detail::parseJSON(input));
        std::cout << result.toJSON()->dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
