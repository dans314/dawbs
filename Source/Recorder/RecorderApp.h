#pragma once
#include <atomic>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include "Reburn.h"
#include "MicInput.h"
#include "../Brand.h"

class IPCServer;
class ScreenRecorder;
class CameraRecorder;
class EffectsEngine;
class AudioReceiver;
class FFmpegMuxer;
class OutputManager;
class RegionSelectorWindow;
class RecordingBorderWindow;
class VideoFileSource;
class CameraBackground;

/**
 * RecorderApp
 *
 * DawCastRecorder のメインアプリケーションクラス。
 * - バックグラウンドで動作（Dock アイコン不要）
 * - IPCServer を起動してプラグインからの指示を待ち受ける
 * - ScreenRecorder / FFmpegMuxer / AudioReceiver を管理する
 */
class RecorderApp : public juce::JUCEApplication {
public:
  RecorderApp();
  ~RecorderApp() override;

  const juce::String getApplicationName() override { return "DawBSRecorder"; }    // NOSONAR - must match JUCE base class signature
  const juce::String getApplicationVersion() override { return "0.1.0"; }           // NOSONAR - must match JUCE base class signature
  // Each plugin instance launches its own recorder (on its own port); a
  // leftover recorder must never swallow a new launch.
  bool moreThanOneInstanceAllowed() override { return true; }

  void initialise(const juce::String &commandLine) override;
  void shutdown() override;
  void systemRequestedQuit() override;

private:
  /** IPC コマンドを処理する（メッセージスレッドで呼ばれる）。 */
  void handleCommand(const juce::String &jsonStr);

  /** IPC "start" コマンドのエントリポイント。
   *  captureMode=="region" の場合は RegionSelectorWindow を表示してから
   *  beginCapture() を呼ぶ（非同期）。それ以外は直接 beginCapture() を呼ぶ。 */
  void startCapture(const juce::var &json);

  /** RegionSelectorWindow
   * の選択完了コールバックから呼ばれる（またはdisplay/application時に直接呼ばれる）。
   *  regionX/Y/W/H はすべて 0 のとき EntireDisplay または Application
   * モードとして無視する。 */
  void beginCapture(const juce::var &json, int regionX, int regionY,
                    int regionW, int regionH);

  void stopCapture();
  /** "stop": fades out first when a fade is set, then stopCapture(). */
  void requestStop();
  static double hostNowSeconds();

  // ── Instant replay (rolling MPEG-TS segments) ─────────────
  static constexpr double kReplaySegmentSeconds = 10.0;
  struct ReplayTimer;
  std::unique_ptr<ReplayTimer> replayTimer;
  void rotateReplaySegment();
  void saveReplay();
  double replaySeconds = 0.0;
  juce::File replayDir;
  std::vector<juce::File> replaySegments;
  int replaySegmentIndex = 0;
  bool replaySaving = false;
  bool permissionRestartPending = false;
  void restartForPermission(int delayMs);

  // ── Static-screen frame repeat ────────────────────────────
  // ScreenCaptureKit only sends a frame when something on screen changes,
  // so a still window would give a video with almost no frames. The last
  // frame is kept and re-sent at the frame rate while the screen is idle.
  struct FrameRepeater;
  std::unique_ptr<FrameRepeater> frameRepeater;
  juce::SpinLock lastFrameLock;
  void *lastScreenFrame = nullptr; ///< retained CVPixelBufferRef
  std::atomic<double> lastScreenFrameMs{0.0};
  void writeScreenFrame(void *pixelBuffer, double hostSeconds);
  void setLastScreenFrame(void *pixelBuffer);
  juce::String lastBoundsSent; ///< preview capture area last told to the plugin

  // ── Pause / resume ────────────────────────────────────────
  void pauseCapture();
  void resumeCapture();
  bool paused = false;

  // ── File names ────────────────────────────────────────────
  juce::String fileBase; ///< e.g. "Night Drive 140BPM - DAWBS"

  // ── WAV export (exact audio of the take) + replay audio ring ──
  bool exportWav = false;
  juce::CriticalSection wavLock;
  std::unique_ptr<juce::AudioFormatWriter> wavWriter;
  juce::File currentWavFile;
  juce::AudioBuffer<float> replayAudio; ///< last replaySeconds + margin
  int replayAudioPos = 0;
  juce::int64 replayAudioFilled = 0;
  void tapAudio(const juce::AudioBuffer<float> &written, double takeSeconds);

  // ── Camera as its own file (for editing in post) ──────────
  std::unique_ptr<FFmpegMuxer> cameraMuxer;
  juce::CriticalSection cameraMuxLock;
  bool cameraFileWanted = false;
  std::atomic<bool> cameraMuxOpen{false};
  juce::File cameraFile;
  void writeCameraFile(const uint8_t *bgra, int stride, int w, int h, double ts);

  // ── Follow mode: the whole screen (Fit) as a second file ──
  std::unique_ptr<FFmpegMuxer> fullMuxer;
  juce::CriticalSection fullMuxLock;
  bool fullFileWanted = false;
  std::atomic<bool> fullMuxOpen{false};
  juce::File fullFile;
  int fullLongSide = 1920, fullFps = 60;
  dawcast::SourceCrop fullSourceCrop;
  juce::File takeBaseDir; ///< the chosen save folder (a take may write into a subfolder of it)

  // ── EXTRA (v0.6) ─────────────────────────────────────────
  /** CAMERA BG: blur / remove / replace behind you (preview + recording). */
  std::unique_ptr<CameraBackground> cameraBg;
  void configureCameraBg(const juce::var &json);
  /** CLICKS: ripples. The mouse button is polled with each screen frame. */
  std::atomic<bool> clickRipplesOn{false};
  bool mouseWasDown = false;
  /** BRAND KIT for this take (lower third / intro / end card). */
  dawcast::BrandKit brandKit;
  juce::Image brandLogo;
  dawcast::SafeZone brandZone;
  /** COLLECT ALL: full screen + camera (existing files) + voice WAV + mouse path. */
  bool collectAll = false;
  bool lastTakeHadCards = false; ///< this take has a brand intro / end card
  juce::File voiceFile, mouseFile;
  juce::CriticalSection voiceLock;
  std::unique_ptr<juce::AudioFormatWriter> voiceWriter;
  double voiceStartHost = -1.0;
  juce::CriticalSection mouseLock;
  struct MousePoint { double t; float x, y; bool down; };
  std::vector<MousePoint> mousePath;
  double takeStartHost = -1.0, lastMouseLogTs = -1.0;
  void tapVoice(const float *mono, int n, double hostSeconds);
  void finishCollectAll(juce::StringArray &extra);

  // ── DAW project name (SessionDetect), looked up off the message thread ──
  juce::CriticalSection sessionLock;
  juce::String cachedSession, cachedSessionBundle;
  juce::uint32 cachedSessionMs = 0;
  std::atomic<bool> sessionLookupRunning{false};
  void lookupSessionAsync(const juce::String &bundleId);
  juce::String sessionNameNow(const juce::String &bundleId);
  void writeFullFile(const uint8_t *bgra, int stride, int w, int h, double ts);
  bool writeWavSection(const juce::File &source, const juce::File &dest, double start,
                       double length);
  bool writeReplayWav(const juce::File &dest, double seconds);

  // ── One file per app: clean master + per-app text layers ──
  bool perAppExport = false;
  bool exportHevc = false;
  int exportSizeMode = 2;
  juce::File masterFile;
  std::vector<Reburn::Variant> pendingVariants;
  void finishPerApp(double tookSeconds);
  void reportDone(const juce::File &take, const juce::StringArray &extra);
  /** Trim silence: saves "<take> - TRIMMED" with silent stretches cut out. */
  // ── Audio file format + container (v0.5.12) ──
  int audioFormatSel = 1; ///< 1 WAV, 2 FLAC, 3 MP3 320
  int containerSel = 0;   ///< 0 MP4, 1 MKV, 2 MKV + MP4 copy
  /** Where a recorded WAV ends up after conversion (same name, new extension). */
  juce::File audioOutName(const juce::File &wav) const;
  /** Blocking: WAV -> FLAC / MP3 (deletes the WAV on success). Background threads only. */
  static juce::File convertAudio(const juce::File &wav, int format);
  void convertAudioAsync(const juce::File &wav);
  /** Returns true if a trim job started (it then converts `wavSource` itself when done). */
  bool makeTrimmed(const juce::File &take, const std::vector<float> &energy,
                   const juce::File &wavSource);
  bool writeWavParts(const juce::File &source, const juce::File &dest,
                     const std::vector<std::pair<double, double>> &parts);

  // ── Quick edits ───────────────────────────────────────────
  std::unique_ptr<EffectsEngine> effects;
  double fadeSeconds = 0.0, trimLeadSeconds = 0.0;
  bool fadingOut = false;

  /** Low-res live preview of the capture source for the plugin UI. */
  void startPreview(const juce::var &json);
  void stopPreview();
  void sendPreviewFrame(const uint8_t *bgra, int stride, int w, int h,
                        bool pipBubble, bool withAlpha = false);
  /** Starts/stops the camera to match what preview + recording need. */
  void updateCamera();
  /** Replies with on-screen windows and connected cameras. */
  void listSources();
  void handleCaptureError(const juce::String &reason, bool fromPreview);

  /** Quits if no plugin connects soon after launch, or once it leaves. */
  struct Watchdog;
  std::unique_ptr<Watchdog> watchdog;
  std::unique_ptr<juce::FileLogger> fileLogger;

  // ─── コンポーネント ───────────────────────────────────────────
  std::unique_ptr<IPCServer> ipcServer;
  std::unique_ptr<ScreenRecorder> screenRecorder;
  std::unique_ptr<ScreenRecorder> previewRecorder;
  std::unique_ptr<CameraRecorder> cameraRecorder;
  /** Second screen stream for a window / screen overlay (picture-in-picture). */
  std::unique_ptr<ScreenRecorder> overlayRecorder;
  /** Looping video file as the overlay bubble. */
  std::unique_ptr<VideoFileSource> videoSource;
  juce::File previewVideoFile, recordingVideoFile;
  void updateVideoSource();
  juce::Image overlayStillImage; ///< "image" overlay for the recording
  // Overlay kinds: 0 none, 1 camera, 2 window/screen, 3 image, 4 video file
  std::atomic<int> previewOverlayKind{0}, recordingOverlayKind{0};
  juce::String previewOverlayMode, recordingOverlayMode, overlayStreamKey;
  uint32_t previewOverlayWindow = 0, recordingOverlayWindow = 0;
  void updateOverlayStream();
  juce::String previewMode, previewBundleId, previewKey;
  std::string previewCameraId, recordingCameraId;
  std::atomic<bool> previewFromCamera{false}, previewPip{false};
  std::atomic<bool> recordingFromCamera{false}, recordingPip{false};
  std::atomic<bool> followMouse{false};
  std::atomic<double> lastPreviewSentMs{0.0}, lastPipPreviewMs{0.0};
  std::atomic<bool> previewEncoding{false};
  std::unique_ptr<AudioReceiver> audioReceiver;
  std::unique_ptr<FFmpegMuxer> ffmpegMuxer;
  std::unique_ptr<MicInput> micInput; ///< voice mic, open only during a take
  std::unique_ptr<OutputManager> outputManager;
  std::unique_ptr<RegionSelectorWindow> regionSelector;
  std::unique_ptr<RecordingBorderWindow> recordingBorder;

  // ─── 音声ポンプスレッド ───────────────────────────────────────
  struct AudioPumpThread;
  std::unique_ptr<AudioPumpThread> audioPump;

  // ─── 状態 ─────────────────────────────────────────────────────
  std::atomic<bool> recordingActive{false};
  juce::File currentOutputFile;
  int currentWidth = 1920, currentHeight = 1080, currentFps = 60;
  double currentSampleRate = 48000.0;
  juce::CriticalSection muxerLock; ///< frameCallback とポンプスレッドの排他

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RecorderApp)
};
