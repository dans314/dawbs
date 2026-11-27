#pragma once
// VoiceDuck.h — mixes a mic into the master audio and ducks the master while
// you talk ("sidechain" from the voice), so speech stays clear over the track.
// Pure DSP, no allocation in process(); tested in Tests/mic_duck_test.cpp.
#include <algorithm>
#include <cmath>

namespace dawcast {

/** DUCK choices: how far the master drops while you talk (dB). */
inline float duckDbFor(int level) {
  static const float db[] = {0.0f, -6.0f, -12.0f, -18.0f}; // Off, Light, Medium, Heavy
  return db[std::clamp(level, 0, 3)];
}

class VoiceDucker {
public:
  void prepare(double sampleRate) {
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Voice detector: fast attack, slower release on the mic's level.
    detAttack = coeff(0.005);
    detRelease = coeff(0.120);
    // Master gain: dips quickly when you start talking, comes back gently.
    gainAttack = coeff(0.040);
    gainRelease = coeff(0.150);
    holdSamples = (int)(0.25 * sr); // keep it down through short pauses between words (back up ~0.6 s after you stop)
    reset();
  }
  void reset() {
    env = 0.0f;
    gain = 1.0f;
    hold = 0;
  }
  /** Duck depth in dB (0 = no ducking), mic gain in dB, voice threshold in dBFS. */
  void setParams(float duckDb, float micGainDb, float thresholdDb = -38.0f) {
    duckLin = std::pow(10.0f, std::min(0.0f, duckDb) / 20.0f);
    micLin = std::pow(10.0f, micGainDb / 20.0f);
    threshLin = std::pow(10.0f, thresholdDb / 20.0f);
  }

  /** master: numCh channels of n samples, changed in place to the mix.
   *  mic: mono, n samples (already at the master's rate). */
  void process(float *const *master, int numCh, const float *mic, int n) {
    for (int i = 0; i < n; ++i) {
      const float m = mic[i] * micLin;
      const float a = std::fabs(m);
      env += (a > env ? detAttack : detRelease) * (a - env);
      if (env > threshLin)
        hold = holdSamples;
      else if (hold > 0)
        --hold;
      const float target = hold > 0 ? duckLin : 1.0f;
      gain += (target < gain ? gainAttack : gainRelease) * (target - gain);
      for (int ch = 0; ch < numCh; ++ch)
        master[ch][i] = softClip(master[ch][i] * gain + m);
    }
  }
  float currentGain() const noexcept { return gain; }
  bool talking() const noexcept { return hold > 0; }

  /** Gentle ceiling so voice + track can't hard-clip the file. Transparent
   *  below 0.9 (about -1 dBFS). */
  static float softClip(float x) {
    const float k = 0.9f;
    if (x > k)
      return k + (1.0f - k) * std::tanh((x - k) / (1.0f - k));
    if (x < -k)
      return -k - (1.0f - k) * std::tanh((-x - k) / (1.0f - k));
    return x;
  }

private:
  float coeff(double seconds) const { return (float)(1.0 - std::exp(-1.0 / (seconds * sr))); }
  double sr = 48000.0;
  float detAttack = 0, detRelease = 0, gainAttack = 0, gainRelease = 0;
  float env = 0, gain = 1, duckLin = 0.25f, micLin = 1, threshLin = 0.0126f;
  int hold = 0, holdSamples = 12000;
};

} // namespace dawcast
