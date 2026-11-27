// v0.6 visuals (Vectorscope, Terrain, Vinyl, Colour glow): render at every
// position and size without touching memory outside the canvas, and fast enough.
#include "Recorder/Effects.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>
int main() {
  int bad = 0;
  const int styles[] = {dawcast::kVisScope, dawcast::kVisTerrain, dawcast::kVisVinyl, dawcast::kVisGlow};
  const char *names[] = {"scope", "terrain", "vinyl", "glow"};
  std::vector<float> mono(48000 * 2), side(mono.size());
  for (size_t i = 0; i < mono.size(); ++i) {
    const double t = i / 48000.0;
    mono[i] = (float)(0.5 * std::sin(2 * M_PI * 60 * t) * std::exp(-std::fmod(t, 0.5) * 8) + 0.2 * std::sin(2 * M_PI * 330 * t));
    side[i] = (float)(0.15 * std::sin(2 * M_PI * 523 * t + 1.0));
  }
  for (int k = 0; k < 4; ++k)
    for (int wide = 0; wide < 2; ++wide) {
      const int W = wide ? 1920 : 1080, H = wide ? 1080 : 1920;
      for (float y : {-1.0f, 0.0f, 0.5f, 1.0f})
        for (float size : {0.4f, 1.0f, 2.0f})
          for (int pos = 0; pos < 3; ++pos) {
            dawcast::VisualizerSettings s; s.style = styles[k]; s.customY = y; s.size = size; s.position = pos;
            dawcast::AudioVisualizer v; v.configure(s, 48000);
            // guard bands before/after the canvas catch any out-of-bounds write
            const size_t guard = 4096; std::vector<uint8_t> buf((size_t)W * H * 4 + 2 * guard, 0xAB);
            uint8_t *canvas = buf.data() + guard;
            std::fill(canvas, canvas + (size_t)W * H * 4, 0);
            double ms = 0; int frames = 0;
            for (int e = 2048; e < (int)mono.size(); e += 800) {
              v.analyse(mono.data() + e - 2048, 2048, 1 / 60.0, side.data() + e - 2048);
              if (e > 40000) { auto t0 = std::chrono::steady_clock::now(); v.render(canvas, W * 4, W, H);
                ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); ++frames; }
            }
            for (size_t g = 0; g < guard; ++g)
              if (buf[g] != 0xAB || buf[guard + (size_t)W * H * 4 + g] != 0xAB) { ++bad; printf("FAIL %s wrote outside the canvas\n", names[k]); break; }
            if (y == 0.5f && size == 1.0f && pos == 0) {
              long lit = 0; for (size_t i = 0; i < (size_t)W * H * 4; i += 4) lit += canvas[i] || canvas[i + 1] || canvas[i + 2];
              printf("%-8s %dx%d: %.2f ms/frame, %ld px drawn\n", names[k], W, H, ms / std::max(1, frames), lit);
              if (lit < 1000) { ++bad; printf("FAIL %s drew almost nothing\n", names[k]); }
              if (ms / std::max(1, frames) > 12.0) { ++bad; printf("FAIL %s too slow\n", names[k]); }
            }
          }
    }
  printf(bad ? "NEW VISUALS FAIL\n" : "NEW VISUALS PASS\n");
  return bad;
}
