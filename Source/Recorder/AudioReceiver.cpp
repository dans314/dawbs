#include "AudioReceiver.h"
#include "SharedAudio.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

// ─── Impl ─────────────────────────────────────────────────────────────────

struct AudioReceiver::Impl {
  int shmFd = -1;
  void *shmMapPtr = nullptr;
  const DawCastShm::Layout *layout = nullptr;

  // 各プロセスローカルの readPos。shm には書き込まない。
  int readPos = 0;
  int64_t skipped = 0; ///< samples since record was pressed that were already gone at open
};

// ─── コンストラクタ / デストラクタ ─────────────────────────────────────────

AudioReceiver::AudioReceiver() : impl(std::make_unique<Impl>()) {}
AudioReceiver::~AudioReceiver() { close(); }

// ─── open / close ──────────────────────────────────────────────────────────

bool AudioReceiver::open(const juce::String & /*shmName*/) {
  const size_t size = sizeof(DawCastShm::Layout);

  // プラグインが O_CREAT で作成済みの shm を読み取り専用で開く
  int fd = shm_open(DawCastShm::kName, O_RDONLY, 0);
  if (fd < 0) {
    juce::Logger::writeToLog(
        "AudioReceiver: shm_open failed: " + juce::String(strerror(errno)) +
        " (plugin may not have started shared memory yet)");
    return false;
  }

  // PROT_READ のみ — recorder は writePos を書かない（readPos はローカル管理）
  void *ptr = mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0);
  if (ptr == MAP_FAILED) {
    juce::Logger::writeToLog("AudioReceiver: mmap failed: " +
                             juce::String(strerror(errno)));
    ::close(fd);
    return false;
  }

  impl->shmFd = fd;
  impl->shmMapPtr = ptr;
  impl->layout = static_cast<const DawCastShm::Layout *>(ptr);

  // Read from the sample where record was pressed (the plugin writes the ring
  // from then on), not from "now": the recorder opens this a moment later,
  // and its timestamps count from the record press.
  const int wp = impl->layout->writePos.load();
  impl->readPos = wp;
  impl->skipped = 0;
  int64_t backlog = 0;
  if (impl->layout->recordingStartMachTime.load() != 0) {
    const uint64_t total = impl->layout->totalWritten.load();
    const uint64_t start = impl->layout->recordingStartTotal.load();
    backlog = total >= start ? (int64_t)(total - start) : 0;
    const int64_t keep = juce::jmin<int64_t>(backlog, DawCastShm::kCapacitySamples - 8192);
    impl->skipped = backlog - keep; // older than the ring holds: gone, but counted
    impl->readPos = (int)(((int64_t)wp - keep % DawCastShm::kCapacitySamples + DawCastShm::kCapacitySamples) %
                          DawCastShm::kCapacitySamples);
  }

  juce::Logger::writeToLog("AudioReceiver: shared memory opened, readPos=" + juce::String(impl->readPos) +
                           ", " + juce::String(backlog) + " samples since record was pressed" +
                           (impl->skipped > 0 ? " (" + juce::String(impl->skipped) + " too old, skipped)"
                                              : juce::String()));
  return true;
}

void AudioReceiver::close() {
  if (impl->shmMapPtr != nullptr) {
    munmap(impl->shmMapPtr, sizeof(DawCastShm::Layout));
    impl->shmMapPtr = nullptr;
  }
  if (impl->shmFd >= 0) {
    ::close(impl->shmFd);
    impl->shmFd = -1;
  }
  impl->layout = nullptr;
  impl->readPos = 0;
  impl->skipped = 0;
}

int64_t AudioReceiver::samplesSkippedAtOpen() const noexcept { return impl->skipped; }

// ─── read ──────────────────────────────────────────────────────────────────

int AudioReceiver::read(juce::AudioBuffer<float> &dest, int numSamples) {
  const auto *layout = impl->layout;
  if (layout == nullptr)
    return 0;

  const int wp = layout->writePos.load();
  const int rp = impl->readPos;
  const int avail =
      (wp - rp + DawCastShm::kCapacitySamples) % DawCastShm::kCapacitySamples;
  const int toRead = juce::jmin(numSamples, avail);

  if (toRead == 0)
    return 0;

  const int numCh =
      juce::jmin(DawCastShm::kNumChannels, dest.getNumChannels());
  for (int ch = 0; ch < numCh; ++ch) {
    float *dst = dest.getWritePointer(ch);
    const auto uch = static_cast<size_t>(ch);
    for (int i = 0; i < toRead; ++i)
      dst[i] = layout->samples[uch][static_cast<size_t>((rp + i) % DawCastShm::kCapacitySamples)];
  }

  impl->readPos = (rp + toRead) % DawCastShm::kCapacitySamples;
  return toRead;
}

double AudioReceiver::recordingStartSecs() const noexcept {
  const auto *layout = impl->layout;
  if (layout == nullptr)
    return 0.0;

  const uint64_t ticks =
      layout->recordingStartMachTime.load();
  if (ticks == 0)
    return 0.0;

  // mach_absolute_time ティックを秒に変換。
  // SCKの CMSampleBufferGetPresentationTimeStamp
  // も同じ変換を内部で行っているため 直接比較できる。
  static mach_timebase_info_data_t tbInfo{0, 0};
  if (tbInfo.denom == 0)
    mach_timebase_info(&tbInfo);

  const double nanos = static_cast<double>(ticks) * tbInfo.numer / tbInfo.denom;
  return nanos * 1e-9;
}

bool AudioReceiver::transportAt(double seconds, double &bpm, double &beatPosition,
                                int &beatsPerBar) const noexcept {
  const auto *layout = impl->layout;
  if (layout == nullptr || layout->playing.load() == 0)
    return false;
  bpm = layout->bpm.load();
  if (bpm <= 0.0)
    return false;
  static mach_timebase_info_data_t tb{0, 0};
  if (tb.denom == 0)
    mach_timebase_info(&tb);
  const double at =
      static_cast<double>(layout->transportMachTime.load()) * tb.numer / tb.denom * 1e-9;
  beatPosition = layout->ppq.load() + (seconds - at) * bpm / 60.0;
  beatsPerBar = layout->beatsPerBar.load();
  return true;
}
