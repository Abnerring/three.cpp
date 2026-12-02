#include "core/JSGlobal.h"
#include "renderers/common/Animation.h"

#include <iostream>
#include <string>

namespace {
using Args = std::vector<JSValue>;
JSValue call(const JSValue& object, const char* name, const Args& args = {}) {
    return object.get(name).call(object, args);
}
void append(JSValue array, const JSValue& value) { array.set(array.length(), value); }
void record(JSValue trace, const Args& values) {
    auto entry = JSValue::array();
    for (const auto& value : values) append(entry, value);
    append(trace, entry);
}
JSValue context(const JSValue& trace, const char* name) {
    auto ctx = JSValue::object();
    ctx.set("name", name);
    ctx.set("callbacks", JSValue::array());
    ctx.set("requestAnimationFrame", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        auto callbacks = self.get("callbacks");
        const auto index = callbacks.length();
        const auto previous = callbacks.get("0");
        append(callbacks, args[0]);
        record(captures[0], {"request", self.get("name"), index, args[0].strictEquals(previous)});
        return index + 1;
    }, {trace}));
    ctx.set("cancelAnimationFrame", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        record(captures[0], {"cancel", self.get("name"), args[0]});
        return {};
    }, {trace}));
    return ctx;
}

JSValue run() {
    auto result = JSValue::object(), trace = JSValue::array();
    auto renderer = JSValue::object(), nodes = JSValue::object(), info = JSValue::object();
    auto inspector = JSValue::object(), frame = JSValue::object();
    renderer.set("_inspector", inspector);
    nodes.set("nodeFrame", frame);
    inspector.set("isRunning", false);
    info.set("autoReset", true);
    for (const char* method : {"finish", "begin"}) {
        inspector.set(method, JSValue::function(+[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
            auto self = receiver;
            self.set("isRunning", captures[1].strictEquals("begin"));
            record(captures[0], {captures[1], self.strictEquals(captures[2])});
            return {};
        }, {trace, method, inspector}));
    }
    info.set("reset", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        record(captures[0], {"reset", self.strictEquals(captures[1])});
        return {};
    }, {trace, info}));
    frame.set("frameId", 10);
    frame.set("update", JSValue::function(+[](const JSValue& receiver, const Args&, const Args& captures) -> JSValue {
        auto self = receiver;
        self.set("frameId", self.get("frameId").toNumber() + 1);
        record(captures[0], {"update", self.get("frameId")});
        return {};
    }, {trace}));
    const auto ctor = nativeAnimationConstructor();
    auto animation = ctor.construct({renderer, nodes, info});
    auto keys = JSValue::array();
    for (const auto& key : animation.keys()) append(keys, key);
    result.set("keys", keys);
    result.set("defaultContext", call(animation, "getContext"));
    result.set("defaultLoop", call(animation, "getAnimationLoop"));
    result.set("defaultId", animation.get("_requestId"));
    auto first = context(trace, "A"), second = context(trace, "B");
    nativeGlobalObject().set("self", second);
    result.set("hostContext", ctor.construct().get("_context").strictEquals(second));
    try { call(animation, "start"); } catch (const JSTypeError&) { record(trace, {"missing context", "TypeError"}); }
    auto loop = JSValue::function(+[](const JSValue& receiver, const Args& args, const Args& captures) -> JSValue {
        record(captures[0], {"loop", receiver.strictEquals(captures[1]), args.at(0), args.at(1), receiver.get("info").get("frame")});
        if (args[0].strictEquals(12)) call(receiver, "stop");
        return {};
    }, {trace, animation});
    call(animation, "setAnimationLoop", {loop});
    call(animation, "setContext", {first});
    record(trace, {"getters", call(animation, "getAnimationLoop").strictEquals(loop), call(animation, "getContext").strictEquals(first)});
    call(animation, "start");
    const auto initial = first.get("callbacks").get("0");
    result.set("updateSource", call(initial, "toString"));
    info.set("autoReset", 1);
    initial.call(second, {12, "xr"});
    record(trace, {"stopped", animation.get("_requestId")});
    call(animation, "setContext", {second});
    call(animation, "setAnimationLoop", {nullptr});
    call(animation, "start");
    initial.call({}, {17, "old callback"});
    call(animation, "dispose");
    call(animation, "stop");
    animation.set("stop", JSValue::function(+[](const JSValue& self, const Args&, const Args& captures) -> JSValue {
        record(captures[0], {"override", self.strictEquals(captures[1])});
        return {};
    }, {trace, animation}));
    call(animation, "setAnimationLoop", {loop});
    call(animation, "dispose");
    record(trace, {"disposed", call(animation, "getAnimationLoop"), animation.get("_requestId")});
    result.set("trace", trace);
    return result;
}
}

int main() {
    try { std::cout << run().toJSON()->dump() << '\n'; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
