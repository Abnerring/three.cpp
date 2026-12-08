#pragma once
#include "core/JSValue.h"
#include <cstdint>
#include <memory>
#include <optional>

struct NativeControlsWin32PointerLockState;

// Native input/window boundary used by controls. This is not a DOM tree.
// Applications forward their platform events and supply viewport/surface metrics.
// JS listener edges live in managed properties/slots, not hidden C++ callbacks.
class NativeControlsInput {
  public:
    struct State;
    struct BindingOwner;
    enum class Target : unsigned { Window, Document, Surface };
    struct Modifiers {
        bool altKey = false;
        bool ctrlKey = false;
        bool metaKey = false;
        bool shiftKey = false;
    };
    struct PointerEvent {
        double x = 0;
        double y = 0;
        int button = 0;
        int pointerId = 1;
        std::string pointerType = "mouse";
        Modifiers modifiers;
    };
    struct WheelEvent {
        double deltaY = 0;
        double x = 0;
        double y = 0;
        int deltaMode = 0;
        Modifiers modifiers;
    };
    struct PointerLockRequest {
        bool lock;
        bool unadjustedMovement;
    };
    NativeControlsInput();
    JSValue target(Target which = Target::Surface) const;
    JSValue window() const { return target(Target::Window); }
    JSValue document() const { return target(Target::Document); }
    JSValue surface() const { return target(Target::Surface); }
    void setWindowSize(double width, double height);
    void setSurfaceBounds(double left, double top, double width, double height);
    std::string touchAction(Target which = Target::Surface) const;
    std::string cursor(Target which = Target::Surface) const;
    bool hasPointerCapture(int pointerId = 1) const;
    // Consume a focus() request from the controls surface at the window boundary.
    bool takeSurfaceFocusRequest();

    // Platform adapters consume requests in order and report actual transitions.
    // A request does not change pointerLockElement until the device is locked.
    std::optional<PointerLockRequest> takePointerLockRequest();
    bool hasPointerLock() const;
    void setPointerLock(bool locked) const;
    void pointerLockError() const;
    void relativeMouseMove(double movementX, double movementY) const;

    // Synchronous delivery to the explicit target. Callback exceptions propagate
    // to the caller and must be handled at the window procedure boundary.
    bool dispatch(Target which, const std::string& type, JSValue event = {}) const;
    // The native input helpers route events from the surface through its document
    // and window. Native coordinates are both client and page coordinates.
    void keyDown(const std::string& code, bool altKey = false) const;
    void keyDown(const std::string& code, const Modifiers& modifiers) const;
    void keyUp(const std::string& code) const;
    void keyUp(const std::string& code, const Modifiers& modifiers) const;
    void pointerMove(double pageX, double pageY) const;
    void pointerMove(const PointerEvent& event) const;
    void pointerDown(int button) const;
    void pointerDown(const PointerEvent& event) const;
    void pointerUp(int button) const;
    void pointerUp(const PointerEvent& event) const;
    void pointerCancel() const;
    void pointerCancel(const PointerEvent& event) const;
    bool wheel(const WheelEvent& event) const;
    bool contextMenu() const;
  private:
    bool dispatchFromSurface(const std::string& type, JSValue event = {}) const;
    void dispatchPointer(const std::string& type, const PointerEvent& event) const;
    std::shared_ptr<State> state_;
    // Deliberately separate from State: target payloads must not retain their
    // own managed roots through State -> target -> State.
    std::shared_ptr<BindingOwner> binding_;
    friend void bindNativeControlsInput(const NativeControlsInput& input);
    std::shared_ptr<NativeControlsWin32PointerLockState>& win32PointerLockState();
    friend void syncNativeControlsWin32PointerLock(NativeControlsInput&, void*);
    friend bool forwardNativeControlsWin32Message(NativeControlsInput&, void*, std::uint32_t,
                                                 std::uintptr_t, std::intptr_t);
};

// One source window/document binding per native JSValue realm. No global fake
// DOM objects are installed. Missing bindings throw only when source reads them.
// A bound input and its copies keep that realm alive until clear/rebind or the
// last copy is destroyed. Bound inputs use the owning JSValue thread; clearing
// an earlier/replaced input cannot remove a newer input's bindings.
void bindNativeControlsInput(const NativeControlsInput& input);
void clearNativeControlsInput();
JSValue nativeControlsHostBinding(const std::string& name);

// Forward real Win32 window messages from the application's WndProc. This does
// not create/pump a window or inject input. Mouse, wheel, keyboard, context-menu and
// cancel messages are supported; touch/pen synthesis is outside this adapter.
// The default surface is the whole window client area; forwarding refreshes
// its bounds from GetClientRect. Keyboard mapping uses standard PC scan-code
// positions; unknown/OEM positions remain Unidentified.
// Return true for a prevented context menu or to keep the cursor hidden while
// locked. For other messages preserve the caller's normal DefWindowProc handling
// (including WM_INPUT cleanup). hwnd is the real HWND as void*. Use this from the
// window thread and forward focus loss, cancel, and destruction messages.
bool forwardNativeControlsWin32Message(NativeControlsInput& input, void* hwnd,
                                      std::uint32_t message, std::uintptr_t wParam,
                                      std::intptr_t lParam);

// The message adapter also services requests after dispatching input. Call this
// on the window thread when requesting a lock outside of those messages. For
// unadjusted movement, the app registers the mouse for WM_INPUT on this window
// and forwards it. The adapter leaves process-wide Raw Input registration to
// the app. A lock requires a visible foreground window with keyboard focus.
void syncNativeControlsWin32PointerLock(NativeControlsInput& input, void* hwnd);
