#pragma once
#include "core/JSValue.h"
#include <cstdint>
#include <memory>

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
// Return true only when a context menu was prevented. Other messages preserve
// the caller's normal DefWindowProc handling. hwnd is the real HWND as void*.
bool forwardNativeControlsWin32Message(NativeControlsInput& input, void* hwnd,
                                      std::uint32_t message, std::uintptr_t wParam,
                                      std::intptr_t lParam);
