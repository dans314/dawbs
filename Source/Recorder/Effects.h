#pragma once
// Effects.h — per-frame "quick edit" effects drawn straight into the BGRA
// output canvas: audio visualizer (bars / wave / pulse), kick detection,
// zoom punches, fades, split layout, overlay opacity.
//
// Pure C++ (no JUCE / FFmpeg) so it is shared by the recorder (video) and
// the plugin (live preview), and unit-testable.

#include "Compositor.h"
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
    uint8_t *dst = canvas + static_cast<size_t>(y) * static_cast<size_t>(canvasStride);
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

struct VisualizerSettings {
  int style = 0;           ///< 0 off, 1 bars, 2 wave, 3 pulse (edge flash on kicks)
  int position = 0;        ///< 0 bottom, 1 middle, 2 top
  uint32_t colour = 0xffa7d8d4; ///< ARGB
  float size = 1.0f;       ///< height multiplier
  float customY = -1.0f;   ///< dragged position: centre as a fraction of height (< 0 = preset)
};

/** Where the visualizer band sits (top + height in pixels) on a w x h canvas. */
inline void visualizerArea(const VisualizerSettings &s, int w, int h, int &top, int &areaH) {
  const bool tall = h > w * 3 / 2;
  const float size = std::clamp(s.size, 0.4f, 2.0f);
  areaH = static_cast<int>(std::lround(h * (tall ? 0.09 : 0.14) * size));
  if (s.customY >= 0.0f)
    top = std::clamp(static_cast<int>(std::lround(s.customY * h)) - areaH / 2, 0, std::max(0, h - areaH));
  else if (s.position == 2)
    top = static_cast<int>(std::lround(h * (tall ? 0.24 : 0.06)));
  else if (s.position == 1)
    top = (h - areaH) / 2;
  else // bottom, above TikTok / Reels caption area on tall formats
    top = static_cast<int>(std::lround(h * (tall ? 0.74 : 0.94))) - areaH;
}

class AudioVisualizer {
public:
  static constexpr int kFft = 2048;
  static constexpr int kBands = 32;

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
  void analyse(const float *mono, int n, double frameSeconds = 1.0 / 60.0) {
    if (n <= 0 || mono == nullptr)
      return;
    // Waveform snapshot (last ~43 ms)
    const int waveN = std::min(n, 1024);
    for (int i = 0; i < kWave; ++i) {
      const int idx = n - waveN + (i * waveN) / kWave;
      wave[static_cast<size_t>(i)] = mono[std::clamp(idx, 0, n - 1)];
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
    float lowEnergy = 0.0f;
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
      band = std::max(norm, band * release);
      if (f1 <= 160.0)
        lowEnergy += peak;
    }
    // Kick detection: low-band energy jumping well above its running average.
    const bool rising = lowEnergy > lowAverage * 1.45f + 1e-3f && lowEnergy > 0.02f * kFft;
    sinceKick += frameSeconds;
    kickNow = rising && sinceKick > 0.12;
    if (kickNow) {
      sinceKick = 0.0;
      pulse = 1.0f;
    } else {
      pulse *= static_cast<float>(std::pow(0.02, frameSeconds));
    }
    lowAverage = lowAverage * 0.9f + lowEnergy * 0.1f;
  }

  bool kickDetected() const { return kickNow; }
  float pulseLevel() const { return pulse; }
  float band(int i) const { return bands[static_cast<size_t>(std::clamp(i, 0, kBands - 1))]; }

  /** Draws the current state onto a BGRA canvas of w x h. */
  void render(uint8_t *canvas, int stride, int w, int h) const {
    if (settings.style == 0 || canvas == nullptr)
      return;
    const uint8_t col[3] = {static_cast<uint8_t>(settings.colour & 0xff),
                            static_cast<uint8_t>((settings.colour >> 8) & 0xff),
                            static_cast<uint8_t>((settings.colour >> 16) & 0xff)};
    const float size = std::clamp(settings.size, 0.4f, 2.0f);
    const int margin = static_cast<int>(std::lround(w * 0.06));
    int top = 0, areaH = 0;
    visualizerArea(settings, w, h, top, areaH);

    if (settings.style == 1) { // bars
      const int n = kBands;
      const float gap = std::max(2.0f, (w - 2 * margin) * 0.006f);
      const float barW = ((w - 2 * margin) - gap * (n - 1)) / n;
      for (int i = 0; i < n; ++i) {
        const int bh = std::max(2, static_cast<int>(std::lround(areaH * bands[static_cast<size_t>(i)])));
        const int x = margin + static_cast<int>(std::lround(i * (barW + gap)));
        fillRectBlend(canvas, stride, w, h, x, top + areaH - bh,
                      std::max(1, static_cast<int>(barW)), bh, col, 0.9f);
      }
    } else if (settings.style == 2) { // wave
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
    } else if (settings.style == 3 && pulse > 0.02f) { // edge flash on kicks
      const int t = std::max(3, static_cast<int>(std::lround(std::min(w, h) * 0.025 * size * pulse)));
      const float a = 0.85f * pulse;
      fillRectBlend(canvas, stride, w, h, 0, 0, w, t, col, a);
      fillRectBlend(canvas, stride, w, h, 0, h - t, w, t, col, a);
      fillRectBlend(canvas, stride, w, h, 0, t, t, h - 2 * t, col, a);
      fillRectBlend(canvas, stride, w, h, w - t, t, t, h - 2 * t, col, a);
    }
  }

private:
  static constexpr int kWave = 160;
  VisualizerSettings settings;
  double sampleRate = 48000.0;
  std::vector<float> window;
  std::array<float, kBands> bands{};
  std::array<float, kWave> wave{};
  float lowAverage = 0.0f, pulse = 0.0f;
  double sinceKick = 1.0;
  bool kickNow = false;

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
