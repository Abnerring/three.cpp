#include "controls/PointerLockControls.h"
#include "extras/Controls.h"
#include "extras/ControlsHost.h"
#include "math/Vector3.h"
#include "ControlsParityHarness.h"
#include "core/JSGlobal.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
using namespace controls_parity;
using Target = NativeControlsInput::Target;

constexpr const char* methods[] = {
    "connect", "disconnect", "dispose", "getDirection", "moveForward", "moveRight", "lock", "unlock"
};
constexpr const char* properties[] = {"enabled", "state", "isLocked", "minPolarAngle", "maxPolarAngle", "pointerSpeed"};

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
                } else if (method.strictEquals("requestPointerLock")) {
                    const auto options = args.at(0);
                    auto keys = array();
                    for (const auto& key : options.keys()) append(keys, key);
                    record(log, {name, method, keys, options.get("unadjustedMovement")});
                } else {
                    record(log, {name, method, args.size()});
                }
                return original.call(self, args);
            }, {original, log, name, method}, method, original.get("length").toNumber()));
    }
}

struct Scope {
    JSValue global = nativeGlobalObject();
    std::optional<JSPropertyDescriptor> console = global.getOwnPropertyDescriptor("console");
    explicit Scope(const JSValue& log) {
        auto logger = JSValue::object();
        logger.set("error", JSValue::function(
            +[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
                record(captures[0], {"error", args.at(0)});
                return {};
            }, {log}));
        global.set("console", logger);
    }
    ~Scope() {
        if (console) global.defineProperty("console", *console);
        else global.erase("console");
    }
};

JSValue describeModule() {
    const auto facade = nativePointerLockControlsModule();
    const auto ctor = nativePointerLockControlsConstructor();
    const auto base = nativeControlsConstructor();
    const auto prototype = ctor.get("prototype");
    auto result = JSValue::object();
    auto exports = array();
    for (const auto& key : facade.keys()) append(exports, key);
    result.set("exports", exports);
    result.set("stableBinding", facade.get("PointerLockControls").sameValue(ctor));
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
            !position.get("2").sameValue(encode(z))) throw std::logic_error("Typed camera position differs");
        for (unsigned i = 0; i < rotation.size(); ++i) {
            if (!quaternion.get(std::to_string(i)).sameValue(encode(rotation[i]))) {
                throw std::logic_error("Typed camera quaternion differs");
            }
        }
    }

    auto result = JSValue::object();
    result.set("position", position);
    result.set("quaternion", quaternion);
    const auto elements = camera.wrapper.get("matrix").get("elements");
    result.set("matrixRight", array({encode(elements.get("0")), encode(elements.get("1")), encode(elements.get("2"))}));
    result.set("objectIdentity", control.get("object").sameValue(camera.wrapper));
    const auto element = control.get("domElement");
    result.set("element", element.isNull() ? element : JSValue(element.sameValue(input.surface()) ? "surface" : "alternate"));
    result.set("hostLock", array({input.hasPointerLock(), alternate.hasPointerLock()}));
    auto state = JSValue::object();
    for (const auto* key : properties) state.set(key, encode(control.get(key)));
    result.set("state", state);
    auto eventTargets = JSValue::object();
    for (const auto& key : log.get("seen").keys()) {
        const auto target = log.get("seen").get(key).get("target");
        eventTargets.set(key, target.isNull() ? JSValue(nullptr) : JSValue(target.sameValue(control)));
    }
    result.set("eventTargets", eventTargets);
    result.set("effects", log.get("effects"));
    log.set("effects", array());
    return result;
}

JSValue serviceRequest(NativeControlsInput& input, bool accept) {
    const auto request = input.takePointerLockRequest();
    if (!request) return nullptr;
    if (request->lock && !accept) input.pointerLockError();
    else input.setPointerLock(request->lock);
    return array({request->lock, request->unadjustedMovement});
}

JSValue runFixture(const JSValue& fixture, bool typed) {
    NativeControlsInput input, alternate;
    auto log = JSValue::object();
    log.set("effects", array());
    log.set("seen", JSValue::object());
    const Scope scope(log);
    const auto surface = input.surface();
    const auto alternateSurface = alternate.surface();
    trace(input.document(), "document", log, {"addEventListener", "removeEventListener", "exitPointerLock"});
    trace(alternate.document(), "alternateDocument", log, {"addEventListener", "removeEventListener", "exitPointerLock"});
    trace(surface, "surface", log, {"addEventListener", "removeEventListener", "requestPointerLock"});
    trace(alternateSurface, "alternate", log, {"addEventListener", "removeEventListener", "requestPointerLock"});

    const auto camera = cameraFor(fixture, typed);
    if (fixture.has("lookTarget")) call(camera.wrapper, "lookAt", arrayItems(fixture.get("lookTarget")));
    const auto ctor = nativePointerLockControlsConstructor();
    const auto control = fixture.get("connected").strictEquals(false) ? ctor.construct({camera.wrapper})
                                                                      : ctor.construct({camera.wrapper, surface});
    const auto listener = JSValue::function(
        +[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
            const auto event = args.at(0);
            const auto type = event.get("type").string();
            const auto& log = captures[0];
            auto seen = log.get("seen");
            record(log, {"control", type, self.get("isLocked"), event.get("target").sameValue(self), seen.get(type).sameValue(event)});
            seen.set(type, event);
            if (log.get("throwOn").strictEquals(type)) throw JSTypeError("Listener failed");
            return {};
        }, {log});
    for (const auto* type : {"lock", "unlock", "change"}) call(control, "addEventListener", {type, listener});

    auto result = JSValue::object();
    result.set("name", fixture.get("name"));
    result.set("initial", snapshot(camera, control, input, alternate, log));
    auto steps = array();
    for (const auto& step : arrayItems(fixture.get("steps"))) {
        auto observation = JSValue::object();
        try {
            const auto operation = step.get("op");
            const auto target = step.get("target");
            auto& host = target.strictEquals("alternate") || target.strictEquals("alternateDocument") ? alternate : input;
            JSValue returned;
            if (operation.strictEquals("set")) {
                auto writable = control;
                const auto values = step.get("values");
                for (const auto& key : values.keys()) writable.set(key, values.get(key));
            } else if (operation.strictEquals("throwOn")) {
                log.set("throwOn", step.get("type"));
            } else if (operation.strictEquals("event")) {
                const auto which = target.strictEquals("surface") || target.strictEquals("alternate") ? Target::Surface : Target::Document;
                returned = host.dispatch(which, step.get("type").string(), step.get("event"));
            } else if (operation.strictEquals("service")) {
                returned = serviceRequest(host, step.get("accept").toBoolean());
            } else if (operation.strictEquals("lost")) {
                host.setPointerLock(false);
            } else if (operation.strictEquals("updateMatrix")) {
                if (camera.typed) camera.typed->updateMatrix();
                else call(camera.wrapper, "updateMatrix");
            } else if (operation.strictEquals("direction")) {
                const auto vector = nativeVector3Constructor().construct({9, 8, 7});
                returned = array({call(control, "getDirection", {vector}).sameValue(vector), encodeVector(vector)});
            } else {
                const auto method = step.get("method").string();
                auto arguments = arrayItems(step.get("args"));
                if (method == "connect") arguments.at(0) = arguments[0].strictEquals("alternate") ? alternateSurface : surface;
                returned = call(control, method, arguments);
            }
            observation.set("result", returned.isUndefined() ? JSValue(nullptr) : returned);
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
    auto log = JSValue::object();
    log.set("effects", array());
    const Scope scope(log);
    const auto camera = std::make_shared<PerspectiveCamera>();
    const auto control = nativePointerLockControlsConstructor().construct({nativeObject(camera), input.surface()});
    const auto document = input.document();
    require(document.get("pointerLockElement").isNull(), "There must be no initial pointer lock");
    const auto quaternion = camera->quaternion.toArray();
    input.relativeMouseMove(30, -20);
    require(camera->quaternion.toArray() == quaternion, "Input must not deliver lock deltas before capture");
    call(control, "lock", {true});
    call(control, "unlock");
    require(control.get("isLocked").strictEquals(false), "Request must wait for the platform to report lock");
    auto request = input.takePointerLockRequest();
    require(request && request->lock && request->unadjustedMovement, "Raw request must reach the platform");
    input.setPointerLock(true);
    require(control.get("isLocked").strictEquals(true) && document.get("pointerLockElement").sameValue(input.surface()),
            "Capture must publish the surface and deliver the lock event");
    input.relativeMouseMove(30, -20);
    require(camera->quaternion.toArray() != quaternion, "Relative movement must rotate a native camera");
    request = input.takePointerLockRequest();
    require(request && !request->lock, "Exit must be queued behind the original lock request");
    input.setPointerLock(false);
    require(control.get("isLocked").strictEquals(false) && document.get("pointerLockElement").isNull(),
            "Losing capture must clear the surface and update the control");
#if defined(_WIN32)
    const auto window = CreateWindowExW(0, L"STATIC", L"PointerLockControls test", WS_POPUP,
                                        0, 0, 200, 150, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "The test needs a hidden Win32 window");
    call(control, "lock");
    try {
        syncNativeControlsWin32PointerLock(input, window);
    } catch (...) {
        DestroyWindow(window);
        throw;
    }
    DestroyWindow(window);
    require(!input.hasPointerLock() && !input.takePointerLockRequest(), "Win32 must reject lock on a hidden window");
    require(log.get("effects").length() == 1, "Win32 acquisition failure must report one pointer lock error");
#endif
    input.setPointerLock(true);
    const auto rotated = camera->quaternion.toArray();
    call(control, "dispose");
    require(input.hasPointerLock() && !input.takePointerLockRequest(), "Disposing controls must not request an unlock");
    input.relativeMouseMove(25, 10);
    require(camera->quaternion.toArray() == rotated, "Disposed controls must not receive relative movement");
    input.setPointerLock(false);
    require(control.get("isLocked").strictEquals(true), "Disposed controls must not receive the unlock event");
    std::cout << "PointerLockControls native input host passed\n";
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
                std::throw_with_nested(std::runtime_error("PointerLockControls fixture " + fixture.get("name").toString()));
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
