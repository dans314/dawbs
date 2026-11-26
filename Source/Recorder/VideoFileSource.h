#pragma once
// VideoFileSource — loops a video file as an overlay feed (the bubble).
// Decodes on its own thread at the file's frame rate and hands out BGRA
// frames (no larger than maxWidth), just like the camera does.

#include <atomic>
#include <functional>
#include <juce_core/juce_core.h>

class VideoFileSource : private juce::Thread {
public:
  using FrameCallback = std::function<void(const uint8_t *bgra, int stride, int w, int h)>;

  VideoFileSource() : juce::Thread("DawBS Video Overlay") {}
  ~VideoFileSource() override { stop(); }

  /** Starts (or keeps) playing `file`; returns false if it can't be opened. */
  bool start(const juce::File &file, int maxWidth, FrameCallback cb);
  void stop();
  bool isPlaying() const noexcept { return isThreadRunning(); }
  const juce::File &getFile() const noexcept { return current; }

  /** Tests: decode the first frame synchronously. */
  static bool probeFirstFrame(const juce::File &file, int maxWidth, int &w, int &h);

private:
  void run() override;
  juce::File current;
  int maxW = 1280;
  FrameCallback callback;
};
