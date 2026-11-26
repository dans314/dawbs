#pragma once
// CameraRecorder — webcam / capture-card input via AVFoundation.
//
// Delivers BGRA frames with host-clock timestamps (same clock as
// ScreenCaptureKit), so camera video lines up with the DAW audio exactly like
// screen video does. One instance serves both uses of the camera at once:
// as the main recording source and as the picture-in-picture bubble.

#include <CoreMedia/CoreMedia.h>
#include <functional>
#include <juce_core/juce_core.h>
#include <string>
#include <vector>

struct CameraDeviceInfo {
  std::string uniqueID;
  std::string name;
};

class CameraRecorder {
public:
  using FrameCallback =
      std::function<void(CMSampleBufferRef sampleBuffer, double timestampSeconds)>;
  using ErrorCallback = std::function<void(const juce::String &reason)>;

  CameraRecorder();
  ~CameraRecorder();

  void setFrameCallback(FrameCallback cb);
  void setErrorCallback(ErrorCallback cb);

  /** Starts the device (empty id = system default camera). Asks for camera
   *  permission the first time. Asynchronous; errors go to ErrorCallback. */
  void start(const std::string &uniqueID);
  void stop();
  bool isRunning() const noexcept;
  std::string currentDevice() const;

  /** Cameras and capture devices currently connected. */
  static std::vector<CameraDeviceInfo> listDevices();

private:
  struct Impl;
  std::unique_ptr<Impl> impl;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CameraRecorder)
};
