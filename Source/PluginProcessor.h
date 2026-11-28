#pragma once
#include "DSP/AudioRingBuffer.h"
#include "DSP/IPCClient.h"
#include "DSP/RecorderAppLauncher.h"
#include "Caption.h"
#include "QuickEdits.h"
#include "Recorder/VoiceDuck.h"
#include <array>
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>

class DawCastProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorParameter::Listener,
                         private juce::Timer,
                         private juce::AsyncUpdater {
public:
  DawCastProcessor();
  ~DawCastProcessor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;

  using juce::AudioProcessor::processBlock;
  void processBlock(juce::AudioBuffer<float> &, juce::MidiBuffer &) override;

  juce::AudioProcessorEditor *createEditor() override;
  bool hasEditor() const override { return true; }
  bool isBusesLayoutSupported(const BusesLayout &layouts) const override;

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

  // ─── Undo (from the DAW, the window's buttons, or Cmd+Z) ───────
  // Every settled change to the settings is kept as a snapshot and announced
  // to the DAW as a move of the "Edit step" parameter, inside a gesture. The
  // DAW puts that on its own undo list; when you undo there it sets the step
  // back and the matching snapshot is restored here.
  /** Editor calls this a few times a second (message thread). */
  void pollEditHistory();
  bool canUndo() const;
  bool canRedo() const;
  void undo();
  void redo();
  /** Changes each time a snapshot was restored (the editor re-syncs then). */
  int getRestoreSerial() const noexcept { return restoreSerial; }

  // ─── Editor から呼ばれる録画制御 ─────────────────────────────
  void startRecording(const IPCClient::StartParams &params);
  /** Builds the start command from the current settings and starts a take
 */
  void startRecordingFromSettings();
  /** Asks the recorder to stop; audio keeps flowing until it confirms (so a
   *  fade-out has sound). */
  void stopRecording();
  bool isStopping() const noexcept { return stopping.load(); }


  // ── Quick edits + export (visualizer, watermark, title, fades, apps, name…) ──
  dawcast::QuickEdits getQuickEdits() const { return quickEdits; }
  void setQuickEdits(const dawcast::QuickEdits &q) {
    const bool keysChanged = q.hotkeys != quickEdits.hotkeys;
    const bool camBgChanged = q.camBg != quickEdits.camBg || q.camBgImage != quickEdits.camBgImage ||
                              q.camBgColour != quickEdits.camBgColour;
    quickEdits = q;
    micSourceRt.store(q.micSource); // the audio thread reads these, not quickEdits
    duckDbRt.store(dawcast::duckDbFor(q.micDuck));
    micGainRt.store(q.micGainDb);
    if (keysChanged)
      sendHotkeys();
    if (camBgChanged)
      syncPreview(); // the recorder applies the camera background to the preview too
  }
  // ── Input level for the recording (the DAW's own output is untouched) ──
  float getInputGainDb() const noexcept { return inputGainDb.load(); }
  void setInputGainDb(float db) noexcept { inputGainDb.store(juce::jlimit(-24.0f, 12.0f, db)); }
  bool getLimiter() const noexcept { return limiterOn.load(); }
  void setLimiter(bool on) noexcept { limiterOn.store(on); }
  /** True for ~2 s after the (gained) input went over 0 dBFS. */
  bool isClipping() const noexcept {
    return juce::Time::getMillisecondCounter() - lastClipMs.load() < 2000;
  }

  // ── Record with count-in (button, shortcut): works without the window ──
  /** Starts after the count-in (or now), or cancels a running count-in. */
  void startWithCountdown();
  void cancelCountdown() noexcept { countdownEndMs.store(0); }
  juce::int64 getCountdownEndMs() const noexcept { return countdownEndMs.load(); }

  /** Tells the recorder which global shortcuts to register. */
  void sendHotkeys();

  // ── Live DAW transport + audio for the preview ────────────
  double getHostBpm() const noexcept { return hostBpm.load(); }
  double getHostBeat() const noexcept { return hostBeat.load(); }
  bool isHostPlaying() const noexcept { return hostPlaying.load(); }
  int getHostBeatsPerBar() const noexcept { return hostBeatsPerBar.load(); }
  /** Copies the latest `n` mono samples (oldest first) for the visualizer. */
  void copyPreviewAudio(float *dest, int n, float *side = nullptr) const noexcept;

  bool isRecording() const noexcept { return recordingActive.load(); }

  // ── Pause / resume ────────────────────────────────────────
  void pauseRecording();
  void resumeRecording();
  bool isPaused() const noexcept { return paused.load(); }
  /** Recorded time so far, paused stretches left out (ms). */
  juce::int64 getElapsedMs() const noexcept;

  /** Asks the recorder for the DAW's project name (it can read the DAW's
   *  window title; a sandboxed plug-in can't). */
  void requestSessionInfo();
  /** "<session> <bpm>BPM - DAWBS", or the user's own name. */
  juce::String currentFileBase() const;
  juce::String autoFileBase() const;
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

  // ── Output format (aspect) + quality ──────────────────────
  enum FormatPreset {
    kLandscape = 1, ///< 16:9 (YouTube)
    kVertical = 3,  ///< 9:16 (TikTok / Reels / Shorts)
    kSquare = 4,    ///< 1:1
    kPortrait = 5,  ///< 4:5 (Instagram feed)
    kFree = 6       ///< any size: typed in, or drawn on the live preview
  };
  int getFormatPreset() const noexcept { return formatPreset; }
  void setFormatPreset(int id) noexcept {
    formatPreset = (id == 2) ? kLandscape : juce::jlimit(1, 6, id);
  }
  /** Short side in pixels: 720, 1080, 1440 (2K) or 2160 (4K). */
  int getQuality() const noexcept { return quality; }
  void setQuality(int q) noexcept {
    const int old = quality;
    quality = (q == 720 || q == 1440 || q == 2160) ? q : 1080;
    if (formatPreset == kFree && old != quality) // keep the free shape, new size
      setCustomSize(juce::roundToInt(customW * (double)quality / old),
                    juce::roundToInt(customH * (double)quality / old));
  }
  /** Free format size (even, 128..4096 px). */
  int getCustomWidth() const noexcept { return customW; }
  int getCustomHeight() const noexcept { return customH; }
  void setCustomSize(int w, int h) noexcept {
    auto even = [](int v) { return juce::jlimit(128, 4096, v) & ~1; };
    customW = even(w);
    customH = even(h);
  }
  static void outputDimensions(int preset, int quality, int &w, int &h) noexcept;
  void getOutputSize(int &w, int &h) const noexcept {
    if (formatPreset == kFree) {
      w = customW;
      h = customH;
      return;
    }
    outputDimensions(formatPreset, quality, w, h);
  }

  // ── Capture source details ────────────────────────────────
  juce::int64 getWindowId() const noexcept { return windowId; }
  juce::String getWindowLabel() const { return windowLabel; }
  void setWindow(juce::int64 id, const juce::String &label) {
    windowId = id;
    windowLabel = label;
  }
  juce::String getCameraId() const { return cameraId; }
  juce::String getCameraLabel() const { return cameraLabel; }
  void setCamera(const juce::String &id, const juce::String &label) {
    cameraId = id;
    cameraLabel = label;
  }
  /** Screen mode: which display (0 = where the DAW is). */
  juce::int64 getDisplayId() const noexcept { return displayId; }
  juce::String getDisplayLabel() const { return displayLabel; }
  void setDisplay(juce::int64 id, const juce::String &label) {
    displayId = id;
    displayLabel = label;
  }
  juce::Array<juce::var> getDisplays() const;
  /** Desktop area (global points) the live preview shows; empty if unknown. */
  juce::Rectangle<double> getCaptureBounds() const;
  /** Snap the focus box to a grid (thirds / eighths). */
  bool getSnapToGrid() const noexcept { return snapToGrid; }
  void setSnapToGrid(bool v) noexcept { snapToGrid = v; }

  /** Ask the recorder for windows + cameras; result arrives via getSources. */
  void requestSources();
  /** serial increments each time a new list arrives. */
  void getSources(juce::Array<juce::var> &windows, juce::Array<juce::var> &cameras,
                  int &serial) const;
  /** Audio inputs the recorder can open: {name, inputs[]} (arrive with the sources). */
  juce::Array<juce::var> getMics() const;
  /** MIC from a DAW track: is a track routed into the sidechain, and is it
   *  sending sound (within the last 2 s)? */
  bool isSidechainConnected() const noexcept { return sidechainConnected.load(); }
  bool isVoiceSignal() const noexcept {
    return juce::Time::getMillisecondCounter() - lastVoiceMs.load() < 2000;
  }

  // ── Camera bubble (picture-in-picture) ────────────────────
  /** Overlay bubble on top of the main source: "off" | "camera" | "image" | "video" */
  juce::String getOverlaySource() const { return overlaySource; }
  void setOverlaySource(const juce::String &s) { overlaySource = s; }
  /** Image / video file for the bubble. */
  juce::String getOverlayFile() const { return overlayFile; }
  void setOverlayFile(const juce::String &path);
  juce::Image getOverlayImage() const { return overlayImage; }
  /** True when an overlay is actually composited (camera can't overlay itself). */
  bool getPipEnabled() const noexcept {
    if (overlaySource == "camera")
      return captureMode != "camera";
    if (overlaySource == "image" || overlaySource == "video")
      return juce::File(overlayFile).existsAsFile();
    return false;
  }
  int getPipCorner() const noexcept { return pipCorner; }
  void setPipCorner(int c) noexcept {
    pipCorner = juce::jlimit(0, 3, c);
    pipPosX = pipPosY = -1.0; // a corner choice replaces a dragged position
  }
  /** Dragged bubble centre (fractions of the frame); < 0 = use the corner. */
  double getPipPosX() const noexcept { return pipPosX; }
  double getPipPosY() const noexcept { return pipPosY; }
  void setPipPos(double x, double y) noexcept {
    pipPosX = juce::jlimit(0.0, 1.0, x);
    pipPosY = juce::jlimit(0.0, 1.0, y);
  }
  int getPipSize() const noexcept { return pipSize; }   ///< 1 S, 2 M, 3 L
  void setPipSize(int s) noexcept { pipSize = juce::jlimit(1, 3, s); }
  bool getPipCircle() const noexcept { return pipCircle; }
  void setPipCircle(bool v) noexcept { pipCircle = v; }
  static double pipSizeFraction(int level) noexcept {
    return level == 1 ? 0.22 : level == 3 ? 0.40 : 0.30;
  }
  juce::Image getPipPreviewFrame() const;

  // ── Caption style (font, size, colour, box, outline, shadow, position) ──
  dawcast::TextStyle getTextStyle() const { return textStyle; }
  void setTextStyle(const dawcast::TextStyle &s) { textStyle = s; }

  /** Fill only: the focus box follows the mouse while recording. */
  bool getFollowMouse() const noexcept { return followMouse; }
  void setFollowMouse(bool v) noexcept { followMouse = v; }

  /** true = crop to fill the frame, false = fit with black bars. */
  bool getFramingFill() const noexcept { return framingFill; }
  void setFramingFill(bool v) noexcept { framingFill = v; }


  // ── Fill framing focus box (centre 0..1 of capture, zoom 0.1..1) ──
  double getCropCentreX() const noexcept { return cropCentreX; }
  double getCropCentreY() const noexcept { return cropCentreY; }
  double getCropZoom() const noexcept { return cropZoom; }
  void setCrop(double cx, double cy, double zoom) noexcept {
    cropCentreX = juce::jlimit(0.0, 1.0, cx);
    cropCentreY = juce::jlimit(0.0, 1.0, cy);
    cropZoom = juce::jlimit(0.1, 1.0, zoom);
  }

  /** Skin (also saved user-wide; this copy travels with the project). */
  int getSkin() const noexcept { return skin; }
  bool getSkinDark() const noexcept { return skinDark; }
  void setSkin(int s, bool dark) noexcept { skin = s; skinDark = dark; }

  /** Editor width the user last scaled the window to. */
  int getEditorWidth() const noexcept { return editorWidth; }
  void setEditorWidth(int w) noexcept { editorWidth = w; }

  // ── Live preview of the capture source ────────────────────
  /** Editor calls this when it opens/closes or the capture mode changes. */
  void setPreviewWanted(bool wanted);
  /** Re-checks what the preview should show (call when recording starts / stops). */
  void refreshPreviewStream() { syncPreview(); }
  /** A note under the output preview (e.g. which preset was applied). */
  void showStatus(const juce::String &msg) { setStatusMessage(msg, false); }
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

  /** ホストアプリ（DAW）の Bundle ID を返す。取得できない場合は空文字列。 */
  static juce::String getHostBundleID() noexcept;

private:
  // ── Undo history ──
  void parameterValueChanged(int index, float newValue) override;
  void parameterGestureChanged(int, bool) override {}
  juce::MemoryBlock editSnapshot() const; ///< settings only (no window size)
  void restoreSnapshot(const juce::MemoryBlock &m);
  void publishStep(int step);
  struct EditSnap {
    int step;
    juce::MemoryBlock data;
  };
  static constexpr int kMaxEditStep = 100000, kMaxSnaps = 300;
  juce::AudioParameterInt *editParam = nullptr;
  std::vector<EditSnap> editHistory;
  int currentStep = 0, restoreSerial = 0;
  juce::MemoryBlock lastSeenState;
  bool editPending = false;
  juce::uint32 editChangedMs = 0;
  std::atomic<int> requestedStep{-1};
  std::atomic<bool> publishingStep{false};

  AudioRingBuffer ringBuffer;
  IPCClient ipcClient;
  RecorderAppLauncher launcher;

  double currentSampleRate = 44100.0;
  std::atomic<bool> recordingActive{false};
  std::atomic<bool> recorderReady{false};
  std::atomic<juce::int64> recordingStartMs{0};
  juce::String outputPath;
  juce::String captureMode{"display"}; // the whole screen by default (v0.5.12)
  bool useProRes{false};
  int formatPreset{kVertical};
  int quality{1080};
  int customW{1080}, customH{1350};
  bool followMouse{false};
  juce::int64 windowId{0};
  juce::String windowLabel, cameraId, cameraLabel;
  juce::String overlaySource{"off"};
  juce::String overlayFile;
  juce::String recorderSessionName; ///< from the recorder ("session" status)
  juce::int64 displayId{0};
  juce::String displayLabel;
  bool snapToGrid{false};
  juce::Array<juce::var> sourceDisplays;
  juce::Rectangle<double> captureBounds;
  juce::Image overlayImage;
  int editorWidth{0};
  int skin{0};
  bool skinDark{false};
  std::atomic<bool> paused{false};
  std::atomic<float> inputGainDb{0.0f};
  std::atomic<bool> limiterOn{true};
  std::atomic<juce::uint32> lastClipMs{0};
  std::atomic<juce::int64> countdownEndMs{0};
  void playSound(const char *name);
  std::atomic<juce::int64> pausedAtMs{0}, pausedTotalMs{0};
  dawcast::QuickEdits quickEdits;
  std::atomic<bool> stopping{false}, autoStarted{false};
  std::atomic<double> hostBpm{0.0}, hostBeat{0.0};
  std::atomic<bool> hostPlaying{false}, lastHostPlaying{false};
  std::atomic<int> hostBeatsPerBar{4};
  std::array<float, 8192> previewAudio{}, previewSide{}; // mid + side (L-R)/2 for the vectorscope
  std::atomic<int> previewWrite{0};
public:
  /** Editors open (the preview audio copy is skipped while none is: saves
   *  work on the master of a heavy session). */
  std::atomic<int> editorsOpen{0};
private:
  float cachedGainDb = 0.0f, cachedGain = 1.0f; // audio thread only
  void handleAsyncUpdate() override; // DAW play / stop → auto record
  int pipCorner{1};
  double pipPosX{-1.0}, pipPosY{-1.0};
  int pipSize{2};
  bool pipCircle{true};
  dawcast::TextStyle textStyle;
  juce::Array<juce::var> sourceWindows, sourceCameras;
  juce::Array<juce::var> sourceMics;
  // Voice from a DAW track (sidechain bus), mixed + ducked into the recording
  juce::AudioBuffer<float> recordMix;
  std::vector<float> voiceMono;
  dawcast::VoiceDucker voiceDucker;
  std::atomic<int> micSourceRt{0};
  std::atomic<float> duckDbRt{-12.0f}, micGainRt{0.0f};
  std::atomic<bool> sidechainConnected{false};
  std::atomic<juce::uint32> lastVoiceMs{0};
  std::atomic<int> sourcesSerial{0};
  juce::Image pipPreviewFrame;
  bool framingFill{true};
  juce::String overlayText;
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
