// Built-in webcam hand tracking (macOS): AVFoundation capture + Apple's Vision hand-pose
// detector, running inside the plug-in. No JUCE or Cocoa types in this header.
#pragma once

#include "Shared.h"

#include <memory>
#include <string>

namespace drift
{
class CameraTracker
{
public:
    enum class State { off, starting, running, denied, noCamera, failed };

    explicit CameraTracker (HandHub& hub);
    ~CameraTracker();

    /** Asks macOS for camera access if needed (the prompt names the host application). */
    void start();
    void stop();
    State getState() const;
    std::string getStatusText() const;

    /** Latest downscaled frame for the editor to draw (unmirrored, 0xAARRGGBB). */
    CameraPreview& preview();

private:
    struct Impl;
    std::shared_ptr<Impl> impl;
};
} // namespace drift
