#pragma once
// EffectsEngine — audio-synced visualizer for the recorder.
//
// The audio pump pushes the DAW audio (with host-clock times) in; for every
// video frame the muxer lets the engine draw the visualizer using the audio
// at that frame's exact time, so it lands on the beat in the finished video.

#include "Effects.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <mutex>

class EffectsEngine {
public:
  struct Config {
    dawcast::VisualizerSettings visualizer;
    dawcast::ReactiveFx fx;
    double sampleRate = 48000.0;
  };

  void configure(const Config &cfg);
  bool needsFrames() const noexcept { return config.visualizer.style != 0; }
  bool needsAudio() const noexcept { return config.visualizer.style != 0 || config.fx.any(); }

  /** Video thread: what the music is doing at this frame (kick, drop, bass, hits). */
  dawcast::ReactiveFrame reactiveAt(double hostSeconds);

  /** Audio pump thread: a chunk whose first sample plays at `hostSeconds`. */
  void pushAudio(const juce::AudioBuffer<float> &chunk, double hostSeconds);

  /** Video thread, once per frame. */
  void draw(uint8_t *canvas, int stride, int w, int h, double hostSeconds);

private:
  void analyseAt(double hostSeconds);

  Config config;
  std::mutex audioLock;
  std::vector<float> ring, sideRing; // mono + side (L-R)/2, ~2 s
  size_t writePos = 0;
  double lastSampleTime = -1.0; // host time just after the newest sample
  std::vector<float> window, sideWindow;

  dawcast::AudioVisualizer vis;
  double analysedAt = -1.0;
};
