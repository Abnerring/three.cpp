#include "extras/ControlsHost.h"
#include <stdexcept>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <atomic>
#include <vector>

namespace {
// ClipCursor is shared by windows on the desktop. Only one adapter in this
// process may hold it. Never dereference this pointer from another window thread.
std::atomic<NativeControlsWin32PointerLockState*> clipOwner{nullptr};

bool canTakePointerLock(HWND window) {
    return window && GetFocus() == window && IsWindowVisible(window) &&
           GetForegroundWindow() == GetAncestor(window, GA_ROOT) && !IsIconic(GetAncestor(window, GA_ROOT));
}

bool hasRawMouseRegistration(HWND window) {
    UINT count = 0;
    if (GetRegisteredRawInputDevices(nullptr, &count, sizeof(RAWINPUTDEVICE)) == static_cast<UINT>(-1) || count == 0) {
        return false;
    }
    std::vector<RAWINPUTDEVICE> devices(count);
    const UINT read = GetRegisteredRawInputDevices(devices.data(), &count, sizeof(RAWINPUTDEVICE));
    if (read == static_cast<UINT>(-1)) return false;
    for (UINT i = 0; i < read; ++i) {
        const auto& device = devices[i];
        if (device.usUsagePage != 1 || device.usUsage != 2 ||
            (device.hwndTarget && device.hwndTarget != window)) continue;
        return true;
    }
    return false;
}
} // namespace

struct NativeControlsWin32PointerLockState {
    HWND window = nullptr;
    RECT clip{};
    POINT center{};
    POINT previousPosition{};
    HCURSOR previousCursor = nullptr;
    bool raw = false;

    ~NativeControlsWin32PointerLockState() { release(); }

    bool centerCursor() {
        RECT client{};
        if (!GetClientRect(window, &client) || IsRectEmpty(&client)) return false;
        POINT topLeft{client.left, client.top};
        POINT bottomRight{client.right, client.bottom};
        if (!ClientToScreen(window, &topLeft) || !ClientToScreen(window, &bottomRight)) return false;
        const RECT nextClip{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
        if (!EqualRect(&clip, &nextClip)) {
            if (!ClipCursor(&nextClip)) return false;
            clip = nextClip;
        }
        center = {(client.left + client.right) / 2, (client.top + client.bottom) / 2};
        return SetCursorPos(topLeft.x + center.x - client.left, topLeft.y + center.y - client.top) != FALSE;
    }

    bool acquire(HWND requestedWindow, bool unadjustedMovement) {
        if (!canTakePointerLock(requestedWindow) || (unadjustedMovement && !hasRawMouseRegistration(requestedWindow))) {
            return false;
        }
        if (window) {
            if (window != requestedWindow) return false;
            raw = unadjustedMovement;
            return true;
        }
        if (!GetCursorPos(&previousPosition)) return false;
        auto* expected = static_cast<NativeControlsWin32PointerLockState*>(nullptr);
        if (!clipOwner.compare_exchange_strong(expected, this)) return false;
        window = requestedWindow;
        previousCursor = GetCursor();
        if (!centerCursor()) {
            release();
            return false;
        }
        raw = unadjustedMovement;
        SetCursor(nullptr);
        return true;
    }

    void release() noexcept {
        if (!window) return;
        const auto previousWindow = window;
        window = nullptr;
        if (!IsRectEmpty(&clip)) ClipCursor(nullptr);
        clip = {};
        if (GetForegroundWindow() == GetAncestor(previousWindow, GA_ROOT)) {
            SetCursor(previousCursor);
            SetCursorPos(previousPosition.x, previousPosition.y);
        }
        clipOwner.store(nullptr);
    }
};

namespace {
// PC set-1 scan positions correspond to physical KeyboardEvent.code values.
// The extended bit distinguishes right Control and navigation from the keypad.
const char* sourceKey(WPARAM virtualKey, LPARAM detail) {
    const auto bits = static_cast<std::uintptr_t>(detail);
    const auto scan = (bits >> 16) & 0xff;
    const bool extended = (bits & (std::uintptr_t{1} << 24)) != 0;
    // Num Lock and Pause share the low scan byte in Windows messages.
    if (scan == 0x45) {
        if (virtualKey == VK_NUMLOCK) return "NumLock";
        if (virtualKey == VK_PAUSE) return "Pause";
        return extended ? "NumLock" : "Pause";
    }
    if (extended) {
        switch (scan) {
        case 0x1c: return "NumpadEnter";
        case 0x1d: return "ControlRight";
        case 0x35: return "NumpadDivide";
        case 0x37: return "PrintScreen";
        case 0x38: return "AltRight";
        case 0x47: return "Home";
        case 0x48: return "ArrowUp";
        case 0x49: return "PageUp";
        case 0x4b: return "ArrowLeft";
        case 0x4d: return "ArrowRight";
        case 0x4f: return "End";
        case 0x50: return "ArrowDown";
        case 0x51: return "PageDown";
        case 0x52: return "Insert";
        case 0x53: return "Delete";
        case 0x5b: return "MetaLeft";
        case 0x5c: return "MetaRight";
        case 0x5d: return "ContextMenu";
        default: return "Unidentified";
        }
    }
    switch (scan) {
    case 0x01: return "Escape";
    case 0x02: return "Digit1";
    case 0x03: return "Digit2";
    case 0x04: return "Digit3";
    case 0x05: return "Digit4";
    case 0x06: return "Digit5";
    case 0x07: return "Digit6";
    case 0x08: return "Digit7";
    case 0x09: return "Digit8";
    case 0x0a: return "Digit9";
    case 0x0b: return "Digit0";
    case 0x0e: return "Backspace";
    case 0x0f: return "Tab";
    case 0x10: return "KeyQ";
    case 0x11: return "KeyW";
    case 0x12: return "KeyE";
    case 0x13: return "KeyR";
    case 0x14: return "KeyT";
    case 0x15: return "KeyY";
    case 0x16: return "KeyU";
    case 0x17: return "KeyI";
    case 0x18: return "KeyO";
    case 0x19: return "KeyP";
    case 0x1c: return "Enter";
    case 0x1d: return "ControlLeft";
    case 0x1e: return "KeyA";
    case 0x1f: return "KeyS";
    case 0x20: return "KeyD";
    case 0x21: return "KeyF";
    case 0x22: return "KeyG";
    case 0x23: return "KeyH";
    case 0x24: return "KeyJ";
    case 0x25: return "KeyK";
    case 0x26: return "KeyL";
    case 0x2a: return "ShiftLeft";
    case 0x2c: return "KeyZ";
    case 0x2d: return "KeyX";
    case 0x2e: return "KeyC";
    case 0x2f: return "KeyV";
    case 0x30: return "KeyB";
    case 0x31: return "KeyN";
    case 0x32: return "KeyM";
    case 0x36: return "ShiftRight";
    case 0x37: return "NumpadMultiply";
    case 0x38: return "AltLeft";
    case 0x39: return "Space";
    case 0x3a: return "CapsLock";
    case 0x3b: return "F1";
    case 0x3c: return "F2";
    case 0x3d: return "F3";
    case 0x3e: return "F4";
    case 0x3f: return "F5";
    case 0x40: return "F6";
    case 0x41: return "F7";
    case 0x42: return "F8";
    case 0x43: return "F9";
    case 0x44: return "F10";
    case 0x46: return "ScrollLock";
    case 0x47: return "Numpad7";
    case 0x48: return "Numpad8";
    case 0x49: return "Numpad9";
    case 0x4a: return "NumpadSubtract";
    case 0x4b: return "Numpad4";
    case 0x4c: return "Numpad5";
    case 0x4d: return "Numpad6";
    case 0x4e: return "NumpadAdd";
    case 0x4f: return "Numpad1";
    case 0x50: return "Numpad2";
    case 0x51: return "Numpad3";
    case 0x52: return "Numpad0";
    case 0x53: return "NumpadDecimal";
    case 0x54: return virtualKey == VK_SNAPSHOT ? "PrintScreen" : "Unidentified";
    case 0x57: return "F11";
    case 0x58: return "F12";
    default: return "Unidentified";
    }
}

bool keyPressed(int key) {
    return (GetKeyState(key) & 0x8000) != 0;
}

NativeControlsInput::Modifiers keyboardModifiers() {
    return {.altKey = keyPressed(VK_MENU), .ctrlKey = keyPressed(VK_CONTROL),
            .metaKey = keyPressed(VK_LWIN) || keyPressed(VK_RWIN), .shiftKey = keyPressed(VK_SHIFT)};
}

NativeControlsInput::Modifiers mouseModifiers(WPARAM keys) {
    auto modifiers = keyboardModifiers();
    modifiers.ctrlKey = (keys & MK_CONTROL) != 0;
    modifiers.shiftKey = (keys & MK_SHIFT) != 0;
    return modifiers;
}

struct MouseButton {
    int code = -1;
    WPARAM flag = 0;
};

constexpr WPARAM mouseButtonFlags = MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | MK_XBUTTON1 | MK_XBUTTON2;

MouseButton mouseButton(UINT message, WPARAM keys) {
    switch (message) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONUP: return {0, MK_LBUTTON};
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_MBUTTONUP: return {1, MK_MBUTTON};
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_RBUTTONUP: return {2, MK_RBUTTON};
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK:
    case WM_XBUTTONUP:
        if (GET_XBUTTON_WPARAM(keys) == XBUTTON1) return {3, MK_XBUTTON1};
        if (GET_XBUTTON_WPARAM(keys) == XBUTTON2) return {4, MK_XBUTTON2};
        break;
    default:
        break;
    }
    return {};
}

void syncMouseWindowState(NativeControlsInput& input, HWND window, bool hadCapture) {
    if (!window) return;
    if (input.takeSurfaceFocusRequest() && GetFocus() != window) SetFocus(window);
    const HWND capturedWindow = GetCapture();
    if (input.hasPointerCapture()) {
        if (capturedWindow != window) SetCapture(window);
    } else if (hadCapture && capturedWindow == window) {
        ReleaseCapture();
    }
}

void forwardMousePointer(NativeControlsInput& input, HWND window, UINT message, WPARAM keys, LPARAM detail) {
    const bool hadCapture = input.hasPointerCapture();
    try {
        if (message == WM_CANCELMODE) {
            input.pointerCancel();
        } else {
            const auto button = mouseButton(message, keys);
            if (message != WM_MOUSEMOVE && button.flag == 0) return;
            const NativeControlsInput::PointerEvent event{
                .x = static_cast<double>(GET_X_LPARAM(detail)),
                .y = static_cast<double>(GET_Y_LPARAM(detail)),
                .button = button.code,
                .modifiers = mouseModifiers(keys)
            };
            // wParam reports the buttons held after the change. The mouse
            // remains one active pointer while any other button is held.
            const bool otherButtonHeld = (keys & mouseButtonFlags & ~button.flag) != 0;
            if (message == WM_MOUSEMOVE || otherButtonHeld) {
                input.pointerMove(event);
            } else if (message == WM_LBUTTONUP || message == WM_MBUTTONUP ||
                       message == WM_RBUTTONUP || message == WM_XBUTTONUP) {
                input.pointerUp(event);
            } else {
                input.pointerDown(event);
            }
        }
    } catch (...) {
        syncMouseWindowState(input, window, hadCapture);
        throw;
    }
    syncMouseWindowState(input, window, hadCapture);
}

void forwardMouseWheel(NativeControlsInput& input, HWND window, WPARAM keys, LPARAM detail) {
    POINT position{GET_X_LPARAM(detail), GET_Y_LPARAM(detail)};
    if (window && !ScreenToClient(window, &position)) return;

    // Positive Win32 wheel deltas scroll up. Preserve fractional detents
    // and use the current Windows preference to choose line or page units.
    const double detents = -static_cast<double>(GET_WHEEL_DELTA_WPARAM(keys)) / WHEEL_DELTA;
    UINT lines = 0;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0)) lines = 3;
    const bool byPage = lines == WHEEL_PAGESCROLL;
    input.wheel({.deltaY = byPage ? detents : detents * lines,
                 .x = static_cast<double>(position.x), .y = static_cast<double>(position.y),
                 .deltaMode = byPage ? 2 : 1, .modifiers = mouseModifiers(keys)});
}

void leavePointerLock(NativeControlsInput& input, NativeControlsWin32PointerLockState& lock) {
    lock.release();
    input.setPointerLock(false);
}

bool pointerLockEnded(UINT message, WPARAM key) {
    return message == WM_KILLFOCUS || message == WM_CANCELMODE || message == WM_DESTROY ||
           message == WM_NCDESTROY || (message == WM_ACTIVATEAPP && !key) ||
           (message == WM_ACTIVATE && LOWORD(key) == WA_INACTIVE) ||
           (message == WM_SIZE && key == SIZE_MINIMIZED) ||
           ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && key == VK_ESCAPE);
}

void forwardLockedMouseMove(NativeControlsInput& input, NativeControlsWin32PointerLockState& lock,
                            LONG x, LONG y) {
    if (x == 0 && y == 0) return; // Ignore the synthetic move from recentering.
    if (!lock.centerCursor()) {
        leavePointerLock(input, lock);
        return;
    }
    input.relativeMouseMove(x, y);
}

void forwardRawMouseMove(NativeControlsInput& input, NativeControlsWin32PointerLockState& lock, LPARAM detail) {
    RAWINPUT data{};
    UINT size = sizeof(data);
    const UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(detail), RID_INPUT, &data, &size, sizeof(RAWINPUTHEADER));
    if (read < sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) || read == static_cast<UINT>(-1) ||
        data.header.dwType != RIM_TYPEMOUSE || (data.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) return;
    forwardLockedMouseMove(input, lock, data.data.mouse.lLastX, data.data.mouse.lLastY);
}
} // namespace

void syncNativeControlsWin32PointerLock(NativeControlsInput& input, void* handle) {
    const auto window = static_cast<HWND>(handle);
    auto& lock = input.win32PointerLockState();
    if (lock && lock->window && !canTakePointerLock(lock->window)) leavePointerLock(input, *lock);
    const auto request = input.takePointerLockRequest();
    if (!request) return;
    if (!request->lock) {
        if (lock) lock->release();
        input.setPointerLock(false);
        return;
    }
    if (!lock) lock = std::make_shared<NativeControlsWin32PointerLockState>();
    if (lock->acquire(window, request->unadjustedMovement)) input.setPointerLock(true);
    else input.pointerLockError();
}

bool forwardNativeControlsWin32Message(NativeControlsInput& input, void* handle,
                                       std::uint32_t message, std::uintptr_t key, std::intptr_t detail) {
    const auto window = static_cast<HWND>(handle);
    RECT bounds{};
    if (window && GetClientRect(window, &bounds)) {
        const auto width = static_cast<double>(bounds.right - bounds.left);
        const auto height = static_cast<double>(bounds.bottom - bounds.top);
        input.setWindowSize(width, height);
        input.setSurfaceBounds(0, 0, width, height);
    }

    const auto lock = input.win32PointerLockState();
    const bool ended = pointerLockEnded(message, key);
    if (lock && lock->window && lock->window == window && (ended || !canTakePointerLock(window))) {
        leavePointerLock(input, *lock);
    }
    if (message == WM_DESTROY || message == WM_NCDESTROY) {
        while (input.takePointerLockRequest()) {} // Requests for the destroyed surface cannot complete.
    }
    const bool locked = lock && lock->window && lock->window == window;
    bool handled = false;
    switch (message) {
    case WM_SETCURSOR:
        if (locked && LOWORD(detail) == HTCLIENT) {
            SetCursor(nullptr);
            handled = true;
        }
        break;
    case WM_MOVE:
    case WM_SIZE:
        if (locked && !lock->centerCursor()) leavePointerLock(input, *lock);
        break;
    case WM_INPUT:
        if (locked && lock->raw) forwardRawMouseMove(input, *lock, detail);
        break;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        input.keyDown(sourceKey(key, detail), keyboardModifiers());
        break;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        input.keyUp(sourceKey(key, detail), keyboardModifiers());
        break;
    case WM_MOUSEMOVE:
        if (locked) {
            if (!lock->raw) {
                forwardLockedMouseMove(input, *lock, GET_X_LPARAM(detail) - lock->center.x,
                                       GET_Y_LPARAM(detail) - lock->center.y);
            }
            break;
        }
        [[fallthrough]];
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONDBLCLK:
    case WM_LBUTTONUP:
    case WM_MBUTTONUP:
    case WM_RBUTTONUP:
    case WM_XBUTTONUP:
    case WM_CANCELMODE:
        forwardMousePointer(input, window, message, key, detail);
        break;
    case WM_CAPTURECHANGED:
        // Native pointerup clears the request before ReleaseCapture sends this message.
        if (input.hasPointerCapture()) input.pointerCancel();
        break;
    case WM_MOUSEWHEEL:
        forwardMouseWheel(input, window, key, detail);
        break;
    case WM_CONTEXTMENU:
        handled = input.contextMenu();
        break;
    default:
        break;
    }
    // A listener can queue a request. Handle one at a time to avoid recursively
    // draining requests created by lock/unlock callbacks.
    if (!ended) syncNativeControlsWin32PointerLock(input, handle);
    return handled;
}
#else
void syncNativeControlsWin32PointerLock(NativeControlsInput&, void*) {
    throw std::logic_error("Win32 controls input is unavailable on this platform");
}

bool forwardNativeControlsWin32Message(NativeControlsInput&, void*, std::uint32_t, std::uintptr_t, std::intptr_t) {
    throw std::logic_error("Win32 controls input is unavailable on this platform");
}
#endif
