#pragma once
// Effects.h — per-frame "quick edit" effects drawn straight into the BGRA
// output canvas: audio visualizer (bars / wave / pulse), kick detection,
// zoom punches, fades, split layout, overlay opacity.
//
// Pure C++ (no JUCE / FFmpeg) so it is shared by the recorder (video) and
// the plugin (live preview), and unit-testable.

#include "Compositor.h"
#include "../ReactiveFx.h"
#include <array>
#include <complex>
#include <vector>

namespace dawcast {

// ─── Canvas helpers ─────────────────────────────────────────────

/** Multiply RGB by `factor` (0..1) — fade to black. */
inline void fadeCanvas(uint8_t *canvas, int stride, int w, int h, float factor) {
  if (factor >= 0.999f)
    return;
  const int f = static_cast<int>(std::lround(std::clamp(factor, 0.0f, 1.0f) * 256.0f));
  for (int y = 0; y < h; ++y) {
    uint8_t *p = canvas + static_cast<size_t>(y) * static_cast<size_t>(stride);
    for (int x = 0; x < w; ++x, p += 4) {
      p[0] = static_cast<uint8_t>((p[0] * f) >> 8);
      p[1] = static_cast<uint8_t>((p[1] * f) >> 8);
      p[2] = static_cast<uint8_t>((p[2] * f) >> 8);
    }
  }
}

/** Premultiplied overlay blended at an extra global opacity (title cards). */
inline void blendOverlayAlpha(uint8_t *canvas, int canvasStride, const Overlay &ov,
                              float alpha) {
  if (ov.empty() || alpha <= 0.0f)
    return;
  if (alpha >= 0.999f) {
    blendOverlay(canvas, canvasStride, ov);
    return;
  }
  const unsigned g = static_cast<unsigned>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
  for (int y = ov.firstRow; y <= ov.lastRow; ++y) {
    const uint8_t *src = ov.bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(ov.width) * 4;
    uint8_t *dst = canvas + static_cast<size_t>(y + ov.originY) * static_cast<size_t>(canvasStride);
    for (int x = 0; x < ov.width; ++x, src += 4, dst += 4) {
      const unsigned a = (src[3] * g + 127) / 255;
      if (a == 0)
        continue;
      const unsigned inv = 255 - a;
      for (int c = 0; c < 3; ++c)
        dst[c] = static_cast<uint8_t>(
            std::min(255u, (src[c] * g + 127) / 255 + (dst[c] * inv + 127) / 255));
    }
  }
}

/** Alpha-blend a solid colour rectangle (clipped to the canvas). */
inline void fillRectBlend(uint8_t *canvas, int stride, int cw, int ch, int x, int y,
                          int w, int h, const uint8_t bgr[3], float alpha) {
  const int x0 = std::max(0, x), y0 = std::max(0, y);
  const int x1 = std::min(cw, x + w), y1 = std::min(ch, y + h);
  if (x1 <= x0 || y1 <= y0 || alpha <= 0.0f)
    return;
  const int a = static_cast<int>(std::lround(std::clamp(alpha, 0.0f, 1.0f) * 256.0f));
  for (int yy = y0; yy < y1; ++yy) {
    uint8_t *p = canvas + static_cast<size_t>(yy) * static_cast<size_t>(stride) +
                 static_cast<size_t>(x0) * 4;
    for (int xx = x0; xx < x1; ++xx, p += 4)
      for (int c = 0; c < 3; ++c)
        p[c] = static_cast<uint8_t>(p[c] + (((bgr[c] - p[c]) * a) >> 8));
  }
}

// ─── Layout ─────────────────────────────────────────────────────

// ─── Audio analysis + visualizer ────────────────────────────────

enum VisStyle {
  kVisOff = 0, kVisBars, kVisWave, kVisPulse, kVisFerro, kVisRing, kVisMirror, kVisSpectro,
  // added later: keep the numbers above stable (saved sessions store them)
  kVisScope,   ///< vectorscope: the stereo picture (L/R) as a glowing cloud
  kVisTerrain, ///< 3D spectrum terrain: the spectrogram as scrolling mountains
  kVisVinyl,   ///< circular waveform wrapped round a spinning record
  kVisGlow,    ///< frame-edge glow coloured by the sound (bass red, mids teal, highs white)
  kNumVisStyles
};


/** What the music is doing at one video frame. */
struct ReactiveFrame {
  float kick = 0.0f;  ///< 1 on a kick, decays in ~0.2 s
  float drop = 0.0f;  ///< 1 when the track drops (quiet -> loud), decays in ~0.7 s
  float bass = 0.0f;  ///< smoothed low end 0..1
  float level = 0.0f; ///< smoothed loudness 0..1
  int hits = 0;       ///< onsets since the take started
};

struct VisualizerSettings {
  int style = 0;           ///< VisStyle
  int position = 0;        ///< 0 bottom, 1 middle, 2 top
  uint32_t colour = 0xffa7d8d4; ///< ARGB
  float size = 1.0f;       ///< height multiplier
  float customY = -1.0f;   ///< dragged position: centre as a fraction of height (< 0 = preset)
};

/** Pulse lights the whole frame edge: it has no band to place or drag. */
inline bool visHasArea(int style) { return style != kVisOff && style != kVisPulse && style != kVisGlow; }

/** Where the visualizer band sits (top + height in pixels) on a w x h canvas. */
inline void visualizerArea(const VisualizerSettings &s, int w, int h, int &top, int &areaH) {
  const bool tall = h > w * 3 / 2;
  const float size = std::clamp(s.size, 0.4f, 2.0f);
  const bool round = s.style == kVisFerro || s.style == kVisRing || s.style == kVisScope ||
                     s.style == kVisVinyl; // needs a squarer box
  const double tallMul = s.style == kVisSpectro ? 1.8 : s.style == kVisTerrain ? 2.3 : 1.0;
  areaH = round ? static_cast<int>(std::lround(std::min(w * (tall ? 0.62 : 0.34), h * (tall ? 0.3 : 0.42)) * size))
                : static_cast<int>(std::lround(h * (tall ? 0.09 : 0.14) * size * tallMul));
  areaH = std::min(areaH, h);
  if (s.customY >= 0.0f)
    top = std::clamp(static_cast<int>(std::lround(s.customY * h)) - areaH / 2, 0, std::max(0, h - areaH));
  else if (s.position == 2)
    top = static_cast<int>(std::lround(h * (tall ? 0.24 : 0.06)));
  else if (s.position == 1)
    top = (h - areaH) / 2;
  else // bottom, above TikTok / Reels caption area on tall formats
    top = std::max(0, static_cast<int>(std::lround(h * (tall ? 0.74 : 0.94))) - areaH);
}

class AudioVisualizer {
public:
  static constexpr int kFft = 2048;
  static constexpr int kBands = 32;
  static constexpr int kSpikes = 21; ///< ferrofluid spikes across the dome

  void configure(const VisualizerSettings &s, double sr) {
    settings = s;
    sampleRate = sr > 0 ? sr : 48000.0;
    window.resize(kFft);
    for (int i = 0; i < kFft; ++i)
      window[static_cast<size_t>(i)] =
          0.5f - 0.5f * std::cos(2.0f * 3.14159265f * static_cast<float>(i) / (kFft - 1));
  }

  const VisualizerSettings &getSettings() const { return settings; }

  /** Feed the most recent `n` mono samples (latest last), once per frame. */
  void analyse(const float *mono, int n, double frameSeconds = 1.0 / 60.0, const float *side = nullptr) {
    if (n <= 0 || mono == nullptr)
      return;
    // Vectorscope points: the last kScope (mid, side) pairs. No side = mono = a vertical line.
    for (int i = 0; i < kScope; ++i) {
      const int idx = std::clamp(n - kScope + i, 0, n - 1);
      scopeMid[static_cast<size_t>(i)] = mono[idx];
      scopeSide[static_cast<size_t>(i)] = side != nullptr ? side[idx] : 0.0f;
    }
    frameSeconds = std::clamp(frameSeconds, 0.001, 0.2);
    // Waveform snapshot (last ~43 ms)
    const int waveN = std::min(n, 1024);
    for (int i = 0; i < kWave; ++i) {
      const int idx = n - waveN + (i * waveN) / kWave;
      wave[static_cast<size_t>(i)] = mono[std::clamp(idx, 0, n - 1)];
    }
    // Loudness (last ~20 ms RMS) -> 0..1 over a -48..-6 dBFS range.
    {
      const int m = std::min(n, 1024);
      double sum = 0.0;
      for (int i = n - m; i < n; ++i)
        sum += static_cast<double>(mono[i]) * mono[i];
      const float db = 10.0f * std::log10(static_cast<float>(sum / std::max(1, m)) + 1e-12f);
      const float norm = std::clamp((db + 48.0f) / 42.0f, 0.0f, 1.0f);
      const float att = 1.0f - static_cast<float>(std::pow(0.001, frameSeconds));  // fast up
      const float rel = 1.0f - static_cast<float>(std::pow(0.15, frameSeconds));   // slower down
      level += (norm - level) * (norm > level ? att : rel);
    }
    // Spectrum
    std::vector<std::complex<float>> buf(kFft);
    for (int i = 0; i < kFft; ++i) {
      const int idx = n - kFft + i;
      const float v = idx >= 0 ? mono[idx] : 0.0f;
      buf[static_cast<size_t>(i)] = {v * window[static_cast<size_t>(i)], 0.0f};
    }
    fft(buf);
    const double binHz = sampleRate / kFft;
    const double lo = 40.0, hi = std::min(16000.0, sampleRate * 0.45);
    const float release = static_cast<float>(std::pow(0.08, frameSeconds)); // ~fast decay
    float lowEnergy = 0.0f, flux = 0.0f;
    for (int b = 0; b < kBands; ++b) {
      const double f0 = lo * std::pow(hi / lo, static_cast<double>(b) / kBands);
      const double f1 = lo * std::pow(hi / lo, static_cast<double>(b + 1) / kBands);
      int k0 = std::max(1, static_cast<int>(f0 / binHz));
      int k1 = std::max(k0 + 1, static_cast<int>(f1 / binHz));
      k1 = std::min(k1, kFft / 2);
      float peak = 0.0f;
      for (int k = k0; k < k1; ++k)
        peak = std::max(peak, std::abs(buf[static_cast<size_t>(k)]));
      const float db = 20.0f * std::log10(std::max(peak / (kFft * 0.25f), 1e-6f));
      const float norm = std::clamp((db + 66.0f) / 60.0f, 0.0f, 1.0f);
      auto &band = bands[static_cast<size_t>(b)];
      flux += std::max(0.0f, norm - raw[static_cast<size_t>(b)]);
      raw[static_cast<size_t>(b)] = norm;
      band = std::max(norm, band * release);
      if (f1 <= 160.0)
        lowEnergy += peak;
    }
    // Kick detection: low-band energy jumping well above its running average.
    const bool rising = lowEnergy > lowAverage * 1.45f + 1e-3f && lowEnergy > 0.02f * kFft;
    sinceKick += frameSeconds;
    sinceHit += frameSeconds;
    kickNow = rising && sinceKick > 0.12;
    if (kickNow)
      sinceKick = 0.0;
    lowAverage = lowAverage * 0.9f + lowEnergy * 0.1f;
    // Onsets of any kind (a synth stab, a snare...), not just kicks: spectral
    // flux well above its running average.
    const bool onset = (flux > fluxAverage * 2.2f + 0.45f && sinceHit > 0.16) || kickNow;
    fluxAverage = fluxAverage * 0.85f + flux * 0.15f;
    if (onset) {
      sinceHit = 0.0;
      hit = 1.0f;
    } else {
      hit *= static_cast<float>(std::pow(0.015, frameSeconds));
    }
    pulse = std::max(hit, kickNow ? 1.0f : pulse * static_cast<float>(std::pow(0.02, frameSeconds)));
    if (onset)
      ++hitCount;
    kickEnv = kickNow ? 1.0f : kickEnv * static_cast<float>(std::pow(0.004, frameSeconds));
    { // bass: average of the lowest bands, smoothed
      float b = 0.0f;
      for (int i = 0; i < 6; ++i)
        b += raw[static_cast<size_t>(i)];
      b /= 6.0f;
      bass += (b - bass) * (1.0f - static_cast<float>(std::pow(b > bass ? 0.002 : 0.08, frameSeconds)));
    }
    { // drop: loudness jumps well above where it has been for the last few seconds
      slowLevel += (level - slowLevel) * (1.0f - static_cast<float>(std::pow(0.6, frameSeconds)));
      sinceDrop += frameSeconds;
      if (level - slowLevel > 0.28f && level > 0.55f && sinceDrop > 4.0) {
        dropEnv = 1.0f;
        sinceDrop = 0.0;
        slowLevel = level;
      } else {
        dropEnv *= static_cast<float>(std::pow(0.015, frameSeconds));
      }
    }
    { // energy in three ranges for the coloured glow
      auto avg = [this](int a, int b) { float t = 0; for (int i = a; i < b; ++i) t += raw[static_cast<size_t>(i)]; return t / (b - a); };
      const float k = 1.0f - static_cast<float>(std::pow(0.01, frameSeconds));
      lowE += (avg(0, 8) - lowE) * k;
      midE += (avg(8, 22) - midE) * k;
      highE += (avg(22, kBands) - highE) * k;
    }
    spin += dt0(frameSeconds) * (0.9f + 0.6f * level); // record turns ~ a revolution every 5 s
    // Spectrogram history: one row per analysed frame, newest first.
    specHead = (specHead + kSpecRows - 1) % kSpecRows;
    for (int b = 0; b < kBands; ++b)
      spec[static_cast<size_t>(specHead) * kBands + static_cast<size_t>(b)] = raw[static_cast<size_t>(b)];

    // Ferrofluid: each spike is a damped spring chasing its band, so peaks
    // grow and settle like liquid instead of jumping.
    const float dt = static_cast<float>(frameSeconds);
    for (int i = 0; i < kSpikes; ++i) {
      // centre spike = lows, outer spikes = highs (mirrored)
      const int half = kSpikes / 2, d = std::abs(i - half);
      const int b0 = std::clamp(3 + d * (kBands - 8) / std::max(1, half), 0, kBands - 2); // ~60-120 Hz in the middle
      const float target = std::pow(0.5f * (bands[static_cast<size_t>(b0)] + bands[static_cast<size_t>(b0 + 1)]), 1.6f);
      auto &x = spike[static_cast<size_t>(i)];
      auto &v = spikeVel[static_cast<size_t>(i)];
      v += (target - x) * 180.0f * dt;
      v *= std::pow(0.0025f, dt); // damping
      x = std::clamp(x + v * dt, 0.0f, 1.3f);
    }
    blob += ((0.35f + 0.65f * level) - blob) * (1.0f - static_cast<float>(std::pow(0.02, frameSeconds)));
    phase += dt * (0.4f + level);
  }

  static float dt0(double s) { return static_cast<float>(s); }

  bool kickDetected() const { return kickNow; }
  ReactiveFrame reactive() const { return {kickEnv, dropEnv, bass, level, hitCount}; }
  void resetHits() { hitCount = 0; }

  float pulseLevel() const { return pulse; }
  float loudness() const { return level; }
  float band(int i) const { return bands[static_cast<size_t>(std::clamp(i, 0, kBands - 1))]; }

  /** Draws the current state onto a BGRA canvas of w x h. */
  void render(uint8_t *canvas, int stride, int w, int h) const {
    if (settings.style == kVisOff || canvas == nullptr)
      return;
    const uint8_t col[3] = {static_cast<uint8_t>(settings.colour & 0xff),
                            static_cast<uint8_t>((settings.colour >> 8) & 0xff),
                            static_cast<uint8_t>((settings.colour >> 16) & 0xff)};
    const float size = std::clamp(settings.size, 0.4f, 2.0f);
    const int margin = static_cast<int>(std::lround(w * 0.06));
    int top = 0, areaH = 0;
    visualizerArea(settings, w, h, top, areaH);

    switch (settings.style) {
    case kVisBars: {
      const int n = kBands;
      const float gap = std::max(2.0f, (w - 2 * margin) * 0.006f);
      const float barW = ((w - 2 * margin) - gap * (n - 1)) / n;
      for (int i = 0; i < n; ++i) {
        const int bh = std::max(2, static_cast<int>(std::lround(areaH * bands[static_cast<size_t>(i)])));
        const int x = margin + static_cast<int>(std::lround(i * (barW + gap)));
        fillRectBlend(canvas, stride, w, h, x, top + areaH - bh,
                      std::max(1, static_cast<int>(barW)), bh, col, 0.9f);
      }
      break;
    }
    case kVisMirror: { // lows in the middle, bars grow up and down from a centre line
      const int n = kBands;
      const int half = (w - 2 * margin) / 2, mid = top + areaH / 2;
      const float gap = std::max(2.0f, half * 0.012f);
      const float barW = (half - gap * (n - 1)) / n;
      for (int i = 0; i < n; ++i) {
        const float v = bands[static_cast<size_t>(i)];
        const int bh = std::max(2, static_cast<int>(std::lround(areaH * 0.5f * v)));
        const int off = static_cast<int>(std::lround(i * (barW + gap)));
        const int bw = std::max(1, static_cast<int>(barW));
        const float a = 0.55f + 0.4f * v;
        fillRectBlend(canvas, stride, w, h, w / 2 + off, mid - bh, bw, bh * 2, col, a);
        fillRectBlend(canvas, stride, w, h, w / 2 - off - bw, mid - bh, bw, bh * 2, col, a);
      }
      break;
    }
    case kVisWave: {
      const int thick = std::max(2, static_cast<int>(std::lround(h * 0.004)));
      const int midY = top + areaH / 2;
      int prevY = midY;
      for (int i = 0; i < kWave; ++i) {
        const int x0 = margin + (i * (w - 2 * margin)) / kWave;
        const int x1 = margin + ((i + 1) * (w - 2 * margin)) / kWave;
        const int y = midY - static_cast<int>(std::lround(std::clamp(wave[static_cast<size_t>(i)] * 1.6f, -1.0f, 1.0f) * areaH * 0.5f));
        const int y0 = std::min(prevY, y) - thick / 2, y1 = std::max(prevY, y) + thick / 2;
        fillRectBlend(canvas, stride, w, h, x0, y0, std::max(1, x1 - x0), y1 - y0 + 1, col, 0.95f);
        prevY = y;
      }
      break;
    }
    case kVisPulse: { // soft glowing frame edge: breathes with the level, flares on hits
      const float glow = std::clamp(0.18f + 0.5f * level + 0.6f * hit, 0.0f, 1.0f);
      const int maxT = std::max(4, static_cast<int>(std::lround(std::min(w, h) * 0.06 * size * (0.35f + 0.65f * glow))));
      constexpr int layers = 8;
      for (int k = 0; k < layers; ++k) { // outer layers stronger: a gradient into the frame
        const int t0 = maxT * k / layers, t1 = maxT * (k + 1) / layers, t = std::max(1, t1 - t0);
        const float a = 0.9f * glow * (1.0f - static_cast<float>(k) / layers) * 0.45f;
        fillRectBlend(canvas, stride, w, h, t0, t0, w - 2 * t0, t, col, a);
        fillRectBlend(canvas, stride, w, h, t0, h - t1, w - 2 * t0, t, col, a);
        fillRectBlend(canvas, stride, w, h, t0, t1, t, h - t1 - t1, col, a);
        fillRectBlend(canvas, stride, w, h, w - t1, t1, t, h - t1 - t1, col, a);
      }
      break;
    }
    case kVisRing: renderRing(canvas, stride, w, h, top, areaH, col); break;
    case kVisSpectro: { // waterfall: newest row at the bottom, scrolling up
      const int rows = kSpecRows, cols = kBands;
      const float cellH = static_cast<float>(areaH) / rows, cellW = static_cast<float>(w - 2 * margin) / cols;
      for (int r = 0; r < rows; ++r) {
        const int ry0 = top + areaH - static_cast<int>(std::lround((r + 1) * cellH));
        const int ry1 = top + areaH - static_cast<int>(std::lround(r * cellH));
        const float age = 1.0f - static_cast<float>(r) / rows;
        const float *row = &spec[static_cast<size_t>((specHead + r) % kSpecRows) * kBands];
        for (int c = 0; c < cols; ++c) {
          const float v = row[c];
          if (v < 0.08f)
            continue;
          const int cx0 = margin + static_cast<int>(std::lround(c * cellW));
          const int cx1 = margin + static_cast<int>(std::lround((c + 1) * cellW));
          fillRectBlend(canvas, stride, w, h, cx0, ry0, std::max(1, cx1 - cx0 - 1), std::max(1, ry1 - ry0),
                        col, std::min(1.0f, v * v * 1.3f) * (0.25f + 0.75f * age));
        }
      }
      break;
    }
    case kVisFerro: renderFerro(canvas, stride, w, h, top, areaH, col); break;
    case kVisScope: renderScope(canvas, stride, w, h, top, areaH, col); break;
    case kVisTerrain: renderTerrain(canvas, stride, w, h, top, areaH, margin, col); break;
    case kVisVinyl: renderVinyl(canvas, stride, w, h, top, areaH, col); break;
    case kVisGlow: renderGlow(canvas, stride, w, h, size); break;
    default: break;
    }
  }

private:
  static constexpr int kWave = 160;
  static constexpr int kScope = 1024;
  std::array<float, kScope> scopeMid{}, scopeSide{};
  float lowE = 0.0f, midE = 0.0f, highE = 0.0f, spin = 0.0f;
  VisualizerSettings settings;
  double sampleRate = 48000.0;
  std::vector<float> window;
  std::array<float, kBands> bands{}, raw{};
  std::array<float, kWave> wave{};
  std::array<float, kSpikes> spike{}, spikeVel{};
  float lowAverage = 0.0f, pulse = 0.0f, level = 0.0f, hit = 0.0f, fluxAverage = 0.0f;
  float blob = 0.35f, phase = 0.0f;
  float kickEnv = 0.0f, dropEnv = 0.0f, bass = 0.0f, slowLevel = 0.0f;
  double sinceDrop = 10.0;
  int hitCount = 0;
  static constexpr int kSpecRows = 48;
  std::array<float, kSpecRows * kBands> spec{};
  int specHead = 0;

  double sinceKick = 1.0, sinceHit = 1.0;
  bool kickNow = false;

  /** atan2 to within ~0.004 rad (plenty for a 720-entry table), several x faster. */
  static float fastAtan2(float y, float x) {
    const float ax = std::abs(x), ay = std::abs(y);
    const float mx = std::max(ax, ay), mn = std::min(ax, ay);
    if (mx <= 0.0f)
      return 0.0f;
    const float a = mn / mx, s2 = a * a;
    float r = ((-0.0464964749f * s2 + 0.15931422f) * s2 - 0.327622764f) * s2 * a + a;
    if (ay > ax)
      r = 1.57079637f - r;
    if (x < 0.0f)
      r = 3.14159274f - r;
    return y < 0.0f ? -r : r;
  }

  static void blendPixel(uint8_t *p, const uint8_t bgr[3], float a) {
    const int ai = static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 256.0f);
    for (int c = 0; c < 3; ++c)
      p[c] = static_cast<uint8_t>(p[c] + (((bgr[c] - p[c]) * ai) >> 8));
  }

  /** Radial spectrum: bars around a circle that swells with the level. */
  void renderRing(uint8_t *canvas, int stride, int w, int h, int top, int areaH, const uint8_t col[3]) const {
    const float cx = w * 0.5f, cy = top + areaH * 0.5f, R = areaH * 0.5f;
    const float r0 = R * (0.42f + 0.06f * level + 0.05f * hit);
    constexpr int n = 64; // mirrored: lows at the top, highs at the bottom
    const float barHalf = 3.14159265f / n * 0.55f;
    const int x0 = std::max(0, static_cast<int>(cx - R)), x1 = std::min(w, static_cast<int>(cx + R) + 1);
    const int y0 = std::max(0, static_cast<int>(cy - R)), y1 = std::min(h, static_cast<int>(cy + R) + 1);
    const float ringW = std::max(2.0f, R * 0.025f);
    const float innerSkip = std::max(0.0f, r0 - ringW * 2.0f), innerSkip2 = innerSkip * innerSkip;
    for (int y = y0; y < y1; ++y) {
      uint8_t *row = canvas + static_cast<size_t>(y) * static_cast<size_t>(stride);
      for (int x = x0; x < x1; ++x) {
        const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
        const float d2 = dx * dx + dy * dy;
        if (d2 > R * R || d2 < innerSkip2)
          continue; // cheap reject before sqrt / atan2
        const float d = std::sqrt(d2);
        float a = 0.0f;
        if (std::abs(d - r0 + ringW) < ringW) // inner circle line
          a = 0.85f * (1.0f - std::abs(d - r0 + ringW) / ringW);
        if (d >= r0) {
          const float ang = fastAtan2(dx, -dy); // 0 at the top, +-pi at the bottom
          const float u = std::abs(ang) / 3.14159265f; // 0..1 top -> bottom (mirrored left/right)
          const float slot = u * (n / 2);
          const int bi = std::min(n / 2 - 1, static_cast<int>(slot));
          const float within = (slot - bi - 0.5f) * (3.14159265f * 2.0f / n);
          if (std::abs(within) < barHalf) {
            const float v = bands[static_cast<size_t>(std::min(kBands - 1, bi * kBands / (n / 2)))];
            const float len = (R - r0) * std::max(0.04f, v);
            if (d - r0 <= len)
              a = std::max(a, 0.92f);
          }
        }
        if (a > 0.0f)
          blendPixel(row + static_cast<size_t>(x) * 4, col, a);
      }
    }
  }

  /** A soft round dot (used to draw lines and point clouds). */
  static void dot(uint8_t *canvas, int stride, int w, int h, float x, float y, float r, const uint8_t col[3], float a) {
    const int x0 = std::max(0, static_cast<int>(x - r - 1)), x1 = std::min(w, static_cast<int>(x + r + 2));
    const int y0 = std::max(0, static_cast<int>(y - r - 1)), y1 = std::min(h, static_cast<int>(y + r + 2));
    for (int yy = y0; yy < y1; ++yy) {
      uint8_t *row = canvas + static_cast<size_t>(yy) * static_cast<size_t>(stride);
      for (int xx = x0; xx < x1; ++xx) {
        const float dx = xx + 0.5f - x, dy = yy + 0.5f - y;
        const float d = std::sqrt(dx * dx + dy * dy);
        const float k = std::clamp(r + 0.5f - d, 0.0f, 1.0f);
        if (k > 0.0f)
          blendPixel(row + static_cast<size_t>(xx) * 4, col, a * k);
      }
    }
  }
  static void line(uint8_t *canvas, int stride, int w, int h, float x0, float y0, float x1, float y1, float r,
                   const uint8_t col[3], float a) {
    const int steps = std::max(1, static_cast<int>(std::hypot(x1 - x0, y1 - y0) / std::max(0.75f, r * 0.9f)));
    for (int i = 0; i <= steps; ++i) {
      const float t = static_cast<float>(i) / steps;
      dot(canvas, stride, w, h, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, r, col, a);
    }
  }

  /** Vectorscope / goniometer: mid up, side across. Mono = a vertical line; wide = a broad cloud. */
  void renderScope(uint8_t *canvas, int stride, int w, int h, int top, int areaH, const uint8_t col[3]) const {
    const float cx = w * 0.5f, cy = top + areaH * 0.5f, R = areaH * 0.48f;
    const float gt = std::max(1.0f, R * 0.006f);
    const uint8_t black[3] = {10, 12, 14};
    dot(canvas, stride, w, h, cx, cy, R * 1.04f, black, 0.6f); // backdrop so it reads over a busy screen
    for (int k = 0; k < 96; ++k) { // faint guide circle
      const float a0 = k * 6.2831853f / 96, a1 = (k + 1) * 6.2831853f / 96;
      line(canvas, stride, w, h, cx + R * std::cos(a0), cy + R * std::sin(a0), cx + R * std::cos(a1), cy + R * std::sin(a1), gt, col, 0.22f);
    }
    const float d = R * 0.7071f; // L and R axes (diagonals) + the mono axis
    line(canvas, stride, w, h, cx - d, cy - d, cx + d, cy + d, gt, col, 0.16f);
    line(canvas, stride, w, h, cx + d, cy - d, cx - d, cy + d, gt, col, 0.16f);
    line(canvas, stride, w, h, cx, cy - R, cx, cy + R, gt, col, 0.12f);
    // auto gain so quiet mixes still fill the scope
    float pk = 0.05f;
    for (int i = 0; i < kScope; ++i)
      pk = std::max(pk, std::max(std::abs(scopeMid[static_cast<size_t>(i)]), std::abs(scopeSide[static_cast<size_t>(i)])));
    const float g = R * 0.92f / pk;
    const float pr = std::max(1.2f, R * 0.016f);
    for (int i = 0; i < kScope; i += 2) {
      const float age = static_cast<float>(i) / kScope; // newest brightest
      const float x = cx + std::clamp(scopeSide[static_cast<size_t>(i)] * g, -R, R);
      const float y = cy - std::clamp(scopeMid[static_cast<size_t>(i)] * g, -R, R);
      dot(canvas, stride, w, h, x, y, pr, col, 0.18f + 0.55f * age);
    }
  }

  /** 3D terrain: spectrogram rows as ridges marching back into the distance, newest in front. */
  void renderTerrain(uint8_t *canvas, int stride, int w, int h, int top, int areaH, int margin, const uint8_t col[3]) const {
    constexpr int rows = 24; // every other history row
    const uint8_t shade[3] = {static_cast<uint8_t>(col[0] / 9), static_cast<uint8_t>(col[1] / 9), static_cast<uint8_t>(col[2] / 9)};
    const float baseY = static_cast<float>(top + areaH), horizon = top + areaH * 0.30f;
    const float lt = std::max(1.2f, areaH * 0.006f);
    for (int r = rows - 1; r >= 0; --r) { // back to front so nearer ridges cover farther ones
      const float z = static_cast<float>(r) / rows;                  // 0 front, 1 back
      const float persp = 1.0f / (1.0f + 2.2f * z);
      const float y0 = horizon + (baseY - horizon) * persp;           // this ridge's floor
      const float halfW = (w * 0.5f - margin) * (0.45f + 0.55f * persp);
      const float amp = areaH * 0.55f * persp;
      const float *row = &spec[static_cast<size_t>((specHead + r * 2) % kSpecRows) * kBands];
      float px = 0, py = 0;
      for (int c = 0; c < kBands * 2; ++c) { // lows left, highs right (half-band steps)
        const float fb = c * 0.5f;
        const int b = std::min(kBands - 2, static_cast<int>(fb));
        const float v = row[b] + (row[b + 1] - row[b]) * (fb - b);
        const float x = w * 0.5f - halfW + (2.0f * halfW) * c / (kBands * 2 - 1);
        const float y = y0 - amp * std::pow(std::max(0.0f, v), 1.4f);
        if (c > 0) { // occlude what's behind, then the lit ridge line
          const int xa = static_cast<int>(px), xb = static_cast<int>(x);
          for (int xx = xa; xx <= xb; ++xx) {
            const float t = xb > xa ? static_cast<float>(xx - xa) / (xb - xa) : 0.0f;
            const int yt = static_cast<int>(py + (y - py) * t);
            fillRectBlend(canvas, stride, w, h, xx, yt, 1, static_cast<int>(y0) - yt + 1, shade, 0.82f);
          }
          line(canvas, stride, w, h, px, py, x, y, lt * (0.6f + 0.6f * persp), col, 0.25f + 0.7f * (1.0f - z));
        }
        px = x; py = y;
      }
    }
  }

  /** Circular waveform round a spinning record. */
  void renderVinyl(uint8_t *canvas, int stride, int w, int h, int top, int areaH, const uint8_t col[3]) const {
    const float cx = w * 0.5f, cy = top + areaH * 0.5f, R = areaH * 0.47f;
    const uint8_t black[3] = {14, 14, 16};
    const int x0 = std::max(0, static_cast<int>(cx - R)), x1 = std::min(w, static_cast<int>(cx + R) + 1);
    const int y0 = std::max(0, static_cast<int>(cy - R)), y1 = std::min(h, static_cast<int>(cy + R) + 1);
    const float labelR = R * 0.30f;
    for (int y = y0; y < y1; ++y) { // disc, grooves, label
      uint8_t *rowp = canvas + static_cast<size_t>(y) * static_cast<size_t>(stride);
      for (int x = x0; x < x1; ++x) {
        const float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = std::sqrt(dx * dx + dy * dy);
        if (d > R + 0.5f)
          continue;
        const float edge = std::clamp(R + 0.5f - d, 0.0f, 1.0f);
        uint8_t *px = rowp + static_cast<size_t>(x) * 4;
        if (d < labelR) {
          blendPixel(px, col, 0.92f * edge);
          if (d < R * 0.025f)
            blendPixel(px, black, 1.0f); // spindle hole
          continue;
        }
        blendPixel(px, black, 0.9f * edge);
        const float groove = std::fmod(d, std::max(2.0f, R * 0.035f)) / std::max(2.0f, R * 0.035f);
        if (groove < 0.18f)
          blendPixel(px, col, 0.07f);
        const float ang = fastAtan2(dy, dx) - spin * 6.2831853f / 5.0f; // a moving sheen
        const float c1 = std::cos(ang), c2 = c1 * c1, c4 = c2 * c2, c8 = c4 * c4;
        const float sheen = c8 * c8 * c8; // |cos|^24 without pow()
        if (sheen > 0.02f)
          blendPixel(px, col, 0.16f * sheen);
      }
    }
    const float baseR = R * 0.66f, amp = R * 0.30f; // the waveform, wrapped and turning with the record
    const float lt = std::max(1.2f, R * 0.012f);
    float prevX = 0, prevY = 0;
    for (int i = 0; i <= kWave; ++i) {
      const float v = std::clamp(wave[static_cast<size_t>(i % kWave)] * 1.8f, -1.0f, 1.0f);
      const float a = static_cast<float>(i) / kWave * 6.2831853f + spin * 6.2831853f / 5.0f;
      const float r = baseR + amp * v;
      const float x = cx + r * std::cos(a), y = cy + r * std::sin(a);
      if (i > 0)
        line(canvas, stride, w, h, prevX, prevY, x, y, lt, col, 0.95f);
      prevX = x; prevY = y;
    }
  }

  /** Frame-edge glow tinted by where the energy is: bass red, mids teal, highs white. */
  void renderGlow(uint8_t *canvas, int stride, int w, int h, float size) const {
    // cubed so the strongest range wins the colour instead of everything averaging to grey
    const float lo = lowE * lowE * lowE, mi = midE * midE * midE, hi = 1.4f * highE * highE * highE, tot = lo + mi + hi + 1e-5f;
    const float rgb[3][3] = {{255, 60, 70}, {80, 210, 200}, {255, 255, 255}};
    float c[3];
    for (int k = 0; k < 3; ++k)
      c[k] = (rgb[0][k] * lo + rgb[1][k] * mi + rgb[2][k] * hi) / tot;
    const uint8_t bgr[3] = {static_cast<uint8_t>(c[2]), static_cast<uint8_t>(c[1]), static_cast<uint8_t>(c[0])};
    const float glow = std::clamp(0.3f + 0.6f * level + 0.5f * hit, 0.0f, 1.0f);
    const int maxT = std::max(4, static_cast<int>(std::lround(std::min(w, h) * 0.08 * size * (0.35f + 0.65f * glow))));
    constexpr int layers = 10;
    for (int k = 0; k < layers; ++k) {
      const int t0 = maxT * k / layers, t1 = maxT * (k + 1) / layers, t = std::max(1, t1 - t0);
      const float a = glow * (1.0f - static_cast<float>(k) / layers) * 0.7f;
      fillRectBlend(canvas, stride, w, h, t0, t0, w - 2 * t0, t, bgr, a);
      fillRectBlend(canvas, stride, w, h, t0, h - t1, w - 2 * t0, t, bgr, a);
      fillRectBlend(canvas, stride, w, h, t0, t1, t, h - t1 - t1, bgr, a);
      fillRectBlend(canvas, stride, w, h, w - t1, t1, t, h - t1 - t1, bgr, a);
    }
  }

  /**
   * Ferrofluid: a glossy black liquid dome that grows sharp cones with the
   * music (lows in the middle, highs to the sides), lit by a rim of your
   * colour and a soft specular highlight. At the middle / top position it's
   * a floating blob with spikes all round.
   */
  void renderFerro(uint8_t *canvas, int stride, int w, int h, int top, int areaH, const uint8_t col[3]) const {
    const bool dome = settings.position == 0 && settings.customY < 0.0f;
    const float R = dome ? std::min(static_cast<float>(areaH), w * 0.46f) : areaH * 0.5f;
    const float cx = w * 0.5f, cy = dome ? static_cast<float>(top + areaH) : top + areaH * 0.5f;
    const float base = R * (dome ? 0.42f : 0.34f) * (0.8f + 0.35f * blob);
    const float spikeLen = R - base;
    constexpr int kTab = 720;
    std::array<float, kTab> rad{};
    const float span = dome ? 3.14159265f : 2.0f * 3.14159265f; // dome: -90..+90 deg
    const float width = (dome ? 0.8f : 0.6f) * span / kSpikes; // cone half-width (radians)
    for (int t = 0; t < kTab; ++t) {
      const float ang = (static_cast<float>(t) / kTab - 0.5f) * 2.0f * 3.14159265f; // -pi..pi, 0 = up
      // gentle wobble so the surface looks liquid even when quiet
      float r = base * (1.0f + 0.03f * std::sin(ang * 5.0f + phase * 2.3f) + 0.02f * std::sin(ang * 9.0f - phase * 3.1f));
      for (int i = 0; i < kSpikes; ++i) {
        float centre = dome ? (static_cast<float>(i) + 0.5f) / kSpikes * span - span * 0.5f
                            : (static_cast<float>(i) + 0.5f) / kSpikes * span - 3.14159265f;
        float dd = std::abs(ang - centre);
        dd = std::min(dd, 2.0f * 3.14159265f - dd);
        if (dd < width) {
          const float k = 1.0f - dd / width; // cone, with a soft rounded foot
          // dome: tallest cones in the middle, like fluid pulled up under a magnet
          const float off = dome ? std::abs(centre) / (span * 0.5f) : 0.0f;
          const float reach = spikeLen * (dome ? 1.0f - 0.55f * off * off : 0.85f);
          r = std::max(r, base + reach * spike[static_cast<size_t>(i)] * k * k * (1.6f - 0.6f * k));
        }
      }
      rad[static_cast<size_t>(t)] = r;
    }
    float maxRad = 0.0f; // the liquid never reaches past its tallest spike
    for (float v : rad)
      maxRad = std::max(maxRad, v);
    maxRad = std::min(R, maxRad) + 1.5f;
    const float maxRad2 = maxRad * maxRad;
    const int x0 = std::max(0, static_cast<int>(cx - maxRad) - 2), x1 = std::min(w, static_cast<int>(cx + maxRad) + 2);
    const int y0 = std::max(0, static_cast<int>(cy - maxRad) - 2),
              y1 = std::min(h, static_cast<int>(dome ? cy : cy + maxRad) + 2);
    const uint8_t ink[3] = {14, 12, 12};
    const uint8_t spec[3] = {255, 255, 255};
    const float rimW = std::max(1.5f, R * 0.018f);
    for (int y = y0; y < y1; ++y) {
      uint8_t *row = canvas + static_cast<size_t>(y) * static_cast<size_t>(stride);
      for (int x = x0; x < x1; ++x) {
        const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
        if (dome && dy > 0.0f)
          continue;
        const float d2 = dx * dx + dy * dy;
        if (d2 > maxRad2)
          continue; // cheap reject before sqrt / atan2
        const float d = std::sqrt(d2);
        const float ang = fastAtan2(dx, -dy);
        const int ti = std::clamp(static_cast<int>((ang / (2.0f * 3.14159265f) + 0.5f) * kTab), 0, kTab - 1);
        const float edge = rad[static_cast<size_t>(ti)] - d; // > 0 inside
        if (edge < -1.0f)
          continue;
        uint8_t *p = row + static_cast<size_t>(x) * 4;
        const float cover = std::clamp(edge + 0.5f, 0.0f, 1.0f); // 1 px anti-aliasing
        blendPixel(p, ink, 0.96f * cover);
        if (edge < rimW * 3.0f) // coloured rim light, strongest on the edge
          blendPixel(p, col, cover * (0.35f + 0.5f * level) * std::clamp(1.0f - edge / (rimW * 3.0f), 0.0f, 1.0f));
        // specular highlight up and to the left on the body
        const float hx = dx / std::max(1.0f, base) + 0.38f, hy = dy / std::max(1.0f, base) + 0.52f;
        const float hs = hx * hx * 1.4f + hy * hy * 4.0f;
        if (hs < 0.09f && edge > 0.0f)
          blendPixel(p, spec, 0.55f * (1.0f - hs / 0.09f));
      }
    }
  }

  static void fft(std::vector<std::complex<float>> &a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
      size_t bit = n >> 1;
      for (; j & bit; bit >>= 1)
        j ^= bit;
      j ^= bit;
      if (i < j)
        std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
      const float ang = -2.0f * 3.14159265f / static_cast<float>(len);
      const std::complex<float> wl(std::cos(ang), std::sin(ang));
      for (size_t i = 0; i < n; i += len) {
        std::complex<float> wv(1.0f, 0.0f);
        for (size_t j = 0; j < len / 2; ++j) {
          const auto u = a[i + j], v = a[i + j + len / 2] * wv;
          a[i + j] = u + v;
          a[i + j + len / 2] = u - v;
          wv *= wl;
        }
      }
    }
  }
};

// ─── Zoom punches ───────────────────────────────────────────────

struct PunchSettings {
  int mode = 0;          ///< 0 off, 1 kicks (audio), 2 every beat, 3 every bar (DAW tempo)
  float amount = 0.08f;  ///< peak zoom (0.08 = 8% closer)
};

/** Zoom factor (>= 1) for `secondsSinceHit` after a punch, quantised to a
 *  few steps so the scaler can cache its contexts. */
inline double punchZoom(double secondsSinceHit, float amount) {
  if (secondsSinceHit < 0.0 || secondsSinceHit > 0.35 || amount <= 0.0f)
    return 1.0;
  const double env = std::pow(1.0 - secondsSinceHit / 0.35, 2.0);
  const double steps = 8.0;
  return 1.0 + std::round(env * steps) / steps * amount;
}

/** Shrink a crop rectangle around its centre by `zoom` (>1 = closer). */
inline Rect zoomCrop(const Rect &crop, int srcW, int srcH, double zoom) {
  if (zoom <= 1.0001)
    return crop;
  const int w = evenDown(static_cast<int>(std::lround(crop.w / zoom)));
  const int h = evenDown(static_cast<int>(std::lround(crop.h / zoom)));
  const int cx = crop.x + crop.w / 2, cy = crop.y + crop.h / 2;
  const int x = std::clamp(align4(cx - w / 2), 0, std::max(0, srcW - w));
  const int y = std::clamp(cy - h / 2, 0, std::max(0, srcH - h));
  return {x, y, w, h};
}

} // namespace dawcast
