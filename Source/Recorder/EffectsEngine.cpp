#include "EffectsEngine.h"
#include "AudioReceiver.h"
#include <cstring>

void EffectsEngine::configure(const Config &cfg, const AudioReceiver *tr) {
  config = cfg;
  transport = tr;
  vis.configure(cfg.visualizer, cfg.sampleRate);
  std::lock_guard<std::mutex> lk(audioLock);
  ring.assign((size_t)juce::jmax(8192.0, cfg.sampleRate * 2.0), 0.0f);
  writePos = 0;
  lastSampleTime = -1.0;
  window.assign(dawcast::AudioVisualizer::kFft, 0.0f);
  analysedAt = -1.0;
  lastKickTime = -1e9;
  badgeText = {};
  badgeOverlay.reset();
}

bool EffectsEngine::needsFrames() const noexcept {
  return config.visualizer.style != 0 || config.bpmBadge ||
         config.customBadge.trim().isNotEmpty();
}

void EffectsEngine::pushAudio(const juce::AudioBuffer<float> &chunk, double hostSeconds) {
  if (config.visualizer.style == 0 && config.punch.mode != 1)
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
    for (size_t i = 0; i < n; ++i)
      window[i] = ring[(end + len - n + i) % len];
  }
  vis.analyse(window.data(), (int)window.size(), dt);
  if (vis.kickDetected())
    lastKickTime = t;
}

double EffectsEngine::zoomAt(double t) {
  if (config.punch.mode == 0)
    return 1.0;
  analyseAt(t);
  double since = t - lastKickTime;
  if (config.punch.mode >= 2 && transport != nullptr) {
    double bpm = 0, beat = 0;
    int bpb = 4;
    if (transport->transportAt(t, bpm, beat, bpb)) {
      const double unit = config.punch.mode == 3 ? juce::jmax(1, bpb) : 1;
      const double phase = beat / unit - std::floor(beat / unit); // 0..1 within beat/bar
      since = phase * unit * 60.0 / bpm;
    }
  }
  return dawcast::punchZoom(since, config.punch.amount);
}

juce::String EffectsEngine::currentBadgeText(double t) const {
  juce::StringArray parts;
  if (config.bpmBadge && transport != nullptr) {
    double bpm = 0, beat = 0;
    int bpb = 4;
    if (transport->transportAt(t, bpm, beat, bpb))
      parts.add(juce::String(juce::roundToInt(bpm)) + " BPM");
  }
  if (config.customBadge.trim().isNotEmpty())
    parts.add(config.customBadge.trim().toUpperCase());
  return parts.joinIntoString("|");
}

void EffectsEngine::draw(uint8_t *canvas, int stride, int w, int h, double t) {
  if (config.visualizer.style != 0) {
    analyseAt(t);
    vis.render(canvas, stride, w, h);
  }

  // Badges: re-rendered only when the text (e.g. tempo) changes.
  const juce::String text = currentBadgeText(t);
  if (text.isEmpty())
    return;
  if (text != badgeText || w != badgeW || h != badgeH || !badgeOverlay) {
    badgeText = text;
    badgeW = w;
    badgeH = h;
    juce::Image img(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    {
      juce::Graphics g(img);
      dawcast::drawBadges(g, {0.0f, 0.0f, (float)w, (float)h}, w, h,
                          juce::StringArray::fromTokens(text, "|", ""));
    }
    auto ov = std::make_shared<dawcast::Overlay>();
    ov->width = w;
    ov->height = h;
    ov->bgra.resize((size_t)w * (size_t)h * 4);
    const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < h; ++y)
      std::memcpy(ov->bgra.data() + (size_t)y * (size_t)w * 4, bd.getLinePointer(y),
                  (size_t)w * 4);
    ov->computeBounds();
    badgeOverlay = ov;
  }
  dawcast::blendOverlay(canvas, stride, *badgeOverlay);
}
