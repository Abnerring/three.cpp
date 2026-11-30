#pragma once

#include "core/JSModuleObject.h"
#include "core/JSValue.h"

// Native port of the pinned examples/jsm/postprocessing/EffectComposer.js.
JSValue nativeEffectComposerModule();
JSValue nativeEffectComposerBinding(const std::string& name);
JSValue nativeEffectComposerConstructor();

inline constexpr JSModuleObject EffectComposerModule(nativeEffectComposerModule);

class EffectComposer {
    JSValue object_;

  public:
    explicit EffectComposer(const JSValue& renderer, const JSValue& renderTarget = {})
        : object_(nativeEffectComposerConstructor().construct({renderer, renderTarget})) {}

    JSValue object() const { return object_; }
    operator JSValue() const { return object_; }
    void swapBuffers() { object_.get("swapBuffers").call(object_); }
    void addPass(const JSValue& pass) { object_.get("addPass").call(object_, {pass}); }
    void insertPass(const JSValue& pass, const JSValue& index) { object_.get("insertPass").call(object_, {pass, index}); }
    void removePass(const JSValue& pass) { object_.get("removePass").call(object_, {pass}); }
    bool isLastEnabledPass(const JSValue& index) const {
        return object_.get("isLastEnabledPass").call(object_, {index}).toBoolean();
    }
    void render(const JSValue& deltaTime = {}) { object_.get("render").call(object_, {deltaTime}); }
    void reset(const JSValue& renderTarget = {}) { object_.get("reset").call(object_, {renderTarget}); }
    void setSize(const JSValue& width, const JSValue& height) { object_.get("setSize").call(object_, {width, height}); }
    void setPixelRatio(const JSValue& pixelRatio) { object_.get("setPixelRatio").call(object_, {pixelRatio}); }
    void dispose() { object_.get("dispose").call(object_); }
};
