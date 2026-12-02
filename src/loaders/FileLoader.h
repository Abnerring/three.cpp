#pragma once
#include "loaders/Loader.h"
JSValue nativeFileLoaderConstructor();

// Native port of src/loaders/FileLoader.js from the pinned three.js revision (see upstream.json).
//
// The pinned class drives fetch / Request / Response / ReadableStream / AbortController /
// ProgressEvent / DOMParser / TextDecoder, none of which exist natively. That host boundary is
// reduced to one injectable module-level function, documented in docs/HANDOFF.md item 10:
//
//   transport( request ) -> response
//   request:  { url, method, headers, credentials, signal: { aborted } }
//   response: { status, statusText, url, headers: { get(name) }, body }
//
// The transport returns the complete body as a string, Uint8Array or ArrayBuffer. Native object
// URLs are read from memory. Binary inputs produce an owned ArrayBuffer for "arraybuffer".
// String inputs currently retain their string representation for existing native consumers.
//
// Both the transport and cache hits complete synchronously. Progress subscribers share a plain
// event object for the whole body, with a byte count and the parsed X-File-Size or Content-Length.
// An invalid, non-finite length is reported as an error when constructing a subscribed event.
// Requests added during that event participate in completion. The signal is a native placeholder
// and does not cancel an active transport. HTTP status 0 succeeds without a console warning.
// Text decoding supports UTF-8. The browser-only document and blob response types raise an error.
class FileLoader : public Loader {
  public:
    explicit FileLoader(JSValue manager={});
    static JSValue prototype();
    static void setTransport(JSValue transport);
    static JSValue transport();
    JSMember mimeType{&object_,"mimeType"},responseType{&object_,"responseType"},_abortController{&object_,"_abortController"};
    FileLoader& setResponseType(JSValue value);
    FileLoader& setMimeType(JSValue value);
    FileLoader& abort() override;
    JSValue load(JSValue url={},JSValue onLoad={},JSValue onProgress={},JSValue onError={}) override;
    static constexpr const char* RESPONSE_TYPES_SUPPORTED="arraybuffer, text, json";
};
