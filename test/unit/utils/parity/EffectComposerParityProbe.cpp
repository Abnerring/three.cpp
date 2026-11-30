#include "core/JSGlobal.h"
#include "postprocessing/EffectComposer.h"
#include "postprocessing/MaskPass.h"
#include "postprocessing/Pass.h"

#include <iostream>

namespace {
using Args = std::vector<JSValue>;

JSValue array(const Args& values) {
    auto result = JSValue::array();
    for (std::size_t i = 0; i < values.size(); ++i) result.set(JSValue(i), values[i]);
    return result;
}

JSValue call(const JSValue& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}

void append(JSValue rows, const Args& values) {
    call(rows, "push", {array(values)});
}

JSValue listener(const JSValue& rows, const JSValue& label) {
    return JSValue::function(+[](const JSValue&, const Args&, const Args& captures) -> JSValue {
        append(captures[0], {"dispose", captures[1]});
        return {};
    }, {rows, label});
}

JSValue tracePass(JSValue pass, const char* name, const JSValue& rows) {
    pass.set("setSize", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        append(captures[0], {"size", captures[1], args.at(0), args.at(1)});
        return {};
    }, {rows, name}));
    pass.set("render", JSValue::function(+[](const JSValue& self, const Args& args, const Args& captures) -> JSValue {
        append(captures[0], {"render", captures[1], self.get("renderToScreen"),
            args.at(1).get("texture").get("name"), args.at(2).get("texture").get("name"),
            args.size() > 3 ? args[3] : JSValue{}, args.size() > 4 ? args[4] : JSValue{}});
        return {};
    }, {rows, name}));
    return pass;
}
} // namespace

int main() {
    auto rows = JSValue::array();
    auto renderer = JSValue::object();
    renderer.set("getPixelRatio", JSValue::function(+[](const JSValue& self, const Args&, const Args&) {
        return self.get("ratio");
    }));
    renderer.set("getSize", JSValue::function(+[](const JSValue&, const Args& args, const Args&) {
        return call(args.at(0), "set", {10, 8});
    }));
    renderer.set("getRenderTarget", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue {
        return "caller";
    }));
    renderer.set("setRenderTarget", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        append(captures[0], {"restore", args.at(0)});
        return {};
    }, {rows}));
    auto context = JSValue::object();
    context.set("NOTEQUAL", 0x0205);
    context.set("EQUAL", 0x0202);
    renderer.set("getContext", JSValue::function(+[](const JSValue&, const Args&, const Args& captures) {
        return captures[0];
    }, {context}));
    auto stencil = JSValue::object();
    stencil.set("setFunc", JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        append(captures[0], {"stencil", args.at(0), args.at(1), args.at(2)});
        return {};
    }, {rows}));
    auto buffers = JSValue::object();
    buffers.set("stencil", stencil);
    auto state = JSValue::object();
    state.set("buffers", buffers);
    renderer.set("state", state);
    renderer.set("ratio", 1.5);

    auto composer = nativeEffectComposerConstructor().construct({renderer});
    const auto first = composer.get("renderTarget1");
    const auto second = composer.get("renderTarget2");
    append(rows, {"initial", first.get("width"), first.get("height"),
        first.get("texture").get("type"), first.get("texture").get("name"),
        second.get("texture").get("name"), composer.get("copyPass").get("material").get("blending")});
    call(first, "addEventListener", {"dispose", listener(rows, "first")});
    call(second, "addEventListener", {"dispose", listener(rows, "second")});
    tracePass(composer.get("copyPass"), "copy", rows);
    const auto mask = tracePass(nativeMaskPassConstructor().construct({nullptr, nullptr}), "mask", rows);
    const auto effect = tracePass(nativePassConstructor().construct(), "effect", rows);
    const auto clear = tracePass(nativeClearMaskPassConstructor().construct(), "clear", rows);
    const auto last = tracePass(nativePassConstructor().construct(), "last", rows);
    auto disabled = tracePass(nativePassConstructor().construct(), "disabled", rows);
    disabled.set("enabled", false);
    call(composer, "addPass", {mask});
    call(composer, "addPass", {clear});
    call(composer, "insertPass", {effect, -1});
    call(composer, "addPass", {last});
    call(composer, "addPass", {disabled});
    call(composer, "setSize", {12, 5});
    call(composer, "setPixelRatio", {2});
    call(composer, "render", {0.25});
    append(rows, {"buffers", composer.get("readBuffer").strictEquals(second), composer.get("writeBuffer").strictEquals(first)});
    call(composer, "removePass", {effect});
    composer.set("renderToScreen", false);
    auto timer = composer.get("timer");
    timer.set("getDelta", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return 0.125; }));
    call(composer, "render");
    renderer.set("ratio", 2.5);
    call(composer, "reset");
    const auto reset = composer.get("writeBuffer");
    call(reset, "addEventListener", {"dispose", listener(rows, "reset")});
    append(rows, {"reset", reset.get("width"), reset.get("height"), composer.get("passes").get("length")});
    call(composer, "dispose");
    std::cout << call(nativeGlobalBinding("JSON"), "stringify", {rows}).string() << '\n';
}
