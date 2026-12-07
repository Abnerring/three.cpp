#include "ControlsParityHarness.h"
#include "controls/MapControls.h"
#include "controls/OrbitControls.h"

namespace controls_parity {
namespace {
JSValue describeMap(const JSValue& control) {
    auto result = JSValue::object();
    result.set("instanceOfOrbit", control.instanceOf(nativeOrbitControlsConstructor()));
    result.set("screenSpacePanning", control.get("screenSpacePanning"));
    const auto mouseButtons = control.get("mouseButtons");
    result.set("mouseButtons", array({mouseButtons.get("LEFT"), mouseButtons.get("MIDDLE"), mouseButtons.get("RIGHT")}));
    const auto touches = control.get("touches");
    result.set("touches", array({touches.get("ONE"), touches.get("TWO")}));
    const auto panStart = control.get("_panStart");
    result.set("panStart", array({panStart.get("x"), panStart.get("y")}));
    auto panOffset = array();
    const auto offset = control.get("_panOffset");
    for (const auto* axis : {"x", "y", "z"}) {
        const auto component = offset.get(axis);
        append(panOffset, component.sameValue(JSValue(-0.0)) ? JSValue("#-0") : component);
    }
    result.set("panOffset", panOffset);
    result.set("panWorldStart", vectorComponents(control.get("_panWorldStart")));
    return result;
}

JSValue describeMapModule() {
    const auto module = nativeMapControlsModule();
    const auto ctor = nativeMapControlsConstructor();
    const auto orbit = nativeOrbitControlsConstructor();
    const auto prototype = ctor.get("prototype");
    auto result = JSValue::object();
    auto exports = array();
    for (const auto& name : module.keys()) append(exports, name);
    result.set("exports", exports);
    result.set("identicalBinding", module.get("MapControls").sameValue(ctor));
    result.set("name", ctor.get("name"));
    result.set("length", ctor.get("length"));
    result.set("constructorExtendsOrbit", ctor.getPrototype().sameValue(orbit));
    result.set("prototypeExtendsOrbit", prototype.getPrototype().sameValue(orbit.get("prototype")));
    result.set("prototypeConstructor", prototype.get("constructor").sameValue(ctor));
    auto overrides = array();
    for (const auto* name : {"_handleMouseDownPan", "_handleMouseMovePan"}) {
        const auto method = prototype.getOwnPropertyDescriptor(name);
        if (!method || !method->value) {
            append(overrides, nullptr);
            continue;
        }
        append(overrides, array({method->value->get("name"), method->value->get("length"),
                                 method->enumerable.value_or(false), method->writable.value_or(false),
                                 method->configurable.value_or(false)}));
    }
    result.set("overrides", overrides);
    return result;
}
}
}

int main(int argc, char* argv[]) {
    using namespace controls_parity;
    return runProbe({"MapControls", nativeMapControlsConstructor, describeMap, describeMapModule}, argc, argv);
}
