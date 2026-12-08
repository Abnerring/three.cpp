#include "controls/FirstPersonControls.h"
#include "extras/Controls.h"
#include "extras/ControlsHost.h"
#include "math/Vector3.h"
#include "ControlsParityHarness.h"
#include "core/JSGlobal.h"

namespace {
using namespace controls_parity;
using Target = NativeControlsInput::Target;

constexpr const char* methods[] = {"connect", "disconnect", "dispose", "lookAt", "update", "_setOrientation", "handleResize"};
constexpr const char* properties[] = {
    "enabled", "state", "movementSpeed", "lookSpeed", "dampingFactor", "lookVertical", "autoForward",
    "heightSpeed", "heightCoef", "heightMin", "heightMax", "constrainVertical", "verticalMin", "verticalMax",
    "mouseDragOn", "_pointerX", "_pointerY", "_pointerDownX", "_pointerDownY", "_pointerCount", "_keyForward",
    "_keyBackward", "_pointerForward", "_pointerBackward", "_moveLeft", "_moveRight", "_moveUp", "_moveDown",
    "_lat", "_lon", "_lonVelocity", "_latVelocity"
};

JSValue encode(JSValue value) {
    if (value.type() != JSValue::Type::Number) return value;
    const auto number = value.toNumber();
    if (std::isnan(number)) return "#NaN";
    if (std::isinf(number)) return number < 0 ? "#-Infinity" : "#Infinity";
    if (number == 0 && std::signbit(number)) return "#-0";
    return value;
}

JSValue encodeVector(const JSValue& value, bool quaternion = false) {
    auto result = array({encode(value.get("x")), encode(value.get("y")), encode(value.get("z"))});
    if (quaternion) append(result, encode(value.get("w")));
    return result;
}

void trace(JSValue target, const char* name, const JSValue& log, std::initializer_list<const char*> methods) {
    for (const auto* method : methods) {
        const auto original = target.get(method);
        target.set(method, JSValue::function(
            +[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
                const auto& original = captures[0];
                const auto& log = captures[1];
                const auto& name = captures[2];
                const auto& method = captures[3];
                if (method.strictEquals("addEventListener") || method.strictEquals("removeEventListener")) {
                    record(log, {name, method, args.at(0), args.at(1).get("name")});
                } else if (method.strictEquals("focus")) {
                    record(log, {name, method});
                } else {
                    record(log, {name, method, args.at(0)});
                }
                return original.call(self, args);
            }, {original, log, name, method}, method, original.get("length").toNumber()));
    }
}

struct Scope {
    JSValue global = nativeGlobalObject();
    std::optional<JSPropertyDescriptor> console = global.getOwnPropertyDescriptor("console");
    explicit Scope(const NativeControlsInput& input, const JSValue& log) {
        auto logger = JSValue::object();
        logger.set("warn", JSValue::function(
            +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                record(captures[0], {"warn", args.at(0)});
                return {};
            }, {log}));
        global.set("console", logger);
        bindNativeControlsInput(input);
    }
    ~Scope() {
        clearNativeControlsInput();
        if (console) global.defineProperty("console", *console);
        else global.erase("console");
    }
};

JSValue describeModule() {
    const auto facade = nativeFirstPersonControlsModule();
    const auto ctor = nativeFirstPersonControlsConstructor();
    const auto base = nativeControlsConstructor();
    const auto prototype = ctor.get("prototype");
    auto result = JSValue::object();
    auto exports = array();
    for (const auto& key : facade.keys()) append(exports, key);
    result.set("exports", exports);
    result.set("stableBinding", facade.get("FirstPersonControls").sameValue(ctor));
    result.set("name", ctor.get("name"));
    result.set("length", ctor.get("length"));
    result.set("constructorExtendsControls", ctor.getPrototype().sameValue(base));
    result.set("prototypeExtendsControls", prototype.getPrototype().sameValue(base.get("prototype")));
    result.set("prototypeConstructor", prototype.get("constructor").sameValue(ctor));
    result.set("source", call(ctor, "toString"));
    auto overrides = array();
    for (const auto* name : methods) {
        const auto descriptor = prototype.getOwnPropertyDescriptor(name).value();
        const auto method = prototype.get(name);
        append(overrides, array({method.get("name"), method.get("length"), descriptor.enumerable.value_or(false),
                                 descriptor.writable.value_or(false), descriptor.configurable.value_or(false),
                                 call(method, "toString")}));
    }
    result.set("overrides", overrides);
    return result;
}

JSValue snapshot(const FixtureCamera& camera, const JSValue& control, const NativeControlsInput& input,
                 const NativeControlsInput& alternate, JSValue log) {
    const auto position = encodeVector(camera.wrapper.get("position"));
    const auto quaternion = encodeVector(camera.wrapper.get("quaternion"), true);
    if (camera.typed) {
        const auto& [x, y, z] = camera.typed->position;
        const auto rotation = camera.typed->quaternion.toArray();
        if (!position.get("0").sameValue(encode(x)) || !position.get("1").sameValue(encode(y)) ||
            !position.get("2").sameValue(encode(z))) {
            throw std::logic_error("Control did not update the typed camera position");
        }
        for (unsigned i = 0; i < rotation.size(); ++i) {
            if (!quaternion.get(std::to_string(i)).sameValue(encode(rotation[i]))) {
                throw std::logic_error("Control did not update the typed camera orientation");
            }
        }
    }

    auto result = JSValue::object();
    result.set("position", position);
    result.set("quaternion", quaternion);
    result.set("velocity", encodeVector(control.get("_velocity")));
    result.set("objectIdentity", control.get("object").sameValue(camera.wrapper));
    const auto element = control.get("domElement");
    result.set("element", element.isNull() ? element : JSValue(element.sameValue(input.surface()) ? "surface" : "alternate"));
    result.set("touchAction", array({input.touchAction(), alternate.touchAction()}));
    auto state = JSValue::object();
    for (const auto* key : properties) state.set(key, encode(control.get(key)));
    result.set("state", state);
    result.set("effects", log.get("effects"));
    log.set("effects", array());
    return result;
}

JSValue runFixture(const JSValue& fixture, bool typed) {
    NativeControlsInput input, alternate;
    auto log = JSValue::object();
    log.set("effects", array());
    const Scope scope(input, log);
    trace(input.window(), "window", log, {"addEventListener", "removeEventListener"});
    trace(input.document(), "document", log, {"addEventListener", "removeEventListener"});
    const auto surface = input.surface();
    const auto alternateSurface = alternate.surface();
    trace(alternate.document(), "alternateDocument", log, {"addEventListener", "removeEventListener"});
    for (const auto& [target, name] : {std::pair{surface, "surface"}, std::pair{alternateSurface, "alternate"}}) {
        trace(target, name, log, {"addEventListener", "removeEventListener", "focus", "setPointerCapture", "releasePointerCapture"});
    }

    const auto camera = cameraFor(fixture, typed);
    if (fixture.has("lookTarget")) call(camera.wrapper, "lookAt", arrayItems(fixture.get("lookTarget")));
    const auto ctor = nativeFirstPersonControlsConstructor();
    const auto control = fixture.get("connected").strictEquals(false) ? ctor.construct({camera.wrapper})
                                                                      : ctor.construct({camera.wrapper, surface});
    const auto listener = JSValue::function(
        +[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
            const auto& event = args.at(0);
            record(captures[0], {"control", event.get("type"), event.get("target").sameValue(self)});
            return {};
        }, {log});
    for (const auto* type : {"start", "change", "end"}) call(control, "addEventListener", {type, listener});

    auto result = JSValue::object();
    result.set("name", fixture.get("name"));
    result.set("initial", snapshot(camera, control, input, alternate, log));
    auto steps = array();
    for (const auto& step : arrayItems(fixture.get("steps"))) {
        auto observation = JSValue::object();
        try {
            const auto operation = step.get("op");
            if (operation.strictEquals("event")) {
                const auto name = step.get("target").string();
                const auto which = name == "window" ? Target::Window
                    : name == "document" || name == "alternateDocument" ? Target::Document : Target::Surface;
                const auto& source = name == "alternate" || name == "alternateDocument" ? alternate : input;
                observation.set("result", source.dispatch(which, step.get("type").string(), step.get("event")));
            } else if (operation.strictEquals("set")) {
                auto writable = control;
                const auto values = step.get("values");
                for (const auto& key : values.keys()) writable.set(key, values.get(key));
                observation.set("result", nullptr);
            } else {
                const auto method = step.get("method").string();
                auto arguments = arrayItems(step.get("args"));
                if (method == "connect") arguments.at(0) = arguments[0].strictEquals("alternate") ? alternateSurface : surface;
                if (operation.strictEquals("vector")) arguments = {nativeVector3Constructor().construct(arguments)};
                const auto returned = call(control, method, arguments);
                observation.set("result", returned.sameValue(control) ? JSValue("self") : returned.isUndefined() ? JSValue(nullptr) : returned);
            }
        } catch (const JSTypeError&) {
            observation.set("error", "TypeError");
        }
        observation.set("snapshot", snapshot(camera, control, input, alternate, log));
        append(steps, observation);
    }
    result.set("steps", steps);
    return result;
}

void require(bool condition, const char* message) {
    if (!condition) throw std::logic_error(message);
}

void testNativeHost() {
    NativeControlsInput input;
    const auto log = JSValue::object();
    const Scope scope(input, log);
    const auto camera = std::make_shared<PerspectiveCamera>();
    const auto control = nativeFirstPersonControlsConstructor().construct({nativeObject(camera), input.surface()});
    require(input.touchAction() == "none", "Connected surface must request disabled touch scrolling");
    call(control, "update", {0});
    input.pointerDown({.x = 40, .y = 25});
    require(input.takeSurfaceFocusRequest() && !input.takeSurfaceFocusRequest(), "Pointer down must request focus once");
    require(input.hasPointerCapture(), "Pointer down must capture the native pointer");
    input.pointerMove(64, 47);
    require(control.get("_pointerX").strictEquals(24) && control.get("_pointerY").strictEquals(22), "Movement must reach ownerDocument");
    call(control, "update", {1});
    require(camera->position.z < 0, "Pointer down must move the typed camera along its view");
    input.pointerCancel();
    require(!input.hasPointerCapture() && control.get("mouseDragOn").strictEquals(false), "Cancellation must release native capture");
    input.keyDown("KeyR");
    call(control, "update", {1});
    require(camera->position.y > 0, "Keyboard must reach the window and move along world Y");
    input.keyUp("KeyR");
    require(input.contextMenu(), "Enabled controls must prevent the context menu");
    call(control, "dispose");
    input.pointerDown(0);
    input.keyDown("KeyW");
    require(!input.takeSurfaceFocusRequest() && !input.hasPointerCapture() && !input.contextMenu(), "Disposing must remove surface handlers");
    require(input.touchAction().empty() && control.get("_keyForward").strictEquals(false), "Disposing must restore style and remove window handlers");
    std::cout << "FirstPersonControls native input host passed\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--native-host") {
            testNativeHost();
            return 0;
        }
        const bool typed = argc == 2 && std::string_view(argv[1]) == "--typed-camera";
        if (argc != 1 && !typed) throw std::invalid_argument("Usage: probe [--native-host|--typed-camera]");
        const auto input = Animation_detail::parseJSON(std::string(std::istreambuf_iterator<char>(std::cin), {}));
        auto output = JSValue::object();
        output.set("module", describeModule());
        auto fixtures = array();
        for (const auto& fixture : arrayItems(input)) {
            try {
                append(fixtures, runFixture(fixture, typed));
            } catch (...) {
                std::throw_with_nested(std::runtime_error("FirstPersonControls fixture " + fixture.get("name").toString()));
            }
            input.collectGarbage();
        }
        output.set("fixtures", fixtures);
        std::cout << output.toJSON()->dump();
        return 0;
    } catch (const std::exception& error) {
        printError(error);
        return 1;
    }
}
