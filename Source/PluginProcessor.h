#pragma once
#include "DSP/AudioRingBuffer.h"
#include "DSP/IPCClient.h"
#include "DSP/RecorderAppLauncher.h"
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

class DawCastProcessor : public juce::AudioProcessor, private juce::Timer {
public:
  DawCastProcessor();
  ~DawCastProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;

  using juce::AudioProcessor::processBlock;
  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return JucePlugin_Name; } // NOSONAR - base class signature requires const return type

  bool acceptsMidi() const override { return false; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 0.0; }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override { /* single preset – no-op */ }
  const juce::String getProgramName(int) override { return {}; } // NOSONAR - base class signature requires const return type
  void changeProgramName(int, const juce::String &) override { /* single preset – no-op */ }

  void getStateInformation(juce::MemoryBlock &destData) override;
  void setStateInformation(const void *data, int sizeInBytes) override;

  // ─── Editor から呼ばれる録画制御 ─────────────────────────────
  void startRecording(const IPCClient::StartParams &params);
  void stopRecording();

  bool isRecording() const noexcept { return recordingActive.load(); }
  bool isRecorderReady() const noexcept { return recorderReady.load(); }

  /** 録画開始時刻（juce::Time::currentTimeMillis()）。0 = 未録画。 */
  juce::int64 getRecordingStartTime() const noexcept {
    return recordingStartMs.load();
  }

  double getCurrentSampleRate() const noexcept { return currentSampleRate; }

  IPCClient &getIPCClient() noexcept { return ipcClient; }

  juce::String getOutputPath() const { return outputPath; }
  void setOutputPath(const juce::String &path) { outputPath = path; }

  /** キャプチャモード ("display" / "application" / "region") */
  juce::String getCaptureMode() const { return captureMode; }
  void setCaptureMode(const juce::String &mode) { captureMode = mode; }

  bool getUseProRes() const noexcept { return useProRes; }
  void setUseProRes(bool v) noexcept { useProRes = v; }

  // ── Output format preset ──────────────────────────────────
  enum FormatPreset {
    kLandscapeHD = 1, ///< 16:9 1920x1080 (YouTube)
    kLandscape4K = 2, ///< 16:9 3840x2160
    kVertical = 3,    ///< 9:16 1080x1920 (TikTok / Reels / Shorts)
    kSquare = 4,      ///< 1:1  1080x1080
    kPortrait = 5     ///< 4:5  1080x1350 (Instagram feed)
  };
  int getFormatPreset() const noexcept { return formatPreset; }
  void setFormatPreset(int id) noexcept {
    formatPreset = juce::jlimit(1, 5, id);
  }
  static void presetDimensions(int presetId, int &w, int &h) noexcept;

  /** true = crop to fill the frame, false = fit with black bars. */
  bool getFramingFill() const noexcept { return framingFill; }
  void setFramingFill(bool v) noexcept { framingFill = v; }

  // ── Editor project files written after each take ─────────
  bool getExportResolve() const noexcept { return exportResolve; }
  void setExportResolve(bool v) noexcept { exportResolve = v; }
  bool getExportPremiere() const noexcept { return exportPremiere; }
  void setExportPremiere(bool v) noexcept { exportPremiere = v; }

  // ── Fill framing focus box (centre 0..1 of capture, zoom 0.1..1) ──
  double getCropCentreX() const noexcept { return cropCentreX; }
  double getCropCentreY() const noexcept { return cropCentreY; }
  double getCropZoom() const noexcept { return cropZoom; }
  void setCrop(double cx, double cy, double zoom) noexcept {
    cropCentreX = juce::jlimit(0.0, 1.0, cx);
    cropCentreY = juce::jlimit(0.0, 1.0, cy);
    cropZoom = juce::jlimit(0.1, 1.0, zoom);
  }

  // ── Live preview of the capture source ────────────────────
  /** Editor calls this when it opens/closes or the capture mode changes. */
  void setPreviewWanted(bool wanted);
  /** Latest preview frame (may be invalid). serial changes per new frame. */
  juce::Image getPreviewFrame(int &serial) const;
  juce::String getPreviewMessage() const;

  // ── Audio level (peak since last call, 0..1+) ─────────────
  float takePeakLevel(int channel) noexcept {
    return peak[(size_t)juce::jlimit(0, 1, channel)].exchange(0.0f);
  }

  /** Last status line for the UI (errors, "Saved …"). */
  juce::String getStatusMessage(bool &isError) const;
  juce::File getLastTake() const;

  // ── Text overlay (burned into the video) ──────────────────
  juce::String getOverlayText() const { return overlayText; }
  void setOverlayText(const juce::String &t) { overlayText = t; }
  juce::String getOverlayPosition() const { return overlayPosition; }
  void setOverlayPosition(const juce::String &p) { overlayPosition = p; }
  int getOverlaySize() const noexcept { return overlaySize; }
  void setOverlaySize(int s) noexcept { overlaySize = juce::jlimit(1, 3, s); }

  /** ホストアプリ（DAW）の Bundle ID を返す。取得できない場合は空文字列。 */
  static juce::String getHostBundleID() noexcept;

private:
  AudioRingBuffer ringBuffer;
  IPCClient ipcClient;
  RecorderAppLauncher launcher;

  double currentSampleRate = 44100.0;
  std::atomic<bool> recordingActive{false};
  std::atomic<bool> recorderReady{false};
  std::atomic<juce::int64> recordingStartMs{0};
  juce::String outputPath;
  juce::String captureMode{"display"};
  bool useProRes{false};
  int formatPreset{kVertical};
  bool framingFill{true};
  juce::String overlayText;
  juce::String overlayPosition{"top"};
  int overlaySize{2};
  bool exportResolve{false};
  bool exportPremiere{false};
  double cropCentreX{0.5}, cropCentreY{0.5}, cropZoom{1.0};

  // UI-facing state written from the IPC thread
  mutable juce::SpinLock uiLock;
  juce::String statusMessage;
  bool statusIsError{false};
  juce::File lastTake;
  juce::Image previewFrame;
  juce::String previewMessage;
  std::atomic<int> previewSerial{0};
  std::atomic<bool> previewWanted{false};
  juce::String previewSentFor; // capture mode the recorder is previewing
  std::array<std::atomic<float>, 2> peak{};

  void handleStatus(const juce::String &json);
  void setStatusMessage(const juce::String &msg, bool isError);
  void syncPreview();
  static juce::String describeError(const juce::String &reason);

  // ── Connection keeper (1 s timer) ─────────────────────────
  // Reconnects to the recorder, relaunches it if it died or never answers,
  // and keeps the preview stream in step with the editor.
  void timerCallback() override;
  std::atomic<bool> relaunchScheduled{false};
  int failedConnects{0};

  // ── ダングリング防止 ─────────────────────────────────────
  // デストラクタで false にセットし、callAfterDelay 等の遅延ラムダが
  // 破棄済みの this を参照しないようにする。
  std::shared_ptr<std::atomic<bool>> alive{
      std::make_shared<std::atomic<bool>>(true)};

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastProcessor)
};
