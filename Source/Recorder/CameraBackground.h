#pragma once
// CameraBackground — EXTRA > CAMERA BG: blur, remove or replace what's behind
// you in the camera, using Apple's person segmentation (Vision, macOS 12+).
//
// Runs on the camera queue, once per camera frame, before the frame is used
// for the bubble and the preview. "Remove" gives a frame with (premultiplied)
// alpha: the screen shows through where the background was.

#include <CoreVideo/CoreVideo.h>
#include <juce_core/juce_core.h>
#include <memory>

class CameraBackground {
public:
  enum Mode { kOff = 0, kBlur = 1, kRemove = 2, kReplace = 3 };

  CameraBackground();
  ~CameraBackground();

  /** Any thread. `argb`: Replace colour; `imagePath`: Replace image (wins if it loads). */
  void configure(int mode, juce::uint32 argb, const juce::String &imagePath);
  int mode() const noexcept;

  /** Camera queue. Returns the processed frame (BGRA, same size, retained:
   *  the caller releases it), or nullptr when off / on failure (use `in`). */
  CVPixelBufferRef process(CVPixelBufferRef in);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CameraBackground)
};
