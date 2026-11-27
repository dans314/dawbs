#pragma once
// MicInput — records a microphone (any Core Audio input) alongside the DAW's
// master. The mic runs on its own clock and sample rate, so its samples go
// through a FIFO and are resampled to the master's rate with a slow drift
// correction that keeps the FIFO near a fixed fill: voice stays in sync with
// the track for hours.
#include <juce_audio_devices/juce_audio_devices.h>
#include <atomic>
#include <memory>
#include <vector>

class MicInput : private juce::AudioIODeviceCallback {
public:
  MicInput();
  ~MicInput() override;

  struct InputDevice {
    juce::String name;          ///< device (e.g. "Scarlett 4i4 USB")
    juce::StringArray channels; ///< its inputs (e.g. "Input 1", "Input 2", ...)
  };
  /** Input devices and their channels (for the plugin's menu). Message thread. */
  static std::vector<InputDevice> listInputs();

  /** Opens `deviceName`; `channel` = one input (0-based), or -1 for the
   *  device's default inputs mixed to mono. Message thread. */
  bool open(const juce::String &deviceName, int channel = -1);
  void close();
  bool isOpen() const noexcept { return opened.load(); }
  double deviceRate() const noexcept { return devRate.load(); }

  /** Drops whatever was captured so far: call when the take starts. */
  void startTake();

  /** Fills `dst` with `n` mono samples at `targetRate` (zeros until the mic
   *  has delivered). Called from the audio pump thread. */
  void pull(float *dst, int n, double targetRate);

  // ── for tests: feed samples as if they came from the device ──
  void testSetDeviceRate(double r) { devRate = r; }
  void testPush(const float *mono, int n) { push(mono, n); }
  int fifoFill() const noexcept { return fifo.getNumReady(); }
  double currentRatio() const noexcept { return lastRatio; }

private:
  void audioDeviceIOCallbackWithContext(const float *const *in, int numIn, float *const *out,
                                        int numOut, int n,
                                        const juce::AudioIODeviceCallbackContext &) override;
  void audioDeviceAboutToStart(juce::AudioIODevice *d) override;
  void audioDeviceStopped() override {}
  void push(const float *mono, int n);

  std::unique_ptr<juce::AudioDeviceManager> manager;
  static constexpr int kFifoSize = 1 << 18; // ~5 s at 48 kHz
  juce::AbstractFifo fifo{kFifoSize};
  std::vector<float> ring = std::vector<float>(kFifoSize, 0.0f);
  std::vector<float> mono, scratch;
  juce::LagrangeInterpolator interp;
  std::atomic<bool> opened{false}, flushRequested{false};
  std::atomic<double> devRate{48000.0};
  bool primed = false;
  double lastRatio = 1.0, fillAvg = -1.0;
};
