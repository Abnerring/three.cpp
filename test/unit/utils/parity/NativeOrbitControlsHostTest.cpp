#include "cameras/PerspectiveCamera.h"
#include "controls/OrbitControls.h"
#include "extras/ControlsHost.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

#if defined(_WIN32)
#include <memory>
#include <type_traits>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
using Args = std::vector<JSValue>;

JSValue call(const JSValue& self, const std::string& name, const Args& args = {}) {
    return self.get(name).call(self, args);
}

void require(bool condition, const char* message) {
    if (!condition) throw std::logic_error(message);
}

double distance(const JSValue& controls) { return call(controls, "getDistance").toNumber(); }

void exerciseListenerRemovalDuringDispatch() {
    NativeControlsInput input;
    const auto surface = input.surface();
    const auto prevented = JSValue::function(+[](const JSValue&, const Args& args, const Args&) -> JSValue {
        call(args[0], "preventDefault");
        return {};
    }, {}, "preventContextMenu", 1);
    const auto removeNext = JSValue::function(+[](const JSValue& target, const Args&, const Args& captures) -> JSValue {
        call(target, "removeEventListener", {"contextmenu", captures[0]});
        return {};
    }, {prevented}, "removeContextMenuListener", 1);
    call(surface, "addEventListener", {"contextmenu", removeNext});
    call(surface, "addEventListener", {"contextmenu", prevented});
    require(!input.contextMenu(), "A listener removed during dispatch was still called");
    call(surface, "removeEventListener", {"contextmenu", removeNext});
    call(surface, "addEventListener", {"contextmenu", prevented});
    require(input.contextMenu(), "A removed listener could not be added again");
}

#if defined(_WIN32)
void exerciseWin32MouseButtonsAndKeyCode() {
    const HWND window = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 640, 480,
                                        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "Win32 could not create a hidden controls test window");
    const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> windowLifetime(window, DestroyWindow);

    NativeControlsInput input;
    const auto surface = input.surface();
    auto received = JSValue::array();
    const auto record = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto events = captures[0];
        auto event = args[0];
        const auto type = event.get("type").string();
        events.set(std::to_string(events.length()), type + ":" +
            (type == "keydown" ? event.get("code") : event.get("button")).toString());
        return {};
    }, {received}, "recordWin32Event", 1);
    for (const auto* name : {"pointerdown", "pointerup", "pointermove", "keydown"}) {
        call(surface, "addEventListener", {name, record});
    }
    const auto click = MAKELPARAM(210, 180);
    forwardNativeControlsWin32Message(input, window, WM_LBUTTONDOWN, MK_LBUTTON, click);
    forwardNativeControlsWin32Message(input, window, WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, click);
    forwardNativeControlsWin32Message(input, window, WM_LBUTTONUP, MK_RBUTTON, click);
    forwardNativeControlsWin32Message(input, window, WM_RBUTTONUP, 0, click);
    forwardNativeControlsWin32Message(input, window, WM_KEYDOWN, 'I', MAKELPARAM(1, 0x17));
    require(received.length() == 5 && received.get("0").string() == "pointerdown:0" &&
            received.get("1").string() == "pointermove:2" && received.get("2").string() == "pointermove:0" &&
            received.get("3").string() == "pointerup:2" && received.get("4").string() == "keydown:KeyI",
            "Win32 did not keep the pointer active until the last button was released or map the scan code for KeyI");
}
#endif

void exerciseOrbitOnNativeInput() {
    NativeControlsInput input;
    input.setWindowSize(1000, 800);
    input.setSurfaceBounds(40, 60, 720, 540);
    const auto surface = input.surface();
    const auto document = input.document();
    require(surface.get("ownerDocument").sameValue(document) && call(surface, "getRootNode").sameValue(document),
            "Orbit must see the document that receives native events");
    const auto rect = call(surface, "getBoundingClientRect");
    require(surface.get("clientWidth").toNumber() == 720 && surface.get("clientHeight").toNumber() == 540 &&
            rect.get("left").toNumber() == 40 && rect.get("top").toNumber() == 60 &&
            rect.get("right").toNumber() == 760 && rect.get("bottom").toNumber() == 600,
            "Orbit must use the configured surface bounds");

    const auto camera = nativePerspectiveCameraConstructor().construct({50, 4.0 / 3.0, .1, 1000});
    call(camera.get("position"), "set", {0, 0, 10});
    auto controls = nativeOrbitControlsConstructor().construct({camera, surface});
    controls.set("cursorStyle", "grab");
    require(input.touchAction() == "none" && input.cursor() == "grab", "Orbit did not set the surface policies");
    require(input.contextMenu(), "Orbit did not prevent a native context menu");

    auto events = JSValue::array();
    const auto log = JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto list = captures[0];
        list.set(std::to_string(list.length()), args[0].get("type"));
        return {};
    }, {events}, "recordOrbitEvent", 1);
    for (const auto* name : {"start", "change", "end"}) call(controls, "addEventListener", {name, log});

    input.pointerMove(280, 235);
    input.pointerDown(0);
    require(input.hasPointerCapture() && call(surface, "hasPointerCapture", {1}).toBoolean() && input.cursor() == "grabbing",
            "Native pointer down did not capture the mouse or enter the grabbing state");
    const auto position = camera.get("position");
    const double xBeforeMove = position.get("x").toNumber();
    auto localMove = JSValue::object();
    localMove.set("clientX", 400);
    localMove.set("clientY", 295);
    localMove.set("pointerType", "mouse");
    input.dispatch(NativeControlsInput::Target::Surface, "pointermove", localMove);
    require(position.get("x").toNumber() == xBeforeMove, "Explicit target delivery reached the document unexpectedly");
    input.pointerMove(355, 280);
    require(std::abs(position.get("x").toNumber() - xBeforeMove) > 1 && std::abs(distance(controls) - 10) < 1e-11,
            "Native drag did not orbit at a fixed camera distance");
    input.pointerUp(0);
    require(!input.hasPointerCapture() && input.cursor() == "grab", "Native pointer up did not release the capture");
    require(events.length() == 3 && events.get("0").string() == "start" &&
            events.get("1").string() == "change" && events.get("2").string() == "end",
            "Native drag emitted the wrong event sequence");
    input.pointerMove(475, 375);
    require(events.length() == 3, "Pointer up did not remove the document move listener");

    const double distanceBeforeWheel = distance(controls);
    controls.set("zoomToCursor", true);
    require(input.wheel({.deltaY = -120, .x = 640, .y = 130}), "Orbit did not prevent a native wheel event");
    require(distance(controls) < distanceBeforeWheel, "Native wheel did not zoom toward the cursor");
    controls.set("zoomToCursor", false);

    const NativeControlsInput::WheelEvent controlWheel{.deltaY = -45, .x = 400, .y = 330, .modifiers = {.ctrlKey = true}};
    input.keyDown("ControlLeft", NativeControlsInput::Modifiers{.ctrlKey = true});
    const double beforeControl = distance(controls);
    input.wheel(controlWheel);
    const double heldRatio = distance(controls) / beforeControl;
    input.keyUp("ControlLeft");
    const double afterControl = distance(controls);
    input.wheel(controlWheel);
    const double pinchRatio = distance(controls) / afterControl;
    require(heldRatio < 1 && pinchRatio < heldRatio, "Document capture did not distinguish Ctrl wheel from trackpad pinch");

    call(controls, "listenToKeyEvents", {document});
    const auto target = controls.get("target");
    const double yBeforeKey = target.get("y").toNumber();
    input.keyDown("ArrowUp");
    require(std::abs(target.get("y").toNumber() - yBeforeKey) > 0, "A native arrow key did not pan Orbit");

    NativeControlsInput::PointerEvent first{.x = 290, .y = 320, .pointerId = 41, .pointerType = "touch"};
    NativeControlsInput::PointerEvent second{.x = 510, .y = 320, .pointerId = 42, .pointerType = "touch"};
    const double beforeTouch = distance(controls);
    input.pointerDown(first);
    input.pointerDown(second);
    require(input.hasPointerCapture(41), "The first touch did not acquire capture");
    first.x -= 30;
    second.x += 30;
    input.pointerMove(first);
    input.pointerMove(second);
    input.pointerUp(second);
    input.pointerCancel(first);
    require(distance(controls) < beforeTouch && !input.hasPointerCapture(41) && !input.hasPointerCapture(42),
            "Native two-pointer dolly or pointer cancellation did not complete");

    call(controls, "dispose");
    const auto eventsAfterDispose = events.length();
    input.pointerDown(0);
    input.pointerMove(200, 100);
    input.pointerUp(0);
    input.keyDown("ArrowUp");
    require(!input.wheel({.deltaY = -100}) && !input.contextMenu() && !input.hasPointerCapture() &&
            input.touchAction().empty() && input.cursor() == "auto" && events.length() == eventsAfterDispose,
            "Orbit disposal left a native input listener or surface policy active");
}
}

int main() {
    try {
        exerciseListenerRemovalDuringDispatch();
        exerciseOrbitOnNativeInput();
#if defined(_WIN32)
        exerciseWin32MouseButtonsAndKeyCode();
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
