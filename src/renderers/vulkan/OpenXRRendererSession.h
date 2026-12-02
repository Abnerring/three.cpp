#pragma once

#include "renderers/vulkan/OpenXRProjection.h"
#include <string>

class Renderer;

// Connect a host-owned OpenXR projection swapchain to the modern renderer's
// setSession() and setAnimationLoop(). Use on the renderer's thread.
class OpenXRRendererSession {
  public:
    // referenceSpaceType names the space used in config.space, for example
    // "local-floor" for a floor-level origin. timeOrigin is the value of the
    // OpenXR clock at the origin of the application's performance timeline.
    OpenXRRendererSession(const JSValue& rendererDevice, const OpenXRProjectionConfig& config,
                          std::string referenceSpaceType, XrTime timeOrigin);
    ~OpenXRRendererSession();
    OpenXRRendererSession(const OpenXRRendererSession&) = delete;
    OpenXRRendererSession& operator=(const OpenXRRendererSession&) = delete;

    JSValue object() const;
    // Set xr.enabled on the renderer as usual, and await the returned promise
    // before pumping frames. Each adapter represents one session.
    JSValue start(Renderer& renderer);
    XrResult renderFrame(XrDuration imageWait = XR_INFINITE_DURATION);
    // Dispatch the session end event and restore the renderer's frame source.
    // The host owns the OpenXR session state machine and xrEndSession call.
    void end();

  private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
