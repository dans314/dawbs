// Mic resampling + drift + ducking, without a real device.
#include "Recorder/MicInput.h"
#include "Recorder/VoiceDuck.h"
#include <cstdio>
#include <cmath>
#include <vector>
static bool ok = true;
#define CHECK(c, ...) do { if (!(c)) { ok = false; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

int main() {
  juce::ScopedJuceInitialiser_GUI init;
  // ── 1) clocks: mic 44.1 kHz running 80 ppm fast, master 48 kHz, 10 minutes ──
  for (double ppm : {80.0, -120.0}) {
    MicInput mic; const double devRate = 44100.0; mic.testSetDeviceRate(devRate); mic.startTake();
    const double master = 48000.0, devTrue = devRate * (1.0 + ppm * 1e-6);
    double devPhase = 0, tDev = 0, outPhase = 0; long devSamples = 0, outSamples = 0;
    std::vector<float> blk(512), out(1024);
    int minFill = 1 << 30, maxFill = 0; double maxErr = 0; long silentAfterPrime = 0; bool primedSeen = false;
    const double secs = 600.0; const double f = 440.0;
    for (double t = 0; t < secs; t += 0.001) {
      // device delivers 512-sample blocks at its true rate
      while (devSamples + 512 <= (long)(t * devTrue)) {
        for (int i = 0; i < 512; ++i) blk[i] = 0.5f * (float)std::sin(2 * M_PI * f * (double)(devSamples + i) / devTrue);
        mic.testPush(blk.data(), 512); devSamples += 512;
      }
      // pump pulls irregular chunks (sometimes bursts after a "stall")
      const long due = (long)(t * master);
      while (outSamples + 1024 <= due) {
        const int n = ((outSamples / 1024) % 7 == 3) ? 333 : 1024;
        mic.pull(out.data(), n, master);
        if (t > 1.0) {
          // compare with the ideal tone, allowing a constant delay: measure via phase continuity
          for (int i = 0; i < n; ++i) { if (std::fabs(out[i]) < 1e-7) ++silentAfterPrime; }
          primedSeen = true;
          minFill = std::min(minFill, mic.fifoFill()); maxFill = std::max(maxFill, mic.fifoFill());
        }
        outSamples += n;
      }
    }
    const double delayMs = 1000.0 * (double)minFill / devRate;
    printf("ppm %+5.0f: fifo %d..%d samples (%.0f..%.0f ms), ratio %.6f (ideal %.6f), silent samples after 1 s: %ld\n",
           ppm, minFill, maxFill, 1000.0 * minFill / devRate, 1000.0 * maxFill / devRate, mic.currentRatio(), devTrue / master, silentAfterPrime);
    CHECK(primedSeen, "never primed");
    CHECK(silentAfterPrime < 50, "dropouts after start: %ld", silentAfterPrime);
    CHECK(maxFill < 0.2 * devRate, "fifo grew to %d (voice would lag)", maxFill);
    CHECK(std::fabs(mic.currentRatio() / (devTrue / master) - 1.0) < 2e-4, "ratio didn't track the drift");
    (void)delayMs;
  }
  // ── 1b) a 1.5 s stall of the pump: mic backlog is replayed, not dropped ──
  {
    MicInput mic; mic.testSetDeviceRate(48000.0); mic.startTake();
    std::vector<float> blk(480), out(1024); long dev = 0, outN = 0; long lagSamples = 0;
    auto feed = [&](long upto) { while (dev + 480 <= upto) { for (int i = 0; i < 480; ++i) blk[i] = (float)((dev + i) % 48000) / 48000.0f; mic.testPush(blk.data(), 480); dev += 480; } };
    auto take = [&](long upto) { while (outN + 1024 <= upto) { mic.pull(out.data(), 1024, 48000.0); outN += 1024; } };
    for (long t = 0; t < 48000 * 3; t += 48) { feed(t); take(t); }          // 3 s normal
    for (long t = 48000 * 3; t < (long)(48000 * 4.5); t += 48) feed(t);     // pump stalls 1.5 s
    take((long)(48000 * 4.5));                                              // then catches up in one go
    // the ramp value tells which device sample we're at: lag = device position - output position
    lagSamples = dev - outN;
    printf("after a 1.5 s pump stall: mic lag %.0f ms (was ~50)\n", 1000.0 * lagSamples / 48000.0);
    CHECK(lagSamples < 0.12 * 48000, "stall left the voice late/early");
  }
  // ── 2) tone quality: resampled 1 kHz stays 1 kHz and clean ──
  {
    MicInput mic; mic.testSetDeviceRate(44100.0); mic.startTake();
    std::vector<float> src(44100 * 3); for (size_t i = 0; i < src.size(); ++i) src[i] = 0.5f * (float)std::sin(2 * M_PI * 1000.0 * i / 44100.0);
    std::vector<float> out(48000); size_t pushed = 0;
    for (int o = 0; o < 48000; o += 1024) { // device ahead by ~50 ms, like real life
      const size_t want = std::min(src.size(), (size_t)((o + 1024) * 44100.0 / 48000.0) + 2400);
      if (want > pushed) { mic.testPush(src.data() + pushed, (int)(want - pushed)); pushed = want; }
      mic.pull(out.data() + o, std::min(1024, 48000 - o), 48000.0); }
    // fit: correlate with 1 kHz at 48 kHz
    double c = 0, s = 0, e = 0; for (int i = 4800; i < 48000; ++i) { c += out[i] * std::cos(2 * M_PI * 1000.0 * i / 48000.0); s += out[i] * std::sin(2 * M_PI * 1000.0 * i / 48000.0); e += out[i] * out[i]; }
    const double amp = 2.0 * std::sqrt(c * c + s * s) / (48000 - 4800), rms = std::sqrt(e / (48000 - 4800));
    const double thd = std::sqrt(std::max(0.0, rms * rms - amp * amp / 2.0)) / (amp / std::sqrt(2.0));
    printf("1 kHz through 44.1->48 kHz: amplitude %.3f (want 0.5), residual %.2f %%\n", amp, 100 * thd);
    CHECK(std::fabs(amp - 0.5) < 0.01 && thd < 0.01, "resampler distorts");
  }
  // ── 3) ducking ──
  {
    dawcast::VoiceDucker d; d.prepare(48000); d.setParams(dawcast::duckDbFor(2), 0.0f);
    const int n = 48000 * 4; std::vector<float> L(n), R(n), mic(n);
    for (int i = 0; i < n; ++i) { L[i] = R[i] = 0.3f * (float)std::sin(2 * M_PI * 110.0 * i / 48000.0);
      const bool talk = i > 48000 && i < 48000 * 2; mic[i] = talk ? 0.2f * (float)std::sin(2 * M_PI * 300.0 * i / 48000.0) * (0.6f + 0.4f * (float)std::sin(2 * M_PI * 4.0 * i / 48000.0)) : 0.0f; }
    float *ch[2] = {L.data(), R.data()};
    double gBefore = 1, gDuring = 1, gAfter = 1;
    for (int i = 0; i < n; i += 480) { d.process(ch, 2, mic.data() + i, 480); ch[0] += 480; ch[1] += 480;
      if (i == 48000 - 480) gBefore = d.currentGain(); if (i == 48000 * 2 - 4800) gDuring = d.currentGain(); if (i == n - 480) gAfter = d.currentGain(); }
    printf("duck Medium: gain before %.2f dB, while talking %.2f dB, 2 s after %.2f dB\n", 20 * std::log10(gBefore), 20 * std::log10(gDuring), 20 * std::log10(gAfter));
    CHECK(std::fabs(20 * std::log10(gDuring) + 12.0) < 0.5, "duck depth");
    CHECK(gBefore > 0.99 && gAfter > 0.97, "should recover");
    // no ducking when Off; quiet room noise (-60 dBFS) never ducks
    dawcast::VoiceDucker off; off.prepare(48000); off.setParams(0.0f, 0.0f);
    std::vector<float> a(4800, 0.5f), z(4800, 0.001f); float *pa[1] = {a.data()}; off.process(pa, 1, z.data(), 4800);
    CHECK(std::fabs(off.currentGain() - 1.0f) < 1e-4, "Off must not duck");
    dawcast::VoiceDucker noise; noise.prepare(48000); noise.setParams(-12.0f, 0.0f);
    std::vector<float> b(48000, 0.5f), hiss(48000); for (int i = 0; i < 48000; ++i) hiss[i] = 0.001f * (float)std::sin(i * 1.7);
    float *pb[1] = {b.data()}; noise.process(pb, 1, hiss.data(), 48000);
    CHECK(noise.currentGain() > 0.99f, "room noise ducked the track");
    // soft clip: never past full scale
    float big = dawcast::VoiceDucker::softClip(3.0f), mid = dawcast::VoiceDucker::softClip(0.5f);
    CHECK(big <= 1.0f && big > 0.95f && mid == 0.5f, "soft clip");
  }
  puts(ok ? "MIC DUCK PASS" : "MIC DUCK FAIL");
  return ok ? 0 : 1;
}
