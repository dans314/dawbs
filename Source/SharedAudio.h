#pragma once
#include <array>
#include <atomic>
#include <cstdint>

/**
 * DawCastShm — プラグインと録画アプリが共有するリングバッファのレイアウト定義。
 *
 * POSIX 共有メモリ（shm_open / mmap）上に DawCastShm::Layout を配置して
 * 両プロセスが同じメモリを参照する。
 *
 * 所有権:
 *   プラグイン側（AudioRingBuffer）  : O_CREAT|O_RDWR で作成、shm_unlink で削除
 *   録画アプリ側（AudioReceiver）    : O_RDONLY で開く（readonly mmap）
 *
 * writePos のみを共有。readPos は各プロセスがローカルに保持する。
 * arm64 上の std::atomic<int> は常に lock-free（ハードウェア保証）。
 */
namespace DawCastShm {

// v3 (v0.6.3): sample counters so the recorder starts reading at the sample
// where you pressed record, and a bigger ring. A new name so a recorder from
// an older build (old layout) can never attach to it.
constexpr char kName[] = "dawbs_audio_shm_v3";
constexpr int kNumChannels = 2;
// ~21.8 s @ 48 kHz (10.9 s @ 96 kHz): how far the recorder can fall behind
// (slow start, a busy Mac) without losing audio. 8 MB of shared memory.
constexpr int kCapacitySamples = 1048576;

/**
 * 共有メモリ上に配置されるリングバッファのレイアウト。
 * 各フィールドを 64
 * バイトキャッシュラインに隔離してフォルスシェアリングを防ぐ。
 *
 * recordingStartMachTime:
 *   録画開始時に Plugin（AudioRingBuffer::setRecordingStart()）が
 *   mach_absolute_time() の値を書き込む。
 *   Recorder（AudioReceiver）が読み出し、映像と同じ物理クロックで
 *   音声 PTS を計算することで長時間録画でも A/V ズレが蓄積しない。
 *   0 = 録画未開始。
 */
struct Layout {
  std::atomic<int> writePos{0};
  std::array<char, 60> _pad1{}; // writePos を 64 バイトキャッシュラインに収める

  // 録画開始時の mach_absolute_time（ティック）。
  // arm64: uint64_t の std::atomic は常に lock-free。
  std::atomic<uint64_t> recordingStartMachTime{0};
  std::array<char, 56> _pad2{}; // recordingStartMachTime(8) + _pad2(56) = 64 バイト

  // DAW transport, written by the plugin every audio block: tempo, musical
  // position (quarter notes) at `transportMachTime`, play state, bar length.
  // Lets the recorder place zoom punches on beats / bars and show BPM.
  std::atomic<double> bpm{0.0};
  std::atomic<double> ppq{0.0};
  std::atomic<uint64_t> transportMachTime{0};
  std::atomic<int> playing{0};
  std::atomic<int> beatsPerBar{4};
  std::array<char, 32> _pad3{};

  // Samples written since the ring was created (never wraps), and its value
  // when record was pressed. The recorder opens the ring a moment after you
  // press record; these tell it how much it missed so it reads from the
  // start, and its timestamps stay true. (Before v0.6.3 it began at the
  // current position but stamped that sample as "record pressed", so the
  // sound ran early by however long the recorder took to start.)
  std::atomic<uint64_t> totalWritten{0};
  std::atomic<uint64_t> recordingStartTotal{0};
  std::array<char, 48> _pad4{};

  std::array<std::array<float, kCapacitySamples>, kNumChannels> samples{};
};

} // namespace DawCastShm
