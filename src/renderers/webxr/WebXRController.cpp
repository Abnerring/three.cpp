// Port of src/renderers/webxr/WebXRController.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "renderers/webxr/WebXRController.h"

#include "core/JSIterator.h"
#include "core/JSModuleObject.h"
#include "math/Vector3.h"
#include "objects/Group.h"

namespace {
using Args = std::vector<JSValue>;

const std::string& classSource();

JSValue argument(const Args& args, std::size_t index) {
    return index < args.size() ? args[index] : JSValue{};
}

void own(JSValue object, const char* key, const JSValue& value) {
    JSPropertyDescriptor descriptor;
    descriptor.value = value;
    descriptor.configurable = descriptor.enumerable = descriptor.writable = true;
    object.defineProperty(key, descriptor);
}

JSValue event(const char* type) {
    auto value = JSValue::object();
    own(value, "type", type);
    return value;
}

JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}

JSValue construct(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    self.set("_targetRay", nullptr);
    self.set("_grip", nullptr);
    self.set("_hand", nullptr);
    return {};
}

JSValue getHandSpace(const JSValue& receiver, const Args&, const Args&) {
    auto self = receiver;
    if (self.get("_hand").isNull()) {
        self.set("_hand", nativeGroupConstructor().construct());
        self.get("_hand").set("matrixAutoUpdate", false);
        self.get("_hand").set("visible", false);
        self.get("_hand").set("joints", JSValue::object());
        auto hand = self.get("_hand");
        auto inputState = JSValue::object();
        own(inputState, "pinching", false);
        hand.set("inputState", inputState);
    }
    return self.get("_hand");
}

JSValue poseSpace(JSValue self, const char* field, bool grip) {
    if (self.get(field).isNull()) {
        self.set(field, nativeGroupConstructor().construct());
        self.get(field).set("matrixAutoUpdate", false);
        self.get(field).set("visible", false);
        self.get(field).set("hasLinearVelocity", false);
        self.get(field).set("linearVelocity", nativeVector3Constructor().construct());
        self.get(field).set("hasAngularVelocity", false);
        self.get(field).set("angularVelocity", nativeVector3Constructor().construct());
        if (grip) self.get(field).set("eventsEnabled", false);
    }
    return self.get(field);
}

JSValue getTargetRaySpace(const JSValue& self, const Args&, const Args&) {
    return poseSpace(self, "_targetRay", false);
}

JSValue getGripSpace(const JSValue& self, const Args&, const Args&) {
    return poseSpace(self, "_grip", true);
}

JSValue dispatchEvent(const JSValue& self, const Args& args, const Args&) {
    const auto dispatched = argument(args, 0);
    for (const auto* field : {"_targetRay", "_grip", "_hand"}) {
        if (!self.get(field).isNull()) call(self.get(field), "dispatchEvent", {dispatched});
    }
    return self;
}

void dispatchSourceEvent(const JSValue& self, const char* type, const JSValue& inputSource) {
    const auto dispatch = self.get("dispatchEvent");
    auto dispatched = event(type);
    own(dispatched, "data", inputSource);
    dispatch.call(self, {dispatched});
}

template<class Body>
void forEachJoint(const JSValue& source, Body body) {
    auto joints = getJSIterator(call(source.get("hand"), "values"));
    while (const auto joint = stepJSIterator(joints)) {
        try {
            body(*joint);
        } catch (...) {
            closeJSIterator(joints, std::current_exception());
        }
    }
}

JSValue connect(const JSValue& self, const Args& args, const Args&) {
    const auto source = argument(args, 0);
    if (source.toBoolean() && source.get("hand").toBoolean()) {
        const auto hand = self.get("_hand");
        if (hand.toBoolean()) {
            forEachJoint(source, [&](const JSValue& joint) { call(self, "_getHandJoint", {hand, joint}); });
        }
    }
    dispatchSourceEvent(self, "connected", source);
    return self;
}

JSValue disconnect(const JSValue& self, const Args& args, const Args&) {
    dispatchSourceEvent(self, "disconnected", argument(args, 0));
    for (const auto* field : {"_targetRay", "_grip", "_hand"}) {
        if (!self.get(field).isNull()) self.get(field).set("visible", false);
    }
    return self;
}

void updateMatrix(JSValue group, const JSValue& pose) {
    auto matrix = group.get("matrix");
    const auto fromArray = matrix.get("fromArray");
    fromArray.call(matrix, {pose.get("transform").get("matrix")});
    matrix = group.get("matrix");
    const auto decompose = matrix.get("decompose");
    decompose.call(matrix, {group.get("position"), group.get("quaternion"), group.get("scale")});
    group.set("matrixWorldNeedsUpdate", true);
}

void updateVelocity(JSValue group, const JSValue& pose, const char* valueKey, const char* flagKey) {
    if (pose.get(valueKey).toBoolean()) {
        group.set(flagKey, true);
        const auto velocity = group.get(valueKey);
        const auto copy = velocity.get("copy");
        copy.call(velocity, {pose.get(valueKey)});
    } else {
        group.set(flagKey, false);
    }
}

void updatePose(const JSValue& group, const JSValue& pose) {
    updateMatrix(group, pose);
    updateVelocity(group, pose, "linearVelocity", "hasLinearVelocity");
    updateVelocity(group, pose, "angularVelocity", "hasAngularVelocity");
}

void pinchEvent(const JSValue& self, const JSValue& hand, const JSValue& source, bool pinching) {
    hand.get("inputState").set("pinching", pinching);
    const auto dispatch = self.get("dispatchEvent");
    auto dispatched = event(pinching ? "pinchstart" : "pinchend");
    own(dispatched, "handedness", source.get("handedness"));
    own(dispatched, "target", self);
    dispatch.call(self, {dispatched});
}

void updateHand(const JSValue& self, const JSValue& hand, const JSValue& source,
                const JSValue& frame, const JSValue& referenceSpace) {
    forEachJoint(source, [&](const JSValue& inputJoint) {
        const auto pose = call(frame, "getJointPose", {inputJoint, referenceSpace});
        auto joint = call(self, "_getHandJoint", {hand, inputJoint});
        if (!pose.isNull()) {
            updateMatrix(joint, pose);
            joint.set("jointRadius", pose.get("radius"));
        }
        joint.set("visible", !pose.isNull());
    });

    const auto index = hand.get("joints").get("index-finger-tip");
    const auto thumb = hand.get("joints").get("thumb-tip");
    const auto position = index.get("position");
    const auto distanceTo = position.get("distanceTo");
    const auto distance = distanceTo.call(position, {thumb.get("position")});
    constexpr double distanceToPinch = 0.02, threshold = 0.005;
    if (hand.get("inputState").get("pinching").toBoolean() && distance.toNumber() > distanceToPinch + threshold) {
        pinchEvent(self, hand, source, false);
    } else if (!hand.get("inputState").get("pinching").toBoolean() && distance.toNumber() <= distanceToPinch - threshold) {
        pinchEvent(self, hand, source, true);
    }
}

JSValue getPose(const JSValue& frame, const JSValue& source, const char* space, const JSValue& referenceSpace) {
    const auto get = frame.get("getPose");
    return get.call(frame, {source.get(space), referenceSpace});
}

JSValue update(const JSValue& self, const Args& args, const Args& captures) {
    const auto source = argument(args, 0), frame = argument(args, 1), referenceSpace = argument(args, 2);
    JSValue inputPose = nullptr, gripPose = nullptr;
    bool hasHandPose = false;
    auto targetRay = self.get("_targetRay");
    auto grip = self.get("_grip");
    auto hand = self.get("_hand");
    if (source.toBoolean() && !frame.get("session").get("visibilityState").strictEquals("visible-blurred")) {
        if (hand.toBoolean() && source.get("hand").toBoolean()) {
            hasHandPose = true;
            updateHand(self, hand, source, frame, referenceSpace);
        } else if (!grip.isNull() && source.get("gripSpace").toBoolean()) {
            gripPose = getPose(frame, source, "gripSpace", referenceSpace);
            if (!gripPose.isNull()) {
                updatePose(grip, gripPose);
                if (grip.get("eventsEnabled").toBoolean()) {
                    const auto dispatch = grip.get("dispatchEvent");
                    auto dispatched = event("gripUpdated");
                    own(dispatched, "data", source);
                    own(dispatched, "target", self);
                    dispatch.call(grip, {dispatched});
                }
            }
        }
        if (!targetRay.isNull()) {
            inputPose = getPose(frame, source, "targetRaySpace", referenceSpace);
            if (inputPose.isNull() && !gripPose.isNull()) inputPose = gripPose;
            if (!inputPose.isNull()) {
                updatePose(targetRay, inputPose);
                call(self, "dispatchEvent", {captures[0]});
            }
        }
    }
    if (!targetRay.isNull()) targetRay.set("visible", !inputPose.isNull());
    if (!grip.isNull()) grip.set("visible", !gripPose.isNull());
    if (!hand.isNull()) hand.set("visible", hasHandPose);
    return self;
}

JSValue getHandJoint(const JSValue&, const Args& args, const Args&) {
    const auto hand = argument(args, 0), inputJoint = argument(args, 1);
    if (hand.get("joints").get(inputJoint.get("jointName")).isUndefined()) {
        auto joint = nativeGroupConstructor().construct();
        joint.set("matrixAutoUpdate", false);
        joint.set("visible", false);
        hand.get("joints").set(inputJoint.get("jointName"), joint);
        call(hand, "add", {joint});
    }
    return hand.get("joints").get(inputJoint.get("jointName"));
}
} // namespace

JSValue nativeWebXRControllerConstructor() {
    static thread_local JSWeakValue cached;
    if (const auto constructor = cached.lock(); constructor && constructor->isConstructible()) return *constructor;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "WebXRController");
    auto constructor = JSValue::constructor(construct, {}, "WebXRController", 0);
    const auto& source = classSource();
    constructor.setFunctionSourceText(source);
    auto prototype = constructor.get("prototype");
    auto define = [&](const char* name, int length, JSValue::NativeFunction body, const Args& captures = {}) {
        auto method = JSValue::function(body, captures, name, length);
        const auto start = source.find(std::string("\n\t") + name + "(") + 2;
        const auto end = source.find("\n\t}", start) + 3;
        method.setFunctionSourceText(source.substr(start, end - start));
        JSPropertyDescriptor descriptor;
        descriptor.value = method;
        descriptor.writable = descriptor.configurable = true;
        prototype.defineProperty(name, descriptor);
    };
    define("getHandSpace", 0, getHandSpace);
    define("getTargetRaySpace", 0, getTargetRaySpace);
    define("getGripSpace", 0, getGripSpace);
    define("dispatchEvent", 1, dispatchEvent);
    define("connect", 1, connect);
    define("disconnect", 1, disconnect);
    define("update", 3, update, {event("move")});
    define("_getHandJoint", 2, getHandJoint);
    constructor.retainForHeapLifetime();
    cached = JSWeakValue(constructor);
    return constructor;
}

namespace {
// Original class source for Function.prototype.toString.
const std::string& classSource() {
    static const std::string source =
        "class WebXRController {\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Constructs a new XR controller.\r\n"
        "\t */\r\n"
        "\tconstructor() {\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * A group representing the target ray space\r\n"
        "\t\t * of the XR controller.\r\n"
        "\t\t *\r\n"
        "\t\t * @private\r\n"
        "\t\t * @type {?Group}\r\n"
        "\t\t * @default null\r\n"
        "\t\t */\r\n"
        "\t\tthis._targetRay = null;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * A group representing the grip space\r\n"
        "\t\t * of the XR controller.\r\n"
        "\t\t *\r\n"
        "\t\t * @private\r\n"
        "\t\t * @type {?Group}\r\n"
        "\t\t * @default null\r\n"
        "\t\t */\r\n"
        "\t\tthis._grip = null;\r\n"
        "\r\n"
        "\t\t/**\r\n"
        "\t\t * A group representing the hand space\r\n"
        "\t\t * of the XR controller.\r\n"
        "\t\t *\r\n"
        "\t\t * @private\r\n"
        "\t\t * @type {?Group}\r\n"
        "\t\t * @default null\r\n"
        "\t\t */\r\n"
        "\t\tthis._hand = null;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Returns a group representing the hand space of the XR controller.\r\n"
        "\t *\r\n"
        "\t * @return {Group} A group representing the hand space of the XR controller.\r\n"
        "\t */\r\n"
        "\tgetHandSpace() {\r\n"
        "\r\n"
        "\t\tif ( this._hand === null ) {\r\n"
        "\r\n"
        "\t\t\tthis._hand = new Group();\r\n"
        "\t\t\tthis._hand.matrixAutoUpdate = false;\r\n"
        "\t\t\tthis._hand.visible = false;\r\n"
        "\r\n"
        "\t\t\tthis._hand.joints = {};\r\n"
        "\t\t\tthis._hand.inputState = { pinching: false };\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this._hand;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Returns a group representing the target ray space of the XR controller.\r\n"
        "\t *\r\n"
        "\t * @return {Group} A group representing the target ray space of the XR controller.\r\n"
        "\t */\r\n"
        "\tgetTargetRaySpace() {\r\n"
        "\r\n"
        "\t\tif ( this._targetRay === null ) {\r\n"
        "\r\n"
        "\t\t\tthis._targetRay = new Group();\r\n"
        "\t\t\tthis._targetRay.matrixAutoUpdate = false;\r\n"
        "\t\t\tthis._targetRay.visible = false;\r\n"
        "\t\t\tthis._targetRay.hasLinearVelocity = false;\r\n"
        "\t\t\tthis._targetRay.linearVelocity = new Vector3();\r\n"
        "\t\t\tthis._targetRay.hasAngularVelocity = false;\r\n"
        "\t\t\tthis._targetRay.angularVelocity = new Vector3();\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this._targetRay;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Returns a group representing the grip space of the XR controller.\r\n"
        "\t *\r\n"
        "\t * @return {Group} A group representing the grip space of the XR controller.\r\n"
        "\t */\r\n"
        "\tgetGripSpace() {\r\n"
        "\r\n"
        "\t\tif ( this._grip === null ) {\r\n"
        "\r\n"
        "\t\t\tthis._grip = new Group();\r\n"
        "\t\t\tthis._grip.matrixAutoUpdate = false;\r\n"
        "\t\t\tthis._grip.visible = false;\r\n"
        "\t\t\tthis._grip.hasLinearVelocity = false;\r\n"
        "\t\t\tthis._grip.linearVelocity = new Vector3();\r\n"
        "\t\t\tthis._grip.hasAngularVelocity = false;\r\n"
        "\t\t\tthis._grip.angularVelocity = new Vector3();\r\n"
        "\t\t\tthis._grip.eventsEnabled = false;\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this._grip;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Dispatches the given event to the groups representing\r\n"
        "\t * the different coordinate spaces of the XR controller.\r\n"
        "\t *\r\n"
        "\t * @param {Object} event - The event to dispatch.\r\n"
        "\t * @return {WebXRController} A reference to this instance.\r\n"
        "\t */\r\n"
        "\tdispatchEvent( event ) {\r\n"
        "\r\n"
        "\t\tif ( this._targetRay !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._targetRay.dispatchEvent( event );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( this._grip !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._grip.dispatchEvent( event );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( this._hand !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._hand.dispatchEvent( event );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Connects the controller with the given XR input source.\r\n"
        "\t *\r\n"
        "\t * @param {XRInputSource} inputSource - The input source.\r\n"
        "\t * @return {WebXRController} A reference to this instance.\r\n"
        "\t */\r\n"
        "\tconnect( inputSource ) {\r\n"
        "\r\n"
        "\t\tif ( inputSource && inputSource.hand ) {\r\n"
        "\r\n"
        "\t\t\tconst hand = this._hand;\r\n"
        "\r\n"
        "\t\t\tif ( hand ) {\r\n"
        "\r\n"
        "\t\t\t\tfor ( const inputjoint of inputSource.hand.values() ) {\r\n"
        "\r\n"
        "\t\t\t\t\t// Initialize hand with joints when connected\r\n"
        "\t\t\t\t\tthis._getHandJoint( hand, inputjoint );\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t}\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tthis.dispatchEvent( { type: 'connected', data: inputSource } );\r\n"
        "\r\n"
        "\t\treturn this;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Disconnects the controller from the given XR input source.\r\n"
        "\t *\r\n"
        "\t * @param {XRInputSource} inputSource - The input source.\r\n"
        "\t * @return {WebXRController} A reference to this instance.\r\n"
        "\t */\r\n"
        "\tdisconnect( inputSource ) {\r\n"
        "\r\n"
        "\t\tthis.dispatchEvent( { type: 'disconnected', data: inputSource } );\r\n"
        "\r\n"
        "\t\tif ( this._targetRay !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._targetRay.visible = false;\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( this._grip !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._grip.visible = false;\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( this._hand !== null ) {\r\n"
        "\r\n"
        "\t\t\tthis._hand.visible = false;\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Updates the controller with the given input source, XR frame and reference space.\r\n"
        "\t * This updates the transformations of the groups that represent the different\r\n"
        "\t * coordinate systems of the controller.\r\n"
        "\t *\r\n"
        "\t * @param {XRInputSource} inputSource - The input source.\r\n"
        "\t * @param {XRFrame} frame - The XR frame.\r\n"
        "\t * @param {XRReferenceSpace} referenceSpace - The reference space.\r\n"
        "\t * @return {WebXRController} A reference to this instance.\r\n"
        "\t */\r\n"
        "\tupdate( inputSource, frame, referenceSpace ) {\r\n"
        "\r\n"
        "\t\tlet inputPose = null;\r\n"
        "\t\tlet gripPose = null;\r\n"
        "\t\tlet handPose = null;\r\n"
        "\r\n"
        "\t\tconst targetRay = this._targetRay;\r\n"
        "\t\tconst grip = this._grip;\r\n"
        "\t\tconst hand = this._hand;\r\n"
        "\r\n"
        "\t\tif ( inputSource && frame.session.visibilityState !== 'visible-blurred' ) {\r\n"
        "\r\n"
        "\t\t\tif ( hand && inputSource.hand ) {\r\n"
        "\r\n"
        "\t\t\t\thandPose = true;\r\n"
        "\r\n"
        "\t\t\t\tfor ( const inputjoint of inputSource.hand.values() ) {\r\n"
        "\r\n"
        "\t\t\t\t\t// Update the joints groups with the XRJoint poses\r\n"
        "\t\t\t\t\tconst jointPose = frame.getJointPose( inputjoint, referenceSpace );\r\n"
        "\r\n"
        "\t\t\t\t\t// The transform of this joint will be updated with the joint pose on each frame\r\n"
        "\t\t\t\t\tconst joint = this._getHandJoint( hand, inputjoint );\r\n"
        "\r\n"
        "\t\t\t\t\tif ( jointPose !== null ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\tjoint.matrix.fromArray( jointPose.transform.matrix );\r\n"
        "\t\t\t\t\t\tjoint.matrix.decompose( joint.position, joint.quaternion, joint.scale );\r\n"
        "\t\t\t\t\t\tjoint.matrixWorldNeedsUpdate = true;\r\n"
        "\t\t\t\t\t\tjoint.jointRadius = jointPose.radius;\r\n"
        "\r\n"
        "\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\tjoint.visible = jointPose !== null;\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t// Custom events\r\n"
        "\r\n"
        "\t\t\t\t// Check pinchz\r\n"
        "\t\t\t\tconst indexTip = hand.joints[ 'index-finger-tip' ];\r\n"
        "\t\t\t\tconst thumbTip = hand.joints[ 'thumb-tip' ];\r\n"
        "\t\t\t\tconst distance = indexTip.position.distanceTo( thumbTip.position );\r\n"
        "\r\n"
        "\t\t\t\tconst distanceToPinch = 0.02;\r\n"
        "\t\t\t\tconst threshold = 0.005;\r\n"
        "\r\n"
        "\t\t\t\tif ( hand.inputState.pinching && distance > distanceToPinch + threshold ) {\r\n"
        "\r\n"
        "\t\t\t\t\thand.inputState.pinching = false;\r\n"
        "\t\t\t\t\tthis.dispatchEvent( {\r\n"
        "\t\t\t\t\t\ttype: 'pinchend',\r\n"
        "\t\t\t\t\t\thandedness: inputSource.handedness,\r\n"
        "\t\t\t\t\t\ttarget: this\r\n"
        "\t\t\t\t\t} );\r\n"
        "\r\n"
        "\t\t\t\t} else if ( ! hand.inputState.pinching && distance <= distanceToPinch - threshold ) {\r\n"
        "\r\n"
        "\t\t\t\t\thand.inputState.pinching = true;\r\n"
        "\t\t\t\t\tthis.dispatchEvent( {\r\n"
        "\t\t\t\t\t\ttype: 'pinchstart',\r\n"
        "\t\t\t\t\t\thandedness: inputSource.handedness,\r\n"
        "\t\t\t\t\t\ttarget: this\r\n"
        "\t\t\t\t\t} );\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t} else {\r\n"
        "\r\n"
        "\t\t\t\tif ( grip !== null && inputSource.gripSpace ) {\r\n"
        "\r\n"
        "\t\t\t\t\tgripPose = frame.getPose( inputSource.gripSpace, referenceSpace );\r\n"
        "\r\n"
        "\t\t\t\t\tif ( gripPose !== null ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\tgrip.matrix.fromArray( gripPose.transform.matrix );\r\n"
        "\t\t\t\t\t\tgrip.matrix.decompose( grip.position, grip.quaternion, grip.scale );\r\n"
        "\t\t\t\t\t\tgrip.matrixWorldNeedsUpdate = true;\r\n"
        "\r\n"
        "\t\t\t\t\t\tif ( gripPose.linearVelocity ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\t\tgrip.hasLinearVelocity = true;\r\n"
        "\t\t\t\t\t\t\tgrip.linearVelocity.copy( gripPose.linearVelocity );\r\n"
        "\r\n"
        "\t\t\t\t\t\t} else {\r\n"
        "\r\n"
        "\t\t\t\t\t\t\tgrip.hasLinearVelocity = false;\r\n"
        "\r\n"
        "\t\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\t\tif ( gripPose.angularVelocity ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\t\tgrip.hasAngularVelocity = true;\r\n"
        "\t\t\t\t\t\t\tgrip.angularVelocity.copy( gripPose.angularVelocity );\r\n"
        "\r\n"
        "\t\t\t\t\t\t} else {\r\n"
        "\r\n"
        "\t\t\t\t\t\t\tgrip.hasAngularVelocity = false;\r\n"
        "\r\n"
        "\t\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\t\t// grip update event if enabled\r\n"
        "\t\t\t\t\t\tif ( grip.eventsEnabled ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\t\tgrip.dispatchEvent( {\r\n"
        "\t\t\t\t\t\t\t\ttype: 'gripUpdated',\r\n"
        "\t\t\t\t\t\t\t\tdata: inputSource,\r\n"
        "\t\t\t\t\t\t\t\ttarget: this\r\n"
        "\t\t\t\t\t\t\t} );\r\n"
        "\r\n"
        "\t\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t}\r\n"
        "\r\n"
        "\t\t\tif ( targetRay !== null ) {\r\n"
        "\r\n"
        "\t\t\t\tinputPose = frame.getPose( inputSource.targetRaySpace, referenceSpace );\r\n"
        "\r\n"
        "\t\t\t\t// Some runtimes (namely Vive Cosmos with Vive OpenXR Runtime) have only grip space and ray"
        " space is equal to it\r\n"
        "\t\t\t\tif ( inputPose === null && gripPose !== null ) {\r\n"
        "\r\n"
        "\t\t\t\t\tinputPose = gripPose;\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\tif ( inputPose !== null ) {\r\n"
        "\r\n"
        "\t\t\t\t\ttargetRay.matrix.fromArray( inputPose.transform.matrix );\r\n"
        "\t\t\t\t\ttargetRay.matrix.decompose( targetRay.position, targetRay.quaternion, targetRay.scale );\r\n"
        "\t\t\t\t\ttargetRay.matrixWorldNeedsUpdate = true;\r\n"
        "\r\n"
        "\t\t\t\t\tif ( inputPose.linearVelocity ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\ttargetRay.hasLinearVelocity = true;\r\n"
        "\t\t\t\t\t\ttargetRay.linearVelocity.copy( inputPose.linearVelocity );\r\n"
        "\r\n"
        "\t\t\t\t\t} else {\r\n"
        "\r\n"
        "\t\t\t\t\t\ttargetRay.hasLinearVelocity = false;\r\n"
        "\r\n"
        "\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\tif ( inputPose.angularVelocity ) {\r\n"
        "\r\n"
        "\t\t\t\t\t\ttargetRay.hasAngularVelocity = true;\r\n"
        "\t\t\t\t\t\ttargetRay.angularVelocity.copy( inputPose.angularVelocity );\r\n"
        "\r\n"
        "\t\t\t\t\t} else {\r\n"
        "\r\n"
        "\t\t\t\t\t\ttargetRay.hasAngularVelocity = false;\r\n"
        "\r\n"
        "\t\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t\t\tthis.dispatchEvent( _moveEvent );\r\n"
        "\r\n"
        "\t\t\t\t}\r\n"
        "\r\n"
        "\t\t\t}\r\n"
        "\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( targetRay !== null ) {\r\n"
        "\r\n"
        "\t\t\ttargetRay.visible = ( inputPose !== null );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( grip !== null ) {\r\n"
        "\r\n"
        "\t\t\tgrip.visible = ( gripPose !== null );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\tif ( hand !== null ) {\r\n"
        "\r\n"
        "\t\t\thand.visible = ( handPose !== null );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn this;\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "\t/**\r\n"
        "\t * Returns a group representing the hand joint for the given input joint.\r\n"
        "\t *\r\n"
        "\t * @private\r\n"
        "\t * @param {Group} hand - The group representing the hand space.\r\n"
        "\t * @param {XRJointSpace} inputjoint - The hand joint data.\r\n"
        "\t * @return {Group} A group representing the hand joint for the given input joint.\r\n"
        "\t */\r\n"
        "\t_getHandJoint( hand, inputjoint ) {\r\n"
        "\r\n"
        "\t\tif ( hand.joints[ inputjoint.jointName ] === undefined ) {\r\n"
        "\r\n"
        "\t\t\tconst joint = new Group();\r\n"
        "\t\t\tjoint.matrixAutoUpdate = false;\r\n"
        "\t\t\tjoint.visible = false;\r\n"
        "\t\t\thand.joints[ inputjoint.jointName ] = joint;\r\n"
        "\r\n"
        "\t\t\thand.add( joint );\r\n"
        "\r\n"
        "\t\t}\r\n"
        "\r\n"
        "\t\treturn hand.joints[ inputjoint.jointName ];\r\n"
        "\r\n"
        "\t}\r\n"
        "\r\n"
        "}";
    return source;
}
} // namespace
