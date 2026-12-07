#pragma once
#include "core/JSValue.h"
#include "loaders/Loader.h"
#include "textures/DataTexture.h"
#include <memory>

// Port of src/loaders/DataTextureLoader.js at the pinned revision (see upstream.json).
//
// This is the base class for the format loaders: it loads the bytes with FileLoader under the
// arraybuffer response type, hands them to parse - which a subclass provides - and applies the returned
// texData record to a DataTexture. The base's own parse has nothing to do and fails loudly, exactly as
// upstream's abstract hook never returns anything useful on its own.
//
// The public DataTexture keeps the parser's image and mipmap objects. The typed applyTexData overload
// converts image records to TextureImage descriptors that share the parser's pixel storage.
class DataTextureLoader : public Loader {
  public:
    explicit DataTextureLoader(JSValue manager={});
    DataTextureLoader(const DataTextureLoader& other) : Loader(other) {}
    DataTextureLoader& operator=(const DataTextureLoader& other) {
        Loader::operator=(other);
        return *this;
    }
    static DataTextureLoader fromObject(JSValue value){return DataTextureLoader(std::move(value),Existing{});}
    static JSValue prototype();
    JSValue load(JSValue url={},JSValue onLoad={},JSValue onProgress={},JSValue onError={});
    JSValue createDataTexture(JSValue buffer);
    // Subclass hook. The base refuses, because upstream's parse is abstract.
    virtual JSValue parse(JSValue buffer);
    void applyTexData(const std::shared_ptr<DataTexture>& texture, JSValue texData);
  protected:
    DataTextureLoader(JSValue value,Existing):Loader(std::move(value),Existing{}) {}
  private:
    friend class MaterialLoader;
    static std::shared_ptr<Texture> numericTexture(JSValue texture);
    // A queued FileLoader callback may outlive a stack-allocated loader facade.
    std::shared_ptr<int> lifetime_ = std::make_shared<int>();
};
