#pragma once
// EffectsEngine — audio-synced layers for the recorder.
//
// The audio pump pushes the DAW audio (with host-clock times) in; for every
// video frame the muxer asks for the zoom-punch factor and lets the engine
// draw the visualizer and live badges, using the audio at that frame's exact
// time, so visuals land on the beat in the finished video.

#include "../Caption.h"
#include "Effects.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <mutex>

class AudioReceiver;

class EffectsEngine {
public:
  struct Config {
    dawcast::VisualizerSettings visualizer;
    dawcast::PunchSettings punch;
    bool bpmBadge = false;
    juce::String customBadge; // e.g. "F# MIN"
    double sampleRate = 48000.0;
  };

  void configure(const Config &cfg, const AudioReceiver *transport);
  bool needsFrames() const noexcept;
  bool needsPunch() const noexcept { return config.punch.mode != 0; }

  /** Audio pump thread: a chunk whose first sample plays at `hostSeconds`. */
  void pushAudio(const juce::AudioBuffer<float> &chunk, double hostSeconds);

  /** Video thread, once per frame, before drawing. */
  double zoomAt(double hostSeconds);
  void draw(uint8_t *canvas, int stride, int w, int h, double hostSeconds);

private:
  void analyseAt(double hostSeconds);
  juce::String currentBadgeText(double hostSeconds) const;

  Config config;
  const AudioReceiver *transport = nullptr;

  std::mutex audioLock;
  std::vector<float> ring; // mono, ~2 s
  size_t writePos = 0;
  double lastSampleTime = -1.0; // host time just after the newest sample
  std::vector<float> window;

  dawcast::AudioVisualizer vis;
  double analysedAt = -1.0, lastKickTime = -1e9;

  juce::String badgeText;
  int badgeW = 0, badgeH = 0;
  std::shared_ptr<dawcast::Overlay> badgeOverlay;
};
