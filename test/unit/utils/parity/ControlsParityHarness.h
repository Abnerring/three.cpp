#pragma once

#include "animation/AnimationUtils.h"
#include "cameras/OrthographicCamera.h"
#include "cameras/PerspectiveCamera.h"
#include "core/JSPromise.h"

#include <cmath>
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace controls_parity {
using Args = std::vector<JSValue>;

struct Probe {
    std::string name;
    JSValue (*constructor)();
    JSValue (*describe)(const JSValue& control) = nullptr;
    JSValue (*describeModule)() = nullptr;
};

namespace {

void append(JSValue array, const JSValue& value) {
    array.set(std::to_string(array.length()), value);
}

JSValue array(std::initializer_list<JSValue> values = {}) {
    auto result = JSValue::array();
    for (const auto& value : values) append(result, value);
    return result;
}

Args arrayItems(const JSValue& value) {
    Args items;
    if (value.isUndefined()) return items;
    if (value.type() != JSValue::Type::Array) throw std::invalid_argument("Expected an array");
    items.reserve(value.length());
    for (std::uint32_t i = 0; i < value.length(); ++i) items.push_back(value.get(std::to_string(i)));
    return items;
}

JSValue call(const JSValue& object, const std::string& method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

void record(const JSValue& log, std::initializer_list<JSValue> values) {
    append(log.get("effects"), array(values));
}

bool captureOption(const JSValue& options) {
    return options.isObject() ? options.get("capture").toBoolean() : options.toBoolean();
}

JSValue observeListener(const JSValue& receiver, const Args& args, const Args& captures, bool adding) {
    const auto& type = args.at(0);
    const auto& callback = args.at(1);
    const auto options = args.size() > 2 ? args[2] : JSValue{};
    const bool capture = captureOption(options);
    const auto passive = options.isObject() && options.has("passive") ? options.get("passive") : JSValue(nullptr);
    record(captures[0], {adding ? "add" : "remove", captures[1], type, capture, passive});

    auto byType = receiver.getInternalSlot("listeners");
    const auto key = type.string();
    auto listeners = byType.get(key);
    if (listeners.isUndefined()) {
        if (!adding) return {};
        listeners = array();
        byType.set(key, listeners);
    }
    for (auto entry : arrayItems(listeners)) {
        if (!entry.get("callback").sameValue(callback) || entry.get("capture").toBoolean() != capture) continue;
        if (!adding) entry.set("callback", JSValue{});
        return {};
    }
    if (adding) {
        auto entry = JSValue::object();
        entry.set("callback", callback);
        entry.set("capture", capture);
        append(listeners, entry);
    }
    return {};
}

JSValue eventTarget(const JSValue& log, const std::string& name) {
    auto target = JSValue::object();
    target.setInternalSlot("name", name);
    target.setInternalSlot("listeners", JSValue::object(nullptr));
    target.set("addEventListener", JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            return observeListener(receiver, args, captures, true);
        }, {log, name}));
    target.set("removeEventListener", JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            return observeListener(receiver, args, captures, false);
        }, {log, name}));
    return target;
}

JSValue surface(const JSValue& log, const std::string& name, const JSValue& document,
                const JSValue& root, const JSValue& config) {
    auto target = eventTarget(log, name);
    auto style = JSValue::object();
    style.set("touchAction", "");
    style.set("cursor", "");
    target.set("style", style);
    const auto metric = [&](const char* name, int fallback) {
        return config.isObject() && config.has(name) ? config.get(name) : JSValue(fallback);
    };
    target.set("clientWidth", metric("clientWidth", 800));
    target.set("clientHeight", metric("clientHeight", 600));
    target.set("ownerDocument", document);
    target.set("getRootNode", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue { return captures[0]; }, {root}));
    const auto bounds = config.isObject() ? config.get("rect") : JSValue();
    target.set("getBoundingClientRect", JSValue::function(
        +[](const JSValue&, const Args&, const Args& captures) -> JSValue {
            const auto& bounds = captures[0];
            auto rect = JSValue::object();
            rect.set("left", bounds.isObject() ? bounds.get("left") : JSValue(20));
            rect.set("top", bounds.isObject() ? bounds.get("top") : JSValue(10));
            rect.set("width", bounds.isObject() ? bounds.get("width") : JSValue(800));
            rect.set("height", bounds.isObject() ? bounds.get("height") : JSValue(600));
            return rect;
        }, {bounds}));
    const auto capture = +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        record(captures[0], {captures[1], captures[2], args.at(0)});
        return {};
    };
    target.set("setPointerCapture", JSValue::function(capture, {log, "capture", name}));
    target.set("releasePointerCapture", JSValue::function(capture, {log, "release", name}));
    return target;
}

bool dispatch(const JSValue& target, const std::string& type, const JSValue& fields) {
    auto event = JSValue::object();
    for (const auto& key : fields.keys()) event.set(key, fields.get(key));
    event.set("type", type);
    event.set("target", target);
    event.set("currentTarget", target);
    event.set("defaultPrevented", false);
    event.set("preventDefault", JSValue::function(
        +[](const JSValue& receiver, const Args&, const Args&) -> JSValue {
            auto event = receiver;
            event.set("defaultPrevented", true);
            return {};
        }));
    const auto entries = arrayItems(target.getInternalSlot("listeners").get(type));
    for (const auto& entry : entries) {
        const auto callback = entry.get("callback");
        if (callback.isCallable()) callback.call(target, {event});
    }
    return event.get("defaultPrevented").toBoolean();
}

JSValue cameraFor(const JSValue& fixture) {
    auto camera = fixture.get("camera").strictEquals("orthographic")
        ? nativeOrthographicCameraConstructor().construct({-4, 4, 3, -3, 0.1, 1000})
        : nativePerspectiveCameraConstructor().construct({50, 4.0 / 3.0, 0.1, 1000});
    call(camera.get("position"), "set", fixture.has("position") ? arrayItems(fixture.get("position")) : Args{4, 3, 9});
    call(camera.get("up"), "set", fixture.has("up") ? arrayItems(fixture.get("up")) : Args{0, 1, 0});
    camera.set("zoom", fixture.has("zoom") ? fixture.get("zoom") : JSValue(1));
    call(camera, "updateProjectionMatrix");
    return camera;
}

JSValue vectorComponents(const JSValue& vector, bool quaternion = false) {
    auto values = array({vector.get("x"), vector.get("y"), vector.get("z")});
    if (quaternion) append(values, vector.get("w"));
    return values;
}

JSValue snapshot(const JSValue& control, const JSValue& camera, const JSValue& targets, JSValue log,
                 const Probe& probe) {
    auto result = JSValue::object();
    result.set("position", vectorComponents(camera.get("position")));
    result.set("quaternion", vectorComponents(camera.get("quaternion"), true));
    result.set("target", vectorComponents(control.get("target")));
    result.set("zoom", camera.get("zoom"));
    result.set("polar", call(control, "getPolarAngle"));
    result.set("azimuth", call(control, "getAzimuthalAngle"));
    result.set("distance", call(control, "getDistance"));
    result.set("state", control.get("state"));
    const auto domElement = control.get("domElement");
    result.set("domElement", domElement.isNull() ? domElement : domElement.getInternalSlot("name"));
    auto styles = JSValue::object();
    for (const auto* name : {"surface", "alternate"}) {
        const auto style = targets.get(name).get("style");
        styles.set(name, array({style.get("touchAction"), style.get("cursor")}));
    }
    result.set("styles", styles);
    result.set("effects", log.get("effects"));
    if (probe.describe) result.set("control", probe.describe(control));
    log.set("effects", array());
    return result;
}

JSValue runStep(JSValue control, const JSValue& targets, const JSValue& step) {
    const auto op = step.get("op").string();
    if (op == "event") {
        return dispatch(targets.get(step.get("target").string()), step.get("type").string(), step.get("event"));
    }
    if (op == "set") {
        const auto values = step.get("values");
        for (const auto& property : values.keys()) {
            const auto value = values.get(property);
            if (property == "target" || property == "cursor") call(control.get(property), "set", arrayItems(value));
            else control.set(property, value);
        }
        return nullptr;
    }
    if (op == "call") {
        const auto method = step.get("method").string();
        auto arguments = arrayItems(step.get("args"));
        if (method == "connect" || method == "listenToKeyEvents") arguments.at(0) = targets.get(arguments[0].string());
        const auto result = call(control, method, arguments);
        return result.isUndefined() ? JSValue(nullptr) : result;
    }
    throw std::invalid_argument("Unknown controls parity step: " + op);
}

JSValue runFixture(const JSValue& fixture, const Probe& probe) {
    auto log = JSValue::object();
    log.set("effects", array());
    const auto document = eventTarget(log, "document");
    const auto root = eventTarget(log, "root");
    auto targets = JSValue::object();
    targets.set("document", document);
    targets.set("root", root);
    targets.set("surface", surface(log, "surface", document, root, fixture.get("surface")));
    targets.set("alternate", surface(log, "alternate", document, root, fixture.get("alternate")));
    targets.set("keyboard", eventTarget(log, "keyboard"));
    targets.set("alternateKeyboard", eventTarget(log, "alternateKeyboard"));
    const auto camera = cameraFor(fixture);
    const auto element = fixture.get("connected").strictEquals(false) ? JSValue(nullptr) : targets.get("surface");
    const auto control = probe.constructor().construct({camera, element});
    const bool syncCamera = fixture.get("syncCamera").strictEquals(true);
    if (syncCamera) call(camera, "updateMatrixWorld");
    const auto listener = JSValue::function(
        +[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
            const auto& event = args.at(0);
            record(captures[0], {"control", event.get("type"), event.get("target").sameValue(receiver)});
            return {};
        }, {log});
    for (const auto* type : {"start", "change", "end"}) call(control, "addEventListener", {type, listener});

    auto result = JSValue::object();
    result.set("name", fixture.get("name"));
    result.set("initial", snapshot(control, camera, targets, log, probe));
    auto steps = array();
    const auto fixtureSteps = arrayItems(fixture.get("steps"));
    for (std::size_t i = 0; i < fixtureSteps.size(); ++i) {
        try {
            auto observation = JSValue::object();
            observation.set("result", runStep(control, targets, fixtureSteps[i]));
            if (syncCamera) call(camera, "updateMatrixWorld");
            observation.set("snapshot", snapshot(control, camera, targets, log, probe));
            append(steps, observation);
        } catch (...) {
            std::throw_with_nested(std::runtime_error(probe.name + " step " + std::to_string(i + 1)));
        }
    }
    result.set("steps", steps);
    return result;
}

void printError(const std::exception& error) {
    std::cerr << error.what() << '\n';
    if (const auto* thrown = dynamic_cast<const JSThrownValue*>(&error)) {
        if (thrown->value.isObject()) {
            std::cerr << thrown->value.get("name").toString() << ": " << thrown->value.get("message").toString() << '\n';
        } else {
            std::cerr << thrown->value.toString() << '\n';
        }
    }
    try {
        std::rethrow_if_nested(error);
    } catch (const std::exception& nested) {
        printError(nested);
    } catch (...) {
        std::cerr << "Unknown nested exception\n";
    }
}
}

inline int runProbe(const Probe& probe) {
    try {
        const auto input = Animation_detail::parseJSON(std::string(std::istreambuf_iterator<char>(std::cin), {}));
        auto output = array();
        for (const auto& fixture : arrayItems(input)) {
            try {
                append(output, runFixture(fixture, probe));
            } catch (...) {
                std::throw_with_nested(std::runtime_error(probe.name + " fixture " + fixture.get("name").toString()));
            }
            input.collectGarbage();
        }
        if (probe.describeModule) {
            auto withModule = JSValue::object();
            withModule.set("module", probe.describeModule());
            withModule.set("fixtures", output);
            output = withModule;
        }
        std::cout << output.toJSON()->dump();
        return 0;
    } catch (const std::exception& error) {
        printError(error);
        return 1;
    }
}

} // namespace controls_parity
