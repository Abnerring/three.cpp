#pragma once
#include "core/JSValue.h"
#include "loaders/Loader.h"
JSValue nativeImageLoaderConstructor();

// Port of src/loaders/ImageLoader.js at the pinned revision (see upstream.json).
//
// The default host decodes PNG and JPEG from files, data URIs, native object URLs or a FileLoader
// transport. An optional module-level decoder overrides it and receives
// {url, crossOrigin} and returns {width, height, data} where data is RGBA8 bytes, or throws.
// Native object URLs also provide the encoded bytes in request.bytes. An
// image record is the JS object {width, height, data, complete:true}, which is what the cache holds
// and what callbacks receive.
//
// Everything else transcribes the pinned loader: the `image:` cache key, the hit path that either
// calls back immediately from a complete record or queues the callbacks against one still loading,
// the duplicate-request map keyed by url, the itemStart/itemEnd/itemError ordering, and the rule
// that crossOrigin is only set for urls that are not data URIs. onProgress is unsupported upstream
// and is not consulted here either.
//
// Other image formats may be provided through setDecoder().
class ImageLoader : public Loader {
  public:
    explicit ImageLoader(JSValue manager={});
    static ImageLoader fromObject(JSValue value){return ImageLoader(std::move(value),Existing{});}
    static JSValue prototype();
    static void setDecoder(JSValue decoder);
    static JSValue decoder();
    // Returns the image record. Synchronous, like the other loaders in this port: an injected decoder
    // answers immediately where the browser would fire a load event later.
    JSValue load(JSValue url={},JSValue onLoad={},JSValue onProgress={},JSValue onError={});
  private:
    ImageLoader(JSValue value,Existing):Loader(std::move(value),Existing{}) {}
};
