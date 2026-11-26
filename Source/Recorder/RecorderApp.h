#pragma once
#include <atomic>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

class IPCServer;
class ScreenRecorder;
class CameraRecorder;
class EffectsEngine;
class AudioReceiver;
class FFmpegMuxer;
class OutputManager;
class RegionSelectorWindow;
class RecordingBorderWindow;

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

  const juce::String getApplicationName() override { return "DawCastRecorder"; }    // NOSONAR - must match JUCE base class signature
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

  // ── Quick edits ───────────────────────────────────────────
  std::unique_ptr<EffectsEngine> effects;
  double fadeSeconds = 0.0, bestPartSeconds = 0.0;
  bool fadingOut = false;

  /** Low-res live preview of the capture source for the plugin UI. */
  void startPreview(const juce::var &json);
  void stopPreview();
  void sendPreviewFrame(const uint8_t *bgra, int stride, int w, int h,
                        bool pipBubble);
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
  // Overlay kinds: 0 none, 1 camera, 2 window/screen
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
