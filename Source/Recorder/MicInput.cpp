#include "MicInput.h"
#include <algorithm>
#include <cmath>

MicInput::MicInput() = default;

MicInput::~MicInput() { close(); }

std::vector<MicInput::InputDevice> MicInput::listInputs() {
  std::vector<InputDevice> out;
  juce::AudioDeviceManager dm;
  juce::OwnedArray<juce::AudioIODeviceType> types;
  dm.createAudioDeviceTypes(types);
  for (auto *t : types) {
    t->scanForDevices();
    for (const auto &n : t->getDeviceNames(true)) {
      if (std::any_of(out.begin(), out.end(), [&](const InputDevice &d) { return d.name == n; }))
        continue;
      InputDevice d;
      d.name = n;
      // Creating the device object doesn't open it: it only reads its inputs.
      if (std::unique_ptr<juce::AudioIODevice> dev{t->createDevice({}, n)})
        d.channels = dev->getInputChannelNames();
      out.push_back(d);
    }
  }
  return out;
}

bool MicInput::open(const juce::String &deviceName, int channel) {
  close();
  manager = std::make_unique<juce::AudioDeviceManager>();
  // 2 inputs max (a stereo interface pair is summed to mono), no outputs.
  const juce::String err = manager->initialise(2, 0, nullptr, false);
  if (err.isNotEmpty()) {
    juce::Logger::writeToLog("DawBS mic: init failed: " + err);
    manager.reset();
    return false;
  }
  auto setup = manager->getAudioDeviceSetup();
  setup.inputDeviceName = deviceName;
  setup.outputDeviceName = {};
  setup.useDefaultInputChannels = channel < 0;
  if (channel >= 0) { // just the input the mic is plugged into
    setup.inputChannels.clear();
    setup.inputChannels.setBit(channel);
  }
  setup.useDefaultOutputChannels = false;
  setup.outputChannels.clear();
  const juce::String err2 = manager->setAudioDeviceSetup(setup, true);
  if (err2.isNotEmpty() || manager->getCurrentAudioDevice() == nullptr) {
    juce::Logger::writeToLog("DawBS mic: can't open '" + deviceName + "': " + err2);
    manager.reset();
    return false;
  }
  manager->addAudioCallback(this);
  opened = true;
  juce::Logger::writeToLog("DawBS mic: " + deviceName + (channel >= 0 ? " input " + juce::String(channel + 1) : juce::String()) + " at " +
                           juce::String(manager->getCurrentAudioDevice()->getCurrentSampleRate()) + " Hz");
  return true;
}

void MicInput::close() {
  if (manager != nullptr) {
    manager->removeAudioCallback(this);
    manager->closeAudioDevice();
    manager.reset();
  }
  opened = false;
}

void MicInput::startTake() { flushRequested = true; }

void MicInput::audioDeviceAboutToStart(juce::AudioIODevice *d) {
  if (d != nullptr) {
    devRate = d->getCurrentSampleRate();
    mono.assign((size_t)juce::jmax(16, d->getCurrentBufferSizeSamples()) * 2, 0.0f);
  }
}

void MicInput::audioDeviceIOCallbackWithContext(const float *const *in, int numIn, float *const *out,
                                                int numOut, int n,
                                                const juce::AudioIODeviceCallbackContext &) {
  for (int ch = 0; ch < numOut; ++ch)
    if (out[ch] != nullptr)
      juce::FloatVectorOperations::clear(out[ch], n);
  if (n <= 0 || numIn <= 0)
    return;
  if ((int)mono.size() < n)
    return; // (never: sized in aboutToStart)
  int used = 0;
  juce::FloatVectorOperations::clear(mono.data(), n);
  for (int ch = 0; ch < numIn; ++ch)
    if (in[ch] != nullptr) {
      juce::FloatVectorOperations::add(mono.data(), in[ch], n);
      ++used;
    }
  if (used > 1)
    juce::FloatVectorOperations::multiply(mono.data(), 1.0f / (float)used, n);
  push(mono.data(), n);
}

void MicInput::push(const float *src, int n) {
  int s1, n1, s2, n2;
  fifo.prepareToWrite(n, s1, n1, s2, n2); // when full, the newest samples are dropped
  if (n1 > 0)
    std::copy(src, src + n1, ring.data() + s1);
  if (n2 > 0)
    std::copy(src + n1, src + n1 + n2, ring.data() + s2);
  fifo.finishedWrite(n1 + n2);
}

void MicInput::pull(float *dst, int n, double targetRate) {
  std::fill(dst, dst + n, 0.0f);
  if (n <= 0 || targetRate <= 0.0)
    return;
  const double rate = devRate.load();
  if (flushRequested.exchange(false)) {
    fifo.finishedRead(fifo.getNumReady());
    primed = false;
    fillAvg = -1.0;
    interp.reset();
  }
  // Keep about 50 ms queued: enough to ride out the device's block size,
  // little enough that the voice isn't noticeably late.
  const double target = juce::jmax(0.05 * rate, 1024.0);
  const int ready = fifo.getNumReady();
  if (!primed) {
    if (ready < (int)target)
      return; // still filling: silence
    fifo.finishedRead(ready - (int)target); // start exactly `target` behind
    primed = true;
    fillAvg = target;
  }
  // Drift: nudge the resampling ratio (at most 0.5 %, inaudible) so the
  // queue stays near `target` however the two clocks wander.
  const double now = fifo.getNumReady();
  fillAvg = fillAvg < 0.0 ? now : fillAvg + 0.02 * (now - fillAvg);
  // Only when hopelessly behind (FIFO nearly full): jump. A shorter stall of
  // the pump is replayed from the queue, the same as the master's backlog.
  if (now > target + 3.0 * rate) {
    fifo.finishedRead((int)(now - target));
    fillAvg = target;
    interp.reset();
  }
  const double correction = juce::jlimit(-0.005, 0.005, 0.002 * (fillAvg - target) / target);
  const double ratio = rate / targetRate * (1.0 + correction);
  lastRatio = ratio;

  const int need = (int)std::ceil(n * ratio) + 8;
  const int have = juce::jmin(need, fifo.getNumReady());
  if (have < 8) { // ran dry: start over (silence until refilled)
    primed = false;
    interp.reset();
    return;
  }
  if ((int)scratch.size() < need)
    scratch.resize((size_t)need);
  int s1, n1, s2, n2;
  fifo.prepareToRead(have, s1, n1, s2, n2);
  std::copy(ring.data() + s1, ring.data() + s1 + n1, scratch.data());
  if (n2 > 0)
    std::copy(ring.data() + s2, ring.data() + s2 + n2, scratch.data() + n1);
  // Produce only as many outputs as the input we have covers.
  const int outN = juce::jmin(n, (int)std::floor((have - 4) / ratio));
  const int consumed = outN > 0 ? interp.process(ratio, scratch.data(), dst, outN) : 0;
  fifo.finishedRead(juce::jlimit(0, have, consumed));
  if (outN < n) { // short: re-prime next time rather than drift into clicks
    primed = false;
    interp.reset();
  }
}
