#pragma once
#include "loaders/Loader.h"

JSValue nativeMaterialXLoaderConstructor();

class MaterialXLoader : public Loader {
  public:
    static constexpr const char* kTypeName = "MaterialXLoader";
    static constexpr const char* kResponseType = "arraybuffer";
    enum class DisposeEffect { Nothing, RanAndForgot };
    static std::string resourcePath(const std::string& loaderPath, const std::string& url);
    static constexpr DisposeEffect disposeEffect(bool hasDisposer) {
        return hasDisposer ? DisposeEffect::RanAndForgot : DisposeEffect::Nothing;
    }
    static constexpr bool reportsStart() { return true; }
    static constexpr int managerCallsOnFailure() { return 2; }
    static constexpr bool errorBeforeEnd() { return true; }

    explicit MaterialXLoader(JSValue manager = {});
    MaterialXLoader& dispose();
    JSValue parse(JSValue text = {}) override;
    JSValue parse(JSValue text, JSValue options);
    JSValue parseBuffer(JSValue data, JSValue url = {}, JSValue options = {});
    JSValue load(JSValue url = {}, JSValue onLoad = {}, JSValue onProgress = {},
                 JSValue onError = {}) override;
    JSValue load(JSValue url, JSValue onLoad, JSValue onProgress, JSValue onError, JSValue options);
    JSValue loadAsync(JSValue url, JSValue onProgress = {}, JSValue options = {});
};
