#include "EffectsEngine.h"

void EffectsEngine::configure(const Config &cfg) {
  config = cfg;
  vis = dawcast::AudioVisualizer(); // fresh state (hit count, sparks) for every take
  vis.configure(cfg.visualizer, cfg.sampleRate);
  std::lock_guard<std::mutex> lk(audioLock);
  ring.assign((size_t)juce::jmax(8192.0, cfg.sampleRate * 2.0), 0.0f);
  sideRing.assign(ring.size(), 0.0f);
  writePos = 0;
  lastSampleTime = -1.0;
  window.assign(dawcast::AudioVisualizer::kFft, 0.0f);
  sideWindow.assign(window.size(), 0.0f);
  analysedAt = -1.0;
}

void EffectsEngine::pushAudio(const juce::AudioBuffer<float> &chunk, double hostSeconds) {
  if (!needsAudio())
    return; // nothing needs the audio
  std::lock_guard<std::mutex> lk(audioLock);
  if (ring.empty())
    return;
  const int n = chunk.getNumSamples(), chans = chunk.getNumChannels();
  for (int i = 0; i < n; ++i) {
    float v = 0.0f;
    for (int c = 0; c < chans; ++c)
      v += chunk.getSample(c, i);
    ring[writePos] = chans > 0 ? v / (float)chans : 0.0f;
    sideRing[writePos] = chans > 1 ? 0.5f * (chunk.getSample(0, i) - chunk.getSample(1, i)) : 0.0f;
    writePos = (writePos + 1) % ring.size();
  }
  lastSampleTime = hostSeconds + n / config.sampleRate;
}

void EffectsEngine::analyseAt(double t) {
  if (std::abs(t - analysedAt) < 1e-6)
    return;
  const double dt = analysedAt < 0 ? 1.0 / 60.0 : juce::jlimit(0.001, 0.2, t - analysedAt);
  analysedAt = t;
  {
    std::lock_guard<std::mutex> lk(audioLock);
    if (lastSampleTime < 0.0 || ring.empty())
      return;
    // The window ends at the frame's time (or the newest audio if the frame
    // is a little ahead of the audio pump).
    const auto back = (size_t)juce::jmax(0.0, (lastSampleTime - t) * config.sampleRate);
    const size_t n = window.size(), len = ring.size();
    if (back + n > len)
      return;
    const size_t end = (writePos + len - back) % len;
    for (size_t i = 0; i < n; ++i) {
      window[i] = ring[(end + len - n + i) % len];
      sideWindow[i] = sideRing[(end + len - n + i) % len];
    }
  }
  vis.analyse(window.data(), (int)window.size(), dt, sideWindow.data());
}

dawcast::ReactiveFrame EffectsEngine::reactiveAt(double t) {
  analyseAt(t);
  return vis.reactive();
}

void EffectsEngine::draw(uint8_t *canvas, int stride, int w, int h, double t) {
  if (!needsFrames())
    return;
  analyseAt(t);
  vis.render(canvas, stride, w, h);
}
