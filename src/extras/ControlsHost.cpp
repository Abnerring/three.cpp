#include "extras/ControlsHost.h"
#include <array>
#include <cmath>
#include <deque>
#include <span>
#include <stdexcept>
#include <thread>
#include <unordered_set>
#include <utility>

struct NativeControlsInput::State {
    double width=0,height=0,left=0,top=0,surfaceWidth=0,surfaceHeight=0;
    std::array<std::string,3> touch;
    std::array<std::string,3> cursors;
    std::unordered_set<double> capturedPointers;
    bool surfaceFocusRequested = false;
    bool pointerLocked = false;
    std::deque<PointerLockRequest> pointerLockRequests;
    PointerEvent lastMouse;
    std::array<JSWeakValue,3> targets;
};
struct NativeControlsBindingRegistry;
struct NativeControlsInput::BindingOwner {
    JSValue realm;
    std::weak_ptr<BindingOwner> self;
    std::weak_ptr<State> input;
    std::shared_ptr<NativeControlsWin32PointerLockState> win32PointerLock;
    std::shared_ptr<NativeControlsBindingRegistry> registry;
    std::thread::id thread;
    bool active=false;
    ~BindingOwner();
};
struct NativeControlsBindingRegistry {
    std::weak_ptr<NativeControlsInput::BindingOwner> active;
};
namespace {
using Args=std::vector<JSValue>;
constexpr const char* targetTag="native.ControlsInputTarget";
constexpr const char* styleTag="native.ControlsInputPolicy";
struct TargetState {std::shared_ptr<NativeControlsInput::State> input;unsigned kind;};
void own(JSValue object,const std::string& key,const JSValue& value){JSPropertyDescriptor d;d.value=value;d.writable=d.enumerable=d.configurable=true;object.defineProperty(key,d);}
JSValue argument(const Args& args,unsigned i){return i<args.size()?args[i]:JSValue{};}
std::shared_ptr<TargetState> targetState(const JSValue& value,const char* tag=targetTag){auto payload=std::static_pointer_cast<TargetState>(value.hostPayload(tag));if(!payload)throw JSTypeError("Illegal native controls input invocation");return payload;}
JSValue listeners(JSValue target,const std::string& type,bool create){auto map=target.getHostSlot("listeners");if(map.isUndefined()&&create){map=JSValue::object(nullptr);target.setHostSlot("listeners",map);}if(map.isUndefined())return {};auto list=map.get(type);if(list.isUndefined()&&create){list=JSValue::array();map.set(type,list);}return list;}
bool capturesEvent(const Args& args) {
    const auto options = argument(args, 2);
    return options.isObject() ? options.get("capture").toBoolean() : options.toBoolean();
}

JSValue add(const JSValue& self, const Args& args, const Args&) {
    targetState(self);
    const auto type = argument(args, 0).toString();
    const auto callback = argument(args, 1);
    if (callback.isNull() || callback.isUndefined()) return {};
    if (!callback.isCallable()) throw JSTypeError("Native controls listener must be callable");
    const bool capture = capturesEvent(args);
    auto list = listeners(self, type, true);
    for (std::uint32_t i = 0; i < list.length(); ++i) {
        const auto entry = list.get(std::to_string(i));
        if (!entry.get("removed").toBoolean() && entry.get("capture").toBoolean() == capture &&
            entry.get("callback").sameValue(callback)) return {};
    }
    auto entry = JSValue::object();
    own(entry, "callback", callback);
    own(entry, "capture", capture);
    own(entry, "removed", false);
    list.set(std::to_string(list.length()), entry);
    return {};
}

JSValue remove(const JSValue& self, const Args& args, const Args&) {
    targetState(self);
    const auto type = argument(args, 0).toString();
    const auto callback = argument(args, 1);
    const bool capture = capturesEvent(args);
    auto list = listeners(self, type, false);
    if (list.isUndefined()) return {};
    const auto length = list.length();
    for (std::uint32_t i = 0; i < length; ++i) {
        auto entry = list.get(std::to_string(i));
        if (!entry.get("removed").toBoolean() && entry.get("capture").toBoolean() == capture &&
            entry.get("callback").sameValue(callback)) {
            // A dispatch already in progress still holds this entry in its snapshot.
            entry.set("removed", true);
            entry.set("callback", JSValue{});
            for (auto next = i + 1; next < length; ++next) {
                list.set(std::to_string(next - 1), list.get(std::to_string(next)));
            }
            list.set("length", length - 1);
            break;
        }
    }
    return {};
}

void deliver(const JSValue& receiver, const std::string& type, JSValue event, bool capture) {
    const auto list = listeners(receiver, type, false);
    if (list.isUndefined()) return;
    std::vector<JSValue> snapshot;
    for (std::uint32_t i = 0; i < list.length(); ++i) snapshot.push_back(list.get(std::to_string(i)));
    event.set("currentTarget", receiver);
    for (const auto& entry : snapshot) {
        if (!entry.get("removed").toBoolean() && entry.get("capture").toBoolean() == capture) {
            entry.get("callback").call(receiver, {event});
        }
    }
}

bool dispatchEvent(std::span<const JSValue> path, const std::string& type, JSValue event) {
    if (event.isUndefined()) event = JSValue::object();
    if (!event.isObject()) throw JSTypeError("Native input event must be an object");
    event.set("type", type);
    event.set("target", path.front());
    event.set("currentTarget", path.front());
    event.set("defaultPrevented", false);
    event.set("preventDefault", JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        auto writable = self;
        writable.set("defaultPrevented", true);
        return {};
    }, {}, "preventDefault", 0));
    try {
        for (auto target = path.rbegin(); target != path.rend(); ++target) deliver(*target, type, event, true);
        for (const auto& target : path) deliver(target, type, event, false);
    } catch (...) {
        event.set("currentTarget", JSValue(nullptr));
        throw;
    }
    event.set("currentTarget", JSValue(nullptr));
    return event.get("defaultPrevented").toBoolean();
}

JSValue metric(const JSValue& self, const Args&, const Args& captures) {
    const auto state = targetState(self);
    const auto& data = *state->input;
    const auto field = captures[0].string();
    const bool surface = state->kind == static_cast<unsigned>(NativeControlsInput::Target::Surface);
    if (field == "innerWidth") return data.width;
    if (field == "innerHeight") return data.height;
    if (field == "offsetLeft") return surface ? data.left : 0;
    if (field == "offsetTop") return surface ? data.top : 0;
    if (field == "offsetWidth" || field == "clientWidth") return surface ? data.surfaceWidth : data.width;
    return surface ? data.surfaceHeight : data.height;
}

JSValue styleGet(const JSValue& self, const Args&, const Args& captures) {
    const auto state = targetState(self, styleTag);
    return captures[0].string() == "touchAction" ? state->input->touch[state->kind] : state->input->cursors[state->kind];
}

JSValue styleSet(const JSValue& self, const Args& args, const Args& captures) {
    const auto state = targetState(self, styleTag);
    auto& styles = captures[0].string() == "touchAction" ? state->input->touch : state->input->cursors;
    styles[state->kind] = argument(args, 0).toString();
    return {};
}

JSValue ownerDocument(const JSValue& self, const Args&, const Args&) {
    targetState(self);
    return self.getHostSlot("ownerDocument");
}

JSValue inputTarget(const std::shared_ptr<NativeControlsInput::State>& state, NativeControlsInput::Target which);

JSValue pointerLockElement(const JSValue& self, const Args&, const Args&) {
    const auto state = targetState(self)->input;
    if (!state->pointerLocked) return nullptr;
    auto element = self.getHostSlot("pointerLockElement");
    if (element.isUndefined()) {
        element = inputTarget(state, NativeControlsInput::Target::Surface);
        auto owner = self;
        owner.setHostSlot("pointerLockElement", element);
    }
    return element;
}

JSValue requestPointerLock(const JSValue& self, const Args& args, const Args&) {
    const auto state = targetState(self)->input;
    const auto options = argument(args, 0);
    const bool unadjustedMovement = !options.isNull() && !options.isUndefined() &&
                                    options.get("unadjustedMovement").toBoolean();
    state->pointerLockRequests.push_back({true, unadjustedMovement});
    return {};
}

JSValue exitPointerLock(const JSValue& self, const Args&, const Args&) {
    targetState(self)->input->pointerLockRequests.push_back({false, false});
    return {};
}

JSValue boundingRect(const JSValue& self, const Args&, const Args&) {
    const auto& data = *targetState(self)->input;
    auto rect = JSValue::object();
    rect.set("x", data.left);
    rect.set("y", data.top);
    rect.set("left", data.left);
    rect.set("top", data.top);
    rect.set("width", data.surfaceWidth);
    rect.set("height", data.surfaceHeight);
    rect.set("right", data.left + data.surfaceWidth);
    rect.set("bottom", data.top + data.surfaceHeight);
    return rect;
}

JSValue focusSurface(const JSValue& self, const Args&, const Args&) {
    targetState(self)->input->surfaceFocusRequested = true;
    return {};
}

JSValue pointerCapture(const JSValue& self, const Args& args, const Args& captures) {
    const auto state = targetState(self);
    const auto pointer = argument(args, 0).toNumber();
    const auto operation = captures[0].string();
    auto& captured = state->input->capturedPointers;
    if (operation == "hasPointerCapture") return captured.contains(pointer);
    if (operation == "releasePointerCapture") captured.erase(pointer);
    else if (std::isfinite(pointer)) captured.insert(pointer);
    return {};
}

void setModifiers(JSValue& event, const NativeControlsInput::Modifiers& modifiers) {
    event.set("altKey", modifiers.altKey);
    event.set("ctrlKey", modifiers.ctrlKey);
    event.set("metaKey", modifiers.metaKey);
    event.set("shiftKey", modifiers.shiftKey);
}

JSValue keyEvent(const std::string& code, const NativeControlsInput::Modifiers& modifiers) {
    auto event = JSValue::object();
    event.set("code", code);
    event.set("key", code == "ControlLeft" || code == "ControlRight" ? "Control" : code);
    setModifiers(event, modifiers);
    return event;
}

JSValue hostRealm(){static thread_local JSWeakValue weak;if(const auto value=weak.lock();value&&value->isObject())return *value;auto realm=JSValue::object(nullptr);realm.retainForHeapLifetime();weak=JSWeakValue(realm);return realm;}
std::shared_ptr<NativeControlsBindingRegistry> bindingRegistry(){
 static thread_local std::weak_ptr<NativeControlsBindingRegistry> weak;
 if(auto current=weak.lock())return current;
 auto current=std::make_shared<NativeControlsBindingRegistry>();weak=current;return current;
}
bool sameBindingOwner(const std::weak_ptr<NativeControlsInput::BindingOwner>& a,const std::weak_ptr<NativeControlsInput::BindingOwner>& b){return !a.owner_before(b)&&!b.owner_before(a);}
void releaseBinding(NativeControlsInput::BindingOwner& owner){
 if(!owner.active)return;
 // The owner retains this registry independently of TLS destruction order.
 auto registry=owner.registry;
 if(registry&&sameBindingOwner(registry->active,owner.self)){
  auto realm=owner.realm;
  realm.setInternalSlot("window",JSValue{});realm.setInternalSlot("document",JSValue{});
  registry->active.reset();
 }
 owner.active=false;owner.realm={};owner.registry.reset();
}

JSValue inputTarget(const std::shared_ptr<NativeControlsInput::State>& state, NativeControlsInput::Target which) {
    using Target = NativeControlsInput::Target;
    const auto index = static_cast<unsigned>(which);
    if (index >= state->targets.size()) throw std::invalid_argument("Unknown native controls target");
    if (const auto value = state->targets[index].lock(); value && value->isObject()) return *value;

    auto payload = std::make_shared<TargetState>(TargetState{state, index});
    auto result = JSValue::hostObject(payload, payload.get(), targetTag);
    auto hooks = std::make_shared<JSHostObjectHooks>();
    hooks->passiveFinalizer = true;
    result.setHostHooks(hooks);
    own(result, "addEventListener", JSValue::function(add, {}, "addEventListener", 2));
    own(result, "removeEventListener", JSValue::function(remove, {}, "removeEventListener", 2));
    for (const auto* key : {"innerWidth", "innerHeight", "offsetWidth", "offsetHeight", "offsetLeft", "offsetTop", "clientWidth", "clientHeight"}) {
        JSPropertyDescriptor d;
        d.getter = JSValue::function(metric, {key}, std::string("get ") + key, 0);
        d.enumerable = d.configurable = true;
        result.defineProperty(key, d);
    }
    if (which == Target::Surface) {
        result.setHostSlot("ownerDocument", inputTarget(state, Target::Document));
        JSPropertyDescriptor d;
        d.getter = JSValue::function(ownerDocument, {}, "get ownerDocument", 0);
        d.enumerable = d.configurable = true;
        result.defineProperty("ownerDocument", d);
        own(result, "getRootNode", JSValue::function(ownerDocument, {}, "getRootNode", 0));
        own(result, "focus", JSValue::function(focusSurface, {}, "focus", 0));
        own(result, "getBoundingClientRect", JSValue::function(boundingRect, {}, "getBoundingClientRect", 0));
        for (const auto* key : {"setPointerCapture", "releasePointerCapture", "hasPointerCapture"}) {
            own(result, key, JSValue::function(pointerCapture, {key}, key, 1));
        }
        own(result, "requestPointerLock", JSValue::function(requestPointerLock, {}, "requestPointerLock", 0));
    } else if (which == Target::Document) {
        JSPropertyDescriptor d;
        d.getter = JSValue::function(pointerLockElement, {}, "get pointerLockElement", 0);
        d.enumerable = d.configurable = true;
        result.defineProperty("pointerLockElement", d);
        own(result, "exitPointerLock", JSValue::function(exitPointerLock, {}, "exitPointerLock", 0));
    }
    auto stylePayload = std::make_shared<TargetState>(TargetState{state, index});
    auto style = JSValue::hostObject(stylePayload, stylePayload.get(), styleTag);
    style.setHostHooks(hooks);
    for (const auto* key : {"touchAction", "cursor"}) {
        JSPropertyDescriptor d;
        d.getter = JSValue::function(styleGet, {key}, std::string("get ") + key, 0);
        d.setter = JSValue::function(styleSet, {key}, std::string("set ") + key, 1);
        d.enumerable = d.configurable = true;
        style.defineProperty(key, d);
    }
    own(result, "style", style);
    state->targets[index] = JSWeakValue(result);
    return result;
}
} // namespace

NativeControlsInput::BindingOwner::~BindingOwner() {
    if (win32PointerLock) {
        win32PointerLock.reset();
        if (const auto state = input.lock()) state->pointerLocked = false;
    }
    releaseBinding(*this);
}

NativeControlsInput::NativeControlsInput()
    : state_(std::make_shared<State>()), binding_(std::make_shared<BindingOwner>()) {
    binding_->self = binding_;
    binding_->input = state_;
}

JSValue NativeControlsInput::target(Target which) const { return inputTarget(state_, which); }

std::shared_ptr<NativeControlsWin32PointerLockState>& NativeControlsInput::win32PointerLockState() {
    return binding_->win32PointerLock;
}

void NativeControlsInput::setWindowSize(double width,double height){state_->width=width;state_->height=height;}
void NativeControlsInput::setSurfaceBounds(double left,double top,double width,double height){state_->left=left;state_->top=top;state_->surfaceWidth=width;state_->surfaceHeight=height;}
std::string NativeControlsInput::touchAction(Target which) const { return state_->touch.at(static_cast<unsigned>(which)); }
std::string NativeControlsInput::cursor(Target which) const { return state_->cursors.at(static_cast<unsigned>(which)); }
bool NativeControlsInput::hasPointerCapture(int pointerId) const { return state_->capturedPointers.contains(pointerId); }
bool NativeControlsInput::takeSurfaceFocusRequest() { return std::exchange(state_->surfaceFocusRequested, false); }

std::optional<NativeControlsInput::PointerLockRequest> NativeControlsInput::takePointerLockRequest() {
    auto& requests = state_->pointerLockRequests;
    if (requests.empty()) return std::nullopt;
    const auto request = requests.front();
    requests.pop_front();
    return request;
}

bool NativeControlsInput::hasPointerLock() const { return state_->pointerLocked; }

void NativeControlsInput::setPointerLock(bool locked) const {
    if (state_->pointerLocked == locked) return;
    auto owner = document();
    owner.setHostSlot("pointerLockElement", locked ? surface() : JSValue{});
    state_->pointerLocked = locked;
    dispatch(Target::Document, "pointerlockchange");
}

void NativeControlsInput::pointerLockError() const { dispatch(Target::Document, "pointerlockerror"); }

void NativeControlsInput::relativeMouseMove(double movementX, double movementY) const {
    if (!state_->pointerLocked) return;
    auto event = JSValue::object();
    event.set("movementX", movementX);
    event.set("movementY", movementY);
    dispatchFromSurface("mousemove", event);
}

bool NativeControlsInput::dispatch(Target which, const std::string& type, JSValue event) const {
    return dispatchEvent(std::array{target(which)}, type, std::move(event));
}
bool NativeControlsInput::dispatchFromSurface(const std::string& type, JSValue event) const {
    return dispatchEvent(std::array{surface(), document(), window()}, type, std::move(event));
}
void NativeControlsInput::keyDown(const std::string& code, bool altKey) const { keyDown(code, Modifiers{.altKey = altKey}); }
void NativeControlsInput::keyDown(const std::string& code, const Modifiers& modifiers) const {
    dispatchFromSurface("keydown", keyEvent(code, modifiers));
}
void NativeControlsInput::keyUp(const std::string& code) const { keyUp(code, Modifiers{}); }
void NativeControlsInput::keyUp(const std::string& code, const Modifiers& modifiers) const {
    dispatchFromSurface("keyup", keyEvent(code, modifiers));
}

void NativeControlsInput::dispatchPointer(const std::string& type, const PointerEvent& pointer) const {
    if (pointer.pointerType == "mouse") state_->lastMouse = pointer;
    auto event = JSValue::object();
    event.set("button", pointer.button);
    const auto pointerId = pointer.pointerId;
    event.set("pointerId", pointerId);
    event.set("pointerType", pointer.pointerType);
    event.set("clientX", pointer.x);
    event.set("clientY", pointer.y);
    event.set("pageX", pointer.x);
    event.set("pageY", pointer.y);
    setModifiers(event, pointer.modifiers);
    const bool ended = type == "pointerup" || type == "pointercancel";
    try {
        dispatchFromSurface(type, event);
    } catch (...) {
        if (ended) state_->capturedPointers.erase(pointerId);
        throw;
    }
    if (ended) state_->capturedPointers.erase(pointerId);
}
void NativeControlsInput::pointerMove(double pageX, double pageY) const {
    auto event = state_->lastMouse;
    event.x = pageX;
    event.y = pageY;
    pointerMove(event);
}
void NativeControlsInput::pointerMove(const PointerEvent& event) const { dispatchPointer("pointermove", event); }
void NativeControlsInput::pointerDown(int button) const {
    auto event = state_->lastMouse;
    event.button = button;
    pointerDown(event);
}
void NativeControlsInput::pointerDown(const PointerEvent& event) const { dispatchPointer("pointerdown", event); }
void NativeControlsInput::pointerUp(int button) const {
    auto event = state_->lastMouse;
    event.button = button;
    pointerUp(event);
}
void NativeControlsInput::pointerUp(const PointerEvent& event) const { dispatchPointer("pointerup", event); }
void NativeControlsInput::pointerCancel() const {
    const auto event = state_->lastMouse;
    pointerCancel(event);
}
void NativeControlsInput::pointerCancel(const PointerEvent& event) const { dispatchPointer("pointercancel", event); }

bool NativeControlsInput::wheel(const WheelEvent& wheel) const {
    auto event = JSValue::object();
    event.set("clientX", wheel.x);
    event.set("clientY", wheel.y);
    event.set("deltaY", wheel.deltaY);
    event.set("deltaMode", wheel.deltaMode);
    setModifiers(event, wheel.modifiers);
    return dispatchFromSurface("wheel", event);
}
bool NativeControlsInput::contextMenu() const { return dispatchFromSurface("contextmenu"); }
void bindNativeControlsInput(const NativeControlsInput& input){
 const auto owner=input.binding_;
 if(!owner)throw JSTypeError("Cannot bind a moved native controls input");
 if(owner->active&&owner->thread!=std::this_thread::get_id())throw JSTypeError("Native controls binding belongs to another thread");
 auto realm=hostRealm();auto window=input.window(),document=input.document();
 auto registry=bindingRegistry();auto previous=registry->active.lock();
 // Validate and publish real host values while the local realm is rooted.
 realm.setInternalSlot("window",window);realm.setInternalSlot("document",document);
 if(previous&&previous!=owner){previous->active=false;previous->realm={};previous->registry.reset();}
 owner->realm=realm;owner->registry=registry;owner->thread=std::this_thread::get_id();owner->active=true;registry->active=owner;
}
void clearNativeControlsInput(){
 auto registry=bindingRegistry();
 if(auto owner=registry->active.lock()){releaseBinding(*owner);return;}
 auto realm=hostRealm();realm.setInternalSlot("window",JSValue{});realm.setInternalSlot("document",JSValue{});
}
JSValue nativeControlsHostBinding(const std::string& name){auto value=hostRealm().getInternalSlot(name);if(value.isUndefined())throw JSReferenceError(name+" is not defined");return value;}
