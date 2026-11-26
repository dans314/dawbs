#include "RecorderApp.h"
#include "../SharedAudio.h"
#include "AudioReceiver.h"
#include "CameraRecorder.h"
#include "ClipTools.h"
#include "EffectsEngine.h"
#include <mach/mach_time.h>
#include "FFmpegMuxer.h"
#include "IPCServer.h"
#include "OutputManager.h"
#include "RecordingBorderWindow.h"
#include "RegionSelectorWindow.h"
#include "ScreenRecorder.h"
#include "../PreviewProtocol.h"
#include "../Caption.h"

#include <ApplicationServices/ApplicationServices.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>

// ─── 音声ポンプスレッド ────────────────────────────────────────────
// AudioReceiver をポーリングして FFmpegMuxer に流す専用スレッド。

struct RecorderApp::AudioPumpThread : public juce::Thread {
  AudioPumpThread(AudioReceiver &ar, FFmpegMuxer &fm, EffectsEngine &fx,
                  juce::CriticalSection &lock, double recStartSecs, double sr)
      : juce::Thread("DawCast Audio Pump"), receiver(ar), muxer(fm), effects(fx),
        muxerLock(lock), recordingStartSecs(recStartSecs), sampleRate(sr) {}

  void run() override {
    juce::AudioBuffer<float> buf(DawCastShm::kNumChannels, 1024);
    int64_t samplesRead = 0; // 録画開始後に読み出した累積サンプル数

    while (!threadShouldExit()) {
      const int got = receiver.read(buf, 1024);
      if (got > 0) {
        // このチャンクの先頭サンプルが「録画開始から何秒後か」を計算し、
        // recordingStartSecs（= Plugin 側の mach_absolute_time を秒変換した値）
        // に加算する。映像 PTS の原点（同一クロック）と揃うため A/V ズレゼロ。
        const double chunkHostTimeSecs =
            recordingStartSecs + static_cast<double>(samplesRead) / sampleRate;
        samplesRead += got;

        juce::AudioBuffer<float> chunk(buf.getArrayOfWritePointers(),
                                       DawCastShm::kNumChannels, got);
        effects.pushAudio(chunk, chunkHostTimeSecs);
        juce::ScopedLock sl(muxerLock);
        muxer.writeAudioSamples(chunk, chunkHostTimeSecs);
      } else {
        juce::Thread::sleep(5);
      }
    }
  }

  AudioReceiver &receiver;
  FFmpegMuxer &muxer;
  EffectsEngine &effects;
  juce::CriticalSection &muxerLock;
  double recordingStartSecs; // mach_absolute_time を秒変換した録画開始時刻
  double sampleRate;
};

// ─── Caption overlay rendering ────────────────────────────────────
// Renders the plugin's text-overlay into a full-canvas premultiplied BGRA
// image once per recording; FFmpegMuxer blends it into every frame.
// Placement keeps text out of the zones TikTok / Reels / Shorts cover with
// their own UI (top bar, and the caption + buttons area at the bottom).

namespace {
using DrawFn = std::function<void(juce::Graphics &, juce::Rectangle<float>)>;

/** Renders anything drawable into a full-canvas premultiplied BGRA overlay. */
std::shared_ptr<const dawcast::Overlay> renderOverlay(int canvasW, int canvasH,
                                                      const DrawFn &draw) {
  if (canvasW <= 0 || canvasH <= 0)
    return nullptr;
  juce::Image img(juce::Image::ARGB, canvasW, canvasH, true, juce::SoftwareImageType());
  {
    juce::Graphics g(img);
    draw(g, {0.0f, 0.0f, (float)canvasW, (float)canvasH});
  }
  auto ov = std::make_shared<dawcast::Overlay>();
  ov->width = canvasW;
  ov->height = canvasH;
  ov->bgra.resize(static_cast<size_t>(canvasW) * static_cast<size_t>(canvasH) * 4);
  {
    const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < canvasH; ++y)
      std::memcpy(ov->bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(canvasW) * 4,
                  bd.getLinePointer(y), static_cast<size_t>(canvasW) * 4);
  }
  ov->computeBounds();
  return ov->empty() ? nullptr : ov;
}

std::shared_ptr<const dawcast::Overlay>
renderTextOverlay(const juce::String &rawText, const dawcast::TextStyle &style,
                  int canvasW, int canvasH) {
  if (rawText.trim().isEmpty() || canvasW <= 0 || canvasH <= 0)
    return nullptr;

  juce::Image img(juce::Image::ARGB, canvasW, canvasH, true,
                  juce::SoftwareImageType());
  {
    juce::Graphics g(img);
    dawcast::drawCaption(g, {0.0f, 0.0f, (float)canvasW, (float)canvasH},
                         canvasW, canvasH, rawText, style);
  }

  // JUCE ARGB images are premultiplied and stored B,G,R,A in memory on
  // Apple Silicon (little-endian) — the same layout as the capture frames.
  auto ov = std::make_shared<dawcast::Overlay>();
  ov->width = canvasW;
  ov->height = canvasH;
  ov->bgra.resize(static_cast<size_t>(canvasW) * static_cast<size_t>(canvasH) * 4);
  {
    const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < canvasH; ++y)
      std::memcpy(ov->bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(canvasW) * 4,
                  bd.getLinePointer(y), static_cast<size_t>(canvasW) * 4);
  }
  ov->computeBounds();
  return ov;
}
} // namespace

// ─── RecorderApp ──────────────────────────────────────────────────

struct RecorderApp::ReplayTimer : public juce::Timer {
  explicit ReplayTimer(RecorderApp &a) : app(a) {}
  void timerCallback() override { app.rotateReplaySegment(); }
  RecorderApp &app;
};

struct RecorderApp::Watchdog : public juce::Timer {
  explicit Watchdog(RecorderApp &a) : app(a) { startTimer(1000); }
  void timerCallback() override {
    if (app.ipcServer && app.ipcServer->hasClient()) {
      everConnected = true;
      return;
    }
    ++secondsWithoutClient;
    // Never connected within 20 s (e.g. launched by a plugin scan / auval),
    // or the plugin went away: nothing will ever talk to us, so quit.
    if ((!everConnected && secondsWithoutClient > 20) ||
        (everConnected && secondsWithoutClient > 3)) {
      juce::Logger::writeToLog("DawCastRecorder: no plugin connected, quitting");
      stopTimer();
      app.systemRequestedQuit();
    }
  }
  RecorderApp &app;
  bool everConnected = false;
  int secondsWithoutClient = 0;
};

RecorderApp::RecorderApp() = default;
RecorderApp::~RecorderApp() = default;

void RecorderApp::initialise(const juce::String &commandLine) {
  // 起動引数 --port <n> をパース。
  // Plugin が空きポートを取得して渡すため、
  // VST3 と AU を同時にロードしてもポートが衝突しない。
  int ipcPort = 9527; // フォールバック
  {
    auto tokens = juce::StringArray::fromTokens(commandLine, " ", "\"");
    const int idx = tokens.indexOf("--port");
    if (idx >= 0 && idx + 1 < tokens.size())
      ipcPort = tokens[idx + 1].getIntValue();
  }

  {
    const auto logFile =
        juce::File::getSpecialLocation(juce::File::userHomeDirectory)
            .getChildFile("Library/Logs/DawCast/recorder.log");
    logFile.getParentDirectory().createDirectory();
    fileLogger = std::make_unique<juce::FileLogger>(
        logFile, "DawCastRecorder started (port " + juce::String(ipcPort) + ")",
        512 * 1024);
    juce::Logger::setCurrentLogger(fileLogger.get());
  }

  ipcServer = std::make_unique<IPCServer>();
  screenRecorder = std::make_unique<ScreenRecorder>();
  previewRecorder = std::make_unique<ScreenRecorder>();
  cameraRecorder = std::make_unique<CameraRecorder>();
  overlayRecorder = std::make_unique<ScreenRecorder>();
  effects = std::make_unique<EffectsEngine>();
  audioReceiver = std::make_unique<AudioReceiver>();
  ffmpegMuxer = std::make_unique<FFmpegMuxer>();
  outputManager = std::make_unique<OutputManager>();
  regionSelector = std::make_unique<RegionSelectorWindow>();
  recordingBorder = std::make_unique<RecordingBorderWindow>();

  // ── フレームコールバック: ScreenCaptureKit → FFmpegMuxer ──────
  // ScreenRecorder.mm 側で SCStreamFrameInfoStatus をチェックし、
  // Blank / Suspended / Started 等の無効フレームは既に除外済み。
  screenRecorder->setFrameCallback([this](CMSampleBufferRef sampleBuffer,
                                          double ts) {
    CVPixelBufferRef pixbuf = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!pixbuf)
      return;

    CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);

    const auto *data =
        static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf));
    const auto stride = static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf));
    const auto srcW = static_cast<int>(CVPixelBufferGetWidth(pixbuf));
    const auto srcH = static_cast<int>(CVPixelBufferGetHeight(pixbuf));

    {
      juce::ScopedLock sl(muxerLock);
      if (followMouse.load()) {
        double bx = 0, by = 0, bw = 0, bh = 0;
        screenRecorder->getCaptureBounds(bx, by, bw, bh);
        if (bw > 0 && bh > 0) {
          CGEventRef ev = CGEventCreate(nullptr);
          const CGPoint cursor = CGEventGetLocation(ev);
          CFRelease(ev);
          ffmpegMuxer->setFollowTarget((cursor.x - bx) / bw, (cursor.y - by) / bh);
        }
      }
      ffmpegMuxer->writeVideoFrame(data, stride, srcW, srcH, ts);
    }

    CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
  });

  screenRecorder->setErrorCallback([this](const juce::String &reason) {
    juce::MessageManager::callAsync(
        [this, reason] { handleCaptureError(reason, false); });
  });
  previewRecorder->setErrorCallback([this](const juce::String &reason) {
    juce::MessageManager::callAsync(
        [this, reason] { handleCaptureError(reason, true); });
  });

  // Preview frames: throttle, downscale is done by SCK (small stream size).
  previewRecorder->setFrameCallback([this](CMSampleBufferRef sampleBuffer,
                                           double) {
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastPreviewSentMs.load() < 1000.0 / DawCastPreview::kFps ||
        previewEncoding.exchange(true))
      return;
    lastPreviewSentMs = now;
    if (CVPixelBufferRef pixbuf = CMSampleBufferGetImageBuffer(sampleBuffer)) {
      CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
      sendPreviewFrame(
          static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf)),
          static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf)),
          static_cast<int>(CVPixelBufferGetWidth(pixbuf)),
          static_cast<int>(CVPixelBufferGetHeight(pixbuf)), false);
      CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    }
    previewEncoding = false;
  });

  cameraRecorder->setErrorCallback([this](const juce::String &reason) {
    juce::MessageManager::callAsync([this, reason] {
      const bool fatal = recordingActive.load() && recordingFromCamera.load();
      handleCaptureError(reason, !fatal);
    });
  });

  // Camera frames feed: the recording (as main source or bubble) and the
  // previews (main preview in camera mode, or the bubble thumbnail).
  cameraRecorder->setFrameCallback([this](CMSampleBufferRef sampleBuffer,
                                          double ts) {
    CVPixelBufferRef pixbuf = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!pixbuf)
      return;
    CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    const auto *data =
        static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf));
    const auto stride = static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf));
    const auto w = static_cast<int>(CVPixelBufferGetWidth(pixbuf));
    const auto h = static_cast<int>(CVPixelBufferGetHeight(pixbuf));

    if (recordingActive.load()) {
      juce::ScopedLock sl(muxerLock);
      if (recordingFromCamera.load())
        ffmpegMuxer->writeVideoFrame(data, stride, w, h, ts);
      else if (recordingOverlayKind.load() == 1)
        ffmpegMuxer->updatePipFrame(data, stride, w, h);
    }

    const double now = juce::Time::getMillisecondCounterHiRes();
    if (previewFromCamera.load()) {
      if (now - lastPreviewSentMs.load() >= 1000.0 / DawCastPreview::kFps) {
        lastPreviewSentMs = now;
        sendPreviewFrame(data, stride, w, h, false);
      }
    } else if (previewOverlayKind.load() == 1) {
      if (now - lastPipPreviewMs.load() >= 1000.0 / DawCastPreview::kFps) {
        lastPipPreviewMs = now;
        sendPreviewFrame(data, stride, w, h, true);
      }
    }
    CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
  });

  overlayRecorder->setErrorCallback([this](const juce::String &reason) {
    juce::MessageManager::callAsync([this, reason] { handleCaptureError(reason, true); });
  });
  overlayRecorder->setFrameCallback([this](CMSampleBufferRef sampleBuffer, double) {
    CVPixelBufferRef pixbuf = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!pixbuf)
      return;
    CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    const auto *data = static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf));
    const auto stride = static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf));
    const auto w = static_cast<int>(CVPixelBufferGetWidth(pixbuf));
    const auto h = static_cast<int>(CVPixelBufferGetHeight(pixbuf));
    if (recordingActive.load() && recordingOverlayKind.load() == 2) {
      juce::ScopedLock sl(muxerLock);
      ffmpegMuxer->updatePipFrame(data, stride, w, h);
    }
    if (previewOverlayKind.load() == 2) {
      const double now = juce::Time::getMillisecondCounterHiRes();
      if (now - lastPipPreviewMs.load() >= 1000.0 / DawCastPreview::kFps) {
        lastPipPreviewMs = now;
        sendPreviewFrame(data, stride, w, h, true);
      }
    }
    CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
  });

  // ── IPC コマンドコールバック ──────────────────────────────────
  // IPC 受信スレッドからメッセージスレッドへデリゲート
  ipcServer->setCommandCallback([this](const juce::String &json) {
    juce::MessageManager::callAsync([this, json] { handleCommand(json); });
  });

  // Plugin 切断時 = DAW 終了 → Recorder も自己終了する。
  // 「"quit"コマンドを受ける前にソケットが閉じた」際のフォールバック。
  // callAsync でメッセージスレッドから呼ぶ。
  ipcServer->setDisconnectCallback([this] {
    juce::MessageManager::callAsync([this] { systemRequestedQuit(); });
  });

  if (!ipcServer->start(ipcPort))
    juce::Logger::writeToLog("DawCastRecorder: could not listen on port " +
                             juce::String(ipcPort));
  watchdog = std::make_unique<Watchdog>(*this);

  DBG("DawCastRecorder: IPCServer listening on port " + juce::String(ipcPort));
}

void RecorderApp::shutdown() {
  watchdog.reset();
  replayTimer.reset();
  stopPreview();
  if (cameraRecorder)
    cameraRecorder->stop();
  if (overlayRecorder)
    overlayRecorder->stopRecording();
  if (recordingActive.load())
    stopCapture();

  if (ipcServer)
    ipcServer->stop();
}

void RecorderApp::systemRequestedQuit() { quit(); }

// macOS only re-reads the Screen Recording permission when a process starts,
// so a switch flipped in System Settings is invisible to this process.
// Quit; the plugin starts a fresh recorder that sees the new setting.
void RecorderApp::restartForPermission(int delayMs) {
  if (permissionRestartPending || recordingActive.load())
    return;
  permissionRestartPending = true;
  juce::Logger::writeToLog("DawCastRecorder: no Screen Recording permission, restarting in " +
                           juce::String(delayMs) + " ms to re-check");
  juce::Timer::callAfterDelay(delayMs, [this] {
    if (!recordingActive.load())
      systemRequestedQuit();
    else
      permissionRestartPending = false;
  });
}

// ─── コマンドハンドラ（メッセージスレッド） ───────────────────────

void RecorderApp::handleCommand(const juce::String &jsonStr) {
  const juce::var parsed = juce::JSON::parse(jsonStr);
  if (!parsed.isObject())
    return;

  const juce::String cmd = parsed["cmd"].toString();

  if (cmd == "start" && !recordingActive.load())
    startCapture(parsed);
  else if (cmd == "stop" && recordingActive.load())
    requestStop();
  else if (cmd == "replay_save" && recordingActive.load() && replaySeconds > 0.0)
    saveReplay();
  else if (cmd == "preview_start")
    startPreview(parsed);
  else if (cmd == "preview_stop")
    stopPreview();
  else if (cmd == "list_sources")
    listSources();
  else if (cmd == "quit")
    quit(); // プラグイン(DAW)が終了する際にプロセスを正常終了させる
}

void RecorderApp::startCapture(const juce::var &json) {
  if (const juce::String modeStr = json["captureMode"].toString(); modeStr == "region") {
    // 矩形選択 UI を表示し、完了後に beginCapture() を呼ぶ（非同期）
    regionSelector->show([this, json](int rx, int ry, int rw, int rh) {
      if (rw <= 0 || rh <= 0) {
        // キャンセル: Plugin 側に通知してタイマーをリセットさせる
        ipcServer->sendStatus(R"({"status":"cancelled"})");
        return;
      }
      beginCapture(json, rx, ry, rw, rh);
    });
    return; // 非同期 → show() 完了コールバックから beginCapture() を呼ぶ
  }

  beginCapture(json, 0, 0, 0, 0);
}

void RecorderApp::beginCapture(const juce::var &json, int regionX, int regionY,
                               int regionW, int regionH) {
  // ── Screen Recording 権限の事前チェック ────────────────────────
  // CGPreflightScreenCaptureAccess() は同期・高速。権限なしのまま SCK
  // を起動すると 音声だけの MP4
  // が作成されてしまうため、ここで早期リターンする。
  const bool fromCamera = json["captureMode"].toString() == "camera";
  if (!fromCamera && !ScreenRecorder::hasScreenRecordingPermission()) {
    ipcServer->sendStatus(
        R"({"status":"error","reason":"screen_recording_permission_denied"})");
    restartForPermission(1000);
    return;
  }

  // ── JSON からパラメータ取得 ────────────────────────────────────
  const auto sampleRate = static_cast<double>(json["sampleRate"]);
  const juce::String modeStr = json["captureMode"].toString(); // NOSONAR - used across multiple branches
  const auto useProRes = static_cast<bool>(json["useProRes"]);

  ScreenRecorder::CaptureMode mode = ScreenRecorder::CaptureMode::EntireDisplay;
  ScreenRecorder::ApplicationTarget appTarget;
  ScreenRecorder::RegionTarget region;

  if (modeStr == "application") {
    mode = ScreenRecorder::CaptureMode::Application;
    appTarget.bundleID = json["applicationBundleId"].toString().toStdString();
  } else if (modeStr == "window") {
    mode = ScreenRecorder::CaptureMode::Window;
    appTarget.windowID =
        static_cast<uint32_t>(static_cast<juce::int64>(json["windowId"]));
  } else if (modeStr == "region") {
    mode = ScreenRecorder::CaptureMode::CustomRegion;
    // startCapture() から渡された選択座標を使う（JSON の regionX/Y/W/H は無視）
    region.x = regionX;
    region.y = regionY;
    region.width = regionW;
    region.height = regionH;
  }

  // Output canvas comes from the plugin's format preset (16:9 / 9:16 / 1:1
  // / 4:5). Capture of any shape is fitted or cropped into it, so a custom
  // region no longer dictates the output size.
  const auto requestedW = static_cast<int>(json["outputWidth"]);
  const auto requestedH = static_cast<int>(json["outputHeight"]);
  const int kOutputWidth =
      requestedW > 0 ? dawcast::evenDown(requestedW) : 1920;
  const int kOutputHeight =
      requestedH > 0 ? dawcast::evenDown(requestedH) : 1080;
  constexpr int kOutputFps = 60;

  // ── 保存先ディレクトリ（プラグインから指定された場合は上書き） ────────
  if (const juce::String outputPath = json["outputPath"].toString(); outputPath.isNotEmpty())
    outputManager->setOutputDirectory(juce::File(outputPath));

  // ── 出力ファイルパスを確定 ─────────────────────────────────────
  currentOutputFile = outputManager->generateOutputFile(useProRes);

  // ── FFmpegMuxer を開く ─────────────────────────────────────────
  {
    FFmpegMuxer::Settings muxSettings;
    muxSettings.outputFile = currentOutputFile;
    muxSettings.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    muxSettings.numChannels = DawCastShm::kNumChannels;
    muxSettings.width = kOutputWidth;
    muxSettings.height = kOutputHeight;
    muxSettings.fps = kOutputFps;
    muxSettings.useProRes = useProRes;
    muxSettings.framing = json["framing"].toString() == "fill"
                              ? dawcast::Framing::Fill
                              : dawcast::Framing::Fit;
    muxSettings.crop.centreX =
        json.hasProperty("cropCentreX") ? (double)json["cropCentreX"] : 0.5;
    muxSettings.crop.centreY =
        json.hasProperty("cropCentreY") ? (double)json["cropCentreY"] : 0.5;
    muxSettings.followMouse = static_cast<bool>(json["followMouse"]);
    followMouse = muxSettings.followMouse && !fromCamera;
    muxSettings.crop.zoom =
        json.hasProperty("cropZoom") ? (double)json["cropZoom"] : 1.0;
    const juce::String overlaySrc = json["overlaySource"].toString();
    const int overlayKind = overlaySrc == "camera" ? (fromCamera ? 0 : 1)
                            : (overlaySrc == "window" || overlaySrc == "display") ? 2
                                                                                  : 0;
    recordingOverlayKind = overlayKind;
    recordingOverlayMode = overlaySrc;
    recordingOverlayWindow =
        static_cast<uint32_t>(static_cast<juce::int64>(json["overlayWindowId"]));
    muxSettings.pip.enabled = overlayKind != 0;
    muxSettings.pip.aspect =
        json.hasProperty("pipAspect") ? static_cast<double>(json["pipAspect"]) : 0.75;
    muxSettings.pip.fit = static_cast<bool>(json["pipFit"]);
    muxSettings.pip.corner = static_cast<int>(json["pipCorner"]);
    muxSettings.pip.size =
        json.hasProperty("pipSize") ? static_cast<double>(json["pipSize"]) : 0.3;
    muxSettings.pip.circle =
        json.hasProperty("pipCircle") ? static_cast<bool>(json["pipCircle"]) : true;
    recordingPip = muxSettings.pip.enabled;
    recordingFromCamera = fromCamera;
    recordingCameraId = json["cameraId"].toString().toStdString();
    dawcast::TextStyle style = dawcast::TextStyle::fromVar(json["textStyle"]);
    if (!json.hasProperty("textStyle")) { // older plugin builds
      const juce::String pos = json["overlayPosition"].toString();
      const bool tall = kOutputHeight > kOutputWidth * 3 / 2;
      style.posY = dawcast::TextStyle::presetY(pos == "center" ? 1 : pos == "bottom" ? 2 : 0, tall);
      const int lvl = static_cast<int>(json["overlaySize"]);
      style.size = lvl == 1 ? 0.04f : lvl == 3 ? 0.075f : 0.055f;
      if (json.hasProperty("overlayFont"))
        style.font = json["overlayFont"].toString();
    }
    // Static layer: caption + watermark (logo / @handle).
    {
      const juce::String caption = json["overlayText"].toString();
      const juce::String wmText = json["watermarkText"].toString();
      juce::Image logo;
      if (const juce::File logoFile(json["watermarkLogo"].toString());
          json["watermarkLogo"].toString().isNotEmpty() && logoFile.existsAsFile())
        logo = juce::ImageFileFormat::loadFrom(logoFile);
      const int corner = static_cast<int>(json["watermarkCorner"]);
      const float opacity = json.hasProperty("watermarkOpacity")
                                ? (float)static_cast<double>(json["watermarkOpacity"])
                                : 0.8f;
      const int W = kOutputWidth, H = kOutputHeight;
      muxSettings.overlay = renderOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
        dawcast::drawWatermark(g, r, W, H, wmText, logo, corner, opacity);
        dawcast::drawCaption(g, r, W, H, caption, style);
      });

      // Title card for the first seconds.
      const juce::String title = json["titleText"].toString();
      const double titleSecs = static_cast<double>(json["titleSeconds"]);
      if (title.trim().isNotEmpty() && titleSecs > 0.0) {
        muxSettings.titleOverlay = renderOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
          dawcast::drawTitleCard(g, r, W, H, title, style);
        });
        muxSettings.titleSeconds = titleSecs;
      }
    }
    muxSettings.fadeInSeconds = static_cast<double>(json["fadeSeconds"]);
    fadeSeconds = muxSettings.fadeInSeconds;
    bestPartSeconds = static_cast<double>(json["bestPartSeconds"]);

    // Audio-synced layers: visualizer, zoom punches, live badges.
    {
      EffectsEngine::Config fx;
      fx.visualizer.style = static_cast<int>(json["visStyle"]);
      fx.visualizer.position = static_cast<int>(json["visPosition"]);
      if (json.hasProperty("visColour"))
        fx.visualizer.colour = (uint32_t)json["visColour"].toString().getHexValue64();
      fx.punch.mode = static_cast<int>(json["punchMode"]);
      fx.bpmBadge = static_cast<bool>(json["bpmBadge"]);
      fx.customBadge = json["customBadge"].toString();
      fx.sampleRate = muxSettings.sampleRate;
      effects->configure(fx, audioReceiver.get());
      if (effects->needsFrames())
        muxSettings.frameEffects = [this](uint8_t *c, int st, int w, int h, double t) {
          effects->draw(c, st, w, h, t);
        };
      if (effects->needsPunch())
        muxSettings.punchZoomAt = [this](double t) { return effects->zoomAt(t); };
    }

    // Overlay layout: bubble or split.
    muxSettings.pip.layout = json["overlayLayout"].toString() == "split" ? 1 : 0;
    if (muxSettings.pip.layout == 1)
      muxSettings.pip.fit = false;

    // Instant replay: record into rolling MPEG-TS segments instead of a take.
    replaySeconds = static_cast<double>(json["replaySeconds"]);
    if (replaySeconds > 0.0) {
      replayDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                      .getChildFile("DawCastReplay_" + juce::String(juce::Time::currentTimeMillis()));
      replayDir.createDirectory();
      replaySegments.clear();
      replaySegmentIndex = 0;
      const auto first = replayDir.getChildFile("seg00000.ts");
      replaySegments.push_back(first);
      muxSettings.outputFile = first;
      muxSettings.segmented = true;
      muxSettings.useProRes = false; // MPEG-TS segments carry H.264 only
    }

    currentWidth = kOutputWidth;
    currentHeight = kOutputHeight;
    currentFps = kOutputFps;
    currentSampleRate = muxSettings.sampleRate;

    juce::ScopedLock sl(muxerLock);
    if (!ffmpegMuxer->open(muxSettings)) {
      ipcServer->sendStatus(
          R"({"status":"error","reason":"muxer open failed"})");
      return;
    }
  }

  // ── AudioReceiver を開く ───────────────────────────────────────
  if (!audioReceiver->open(juce::String(DawCastShm::kName))) {
    juce::ScopedLock sl(muxerLock);
    ffmpegMuxer->close();
    ipcServer->sendStatus(
        R"({"status":"error","reason":"shared memory open failed"})");
    return;
  }

  // ── 音声ポンプスレッド起動 ─────────────────────────────────────
  // 録画開始時刻（mach_absolute_time を秒変換）を取得して渡す。
  // Plugin 側が setRecordingStart() を呼んだ後でないと 0.0 になるが、
  // 0.0 の場合は FFmpegMuxer 側で firstTs から相対時刻にフォールバックする。
  const double recStartSecs = audioReceiver->recordingStartSecs();
  audioPump = std::make_unique<AudioPumpThread>(
      *audioReceiver, *ffmpegMuxer, *effects, muxerLock, recStartSecs, sampleRate);
  audioPump->startThread();

  // ── ScreenRecorder 起動 ────────────────────────────────────────
  // キャプチャは常にネイティブ解像度 (display.width × backingScaleFactor)。
  // Retina ディスプレイで 4K 選択時は真の 4K、それ以外は swscale で拡縮される。
  // CustomRegion は ScreenRecorder 内部で region.width × scale に設定される。
  if (!fromCamera &&
      !screenRecorder->startRecording(mode, kOutputFps, /*width=*/0,
                                      /*height=*/0, appTarget, region)) {
    audioPump->stopThread(1000);
    audioPump.reset();
    audioReceiver->close();
    {
      juce::ScopedLock sl(muxerLock);
      ffmpegMuxer->close();
    }
    ipcServer->sendStatus(
        R"({"status":"error","reason":"screen recording failed"})");
    return;
  }

  recordingActive = true;
  if (replaySeconds > 0.0) {
    if (!replayTimer)
      replayTimer = std::make_unique<ReplayTimer>(*this);
    replayTimer->startTimer((int)(kReplaySegmentSeconds * 1000.0));
  }
  updateCamera();        // camera as main source and/or overlay
  updateOverlayStream(); // window / screen overlay
  // region モード時のみ録画中の枠インジケータを表示する
  if (modeStr == "region" && regionW > 0 && regionH > 0 && recordingBorder)
    recordingBorder->show(regionX, regionY, regionW, regionH);
  ipcServer->sendStatus(R"({"status":"recording"})");
  DBG("DawCastRecorder: recording started → " +
      currentOutputFile.getFullPathName());
}

double RecorderApp::hostNowSeconds() {
  static mach_timebase_info_data_t tb{0, 0};
  if (tb.denom == 0)
    mach_timebase_info(&tb);
  return (double)mach_absolute_time() * tb.numer / tb.denom * 1e-9;
}

void RecorderApp::requestStop() {
  // Fade out: keep recording while video + audio fade, then stop.
  if (fadeSeconds > 0.0 && replaySeconds <= 0.0 && !fadingOut) {
    fadingOut = true;
    {
      juce::ScopedLock sl(muxerLock);
      ffmpegMuxer->beginFadeOut(hostNowSeconds(), fadeSeconds);
    }
    juce::Timer::callAfterDelay((int)(fadeSeconds * 1000.0) + 120, [this] {
      if (recordingActive.load())
        stopCapture();
    });
    return;
  }
  stopCapture();
}

void RecorderApp::rotateReplaySegment() {
  if (!recordingActive.load() || replaySeconds <= 0.0)
    return;
  const auto next = replayDir.getChildFile(
      juce::String::formatted("seg%05d.ts", ++replaySegmentIndex));
  {
    juce::ScopedLock sl(muxerLock);
    if (!ffmpegMuxer->rotateOutput(next))
      return;
  }
  replaySegments.push_back(next);
  // Keep just enough finished segments to cover the replay length.
  const size_t keep = (size_t)std::ceil(replaySeconds / kReplaySegmentSeconds) + 2;
  while (!replaySaving && replaySegments.size() > keep) {
    replaySegments.front().deleteFile();
    replaySegments.erase(replaySegments.begin());
  }
}

void RecorderApp::saveReplay() {
  if (replaySaving)
    return;
  rotateReplaySegment(); // close the current segment so it can be read
  std::vector<juce::File> done(replaySegments.begin(), replaySegments.end() - 1);
  if (done.empty())
    return;
  replaySaving = true;
  const auto out = outputManager->generateOutputFile(false).getSiblingFile(
      "DawCast_Replay_" + juce::Time::getCurrentTime().formatted("%Y-%m-%d_%H%M%S") + ".mp4");
  const double secs = replaySeconds;
  juce::Thread::launch([this, done, out, secs] {
    const double total = ClipTools::totalDuration(done);
    const bool ok = ClipTools::joinAndTrim(done, out, juce::jmax(0.0, total - secs), secs);
    juce::MessageManager::callAsync([this, ok, out] {
      replaySaving = false;
      juce::DynamicObject::Ptr obj(new juce::DynamicObject());
      obj->setProperty("status", ok ? "replay_saved" : "error");
      if (ok)
        obj->setProperty("path", out.getFullPathName());
      else
        obj->setProperty("reason", "replay_save_failed");
      if (ipcServer)
        ipcServer->sendStatus(juce::JSON::toString(juce::var(obj.get()), true));
    });
  });
}

void RecorderApp::stopCapture() {
  recordingActive = false;
  fadingOut = false;
  if (replayTimer)
    replayTimer->stopTimer();

  // 録画枠インジケータを先に隠す
  if (recordingBorder)
    recordingBorder->hide();

  // フレーム callback が以後呼ばれないよう先に停止
  if (screenRecorder)
    screenRecorder->stopRecording();

  // 音声ポンプ停止（最後のサンプルを書き終えるまで待つ）
  if (audioPump) {
    audioPump->stopThread(2000);
    audioPump.reset();
  }

  // AudioReceiver を閉じる
  if (audioReceiver)
    audioReceiver->close();

  // Muxer をフラッシュして trailer を書き出す
  {
    juce::ScopedLock sl(muxerLock);
    if (ffmpegMuxer)
      ffmpegMuxer->close();
  }
  recordingFromCamera = false;
  recordingPip = false;
  recordingOverlayKind = 0;
  updateCamera();
  updateOverlayStream();

  // Replay buffer: nothing to keep, just clean up the segments.
  if (replaySeconds > 0.0) {
    if (!replaySaving)
      replayDir.deleteRecursively();
    replaySegments.clear();
    replaySeconds = 0.0;
    if (ipcServer)
      ipcServer->sendStatus(R"({"status":"replay_stopped"})");
    return;
  }

  // A take that never received video (capture failed) leaves an unplayable
  // file: remove it instead of reporting it as a recording.
  const double tookSeconds = ffmpegMuxer ? ffmpegMuxer->getLastDurationSeconds() : 0.0;
  if (tookSeconds < 0.1) {
    currentOutputFile.deleteFile();
    juce::Logger::writeToLog("DawCastRecorder: empty take discarded");
    if (ipcServer)
      ipcServer->sendStatus(R"({"status":"error","reason":"no_video_frames"})");
    return;
  }
  juce::Logger::writeToLog("DawCastRecorder: take saved (" +
                           juce::String(tookSeconds, 1) + " s) " +
                           currentOutputFile.getFullPathName());

  // 完了通知: {"status":"done","path":"..."} をプラグインへ返す
  if (ipcServer) {
    juce::DynamicObject::Ptr obj(new juce::DynamicObject());
    obj->setProperty("status", juce::var(juce::String("done")));
    obj->setProperty("path", juce::var(currentOutputFile.getFullPathName()));
    ipcServer->sendStatus(juce::JSON::toString(juce::var(obj.get())));
  }

  // Best part: cut the loudest N seconds into its own clip (no re-encode).
  if (bestPartSeconds > 0.0 && tookSeconds > bestPartSeconds + 2.0) {
    const auto energy = ffmpegMuxer->getLastEnergyLog();
    const double start = ClipTools::loudestWindow(energy, 0.5, bestPartSeconds);
    const auto take = currentOutputFile;
    const auto out = take.getSiblingFile(take.getFileNameWithoutExtension() + "_best" +
                                         juce::String((int)bestPartSeconds) +
                                         take.getFileExtension());
    const double len = bestPartSeconds;
    juce::Thread::launch([this, take, out, start, len] {
      const bool ok = ClipTools::joinAndTrim({take}, out, start, len);
      juce::MessageManager::callAsync([this, ok, out] {
        if (!ok || !ipcServer)
          return;
        juce::DynamicObject::Ptr o(new juce::DynamicObject());
        o->setProperty("status", "best_saved");
        o->setProperty("path", out.getFullPathName());
        ipcServer->sendStatus(juce::JSON::toString(juce::var(o.get()), true));
      });
    });
  }

  DBG("DawCastRecorder: recording stopped → " +
      currentOutputFile.getFullPathName());
}

// ─── Live preview ─────────────────────────────────────────────────

void RecorderApp::startPreview(const juce::var &json) {
  const juce::String mode = json["captureMode"].toString();
  const juce::String bundleId = json["applicationBundleId"].toString();
  const auto windowId =
      static_cast<uint32_t>(static_cast<juce::int64>(json["windowId"]));
  previewCameraId = json["cameraId"].toString().toStdString();
  {
    const juce::String ov = json["overlaySource"].toString();
    previewOverlayKind = ov == "camera" ? (mode == "camera" ? 0 : 1)
                         : (ov == "window" || ov == "display") ? 2
                                                               : 0;
    previewOverlayMode = ov;
    previewOverlayWindow =
        static_cast<uint32_t>(static_cast<juce::int64>(json["overlayWindowId"]));
    previewPip = previewOverlayKind.load() == 1;
  }

  if (mode == "camera") {
    previewRecorder->stopRecording();
    previewMode = mode;
    previewKey = "camera";
    previewFromCamera = true;
    updateCamera();
    updateOverlayStream();
    juce::Logger::writeToLog("DawCastRecorder: camera preview");
    return;
  }
  previewFromCamera = false;

  const juce::String key = mode + "|" + bundleId + "|" + juce::String(windowId);
  if (!(previewRecorder->isRecording() && key == previewKey)) {
    previewRecorder->stopRecording();
    if (!ScreenRecorder::hasScreenRecordingPermission()) {
      ipcServer->sendStatus(
          R"({"status":"preview_error","reason":"screen_recording_permission_denied"})");
      restartForPermission(12000);
    } else {
      previewMode = mode;
      previewBundleId = bundleId;
      previewKey = key;
      ScreenRecorder::ApplicationTarget appTarget;
      auto captureMode = ScreenRecorder::CaptureMode::EntireDisplay;
      if (mode == "application") {
        captureMode = ScreenRecorder::CaptureMode::Application;
        appTarget.bundleID = bundleId.toStdString();
      } else if (mode == "window") {
        captureMode = ScreenRecorder::CaptureMode::Window;
        appTarget.windowID = windowId;
      }
      previewRecorder->startRecording(captureMode, DawCastPreview::kFps,
                                      DawCastPreview::kMaxWidth, /*height=*/0,
                                      appTarget, {});
      juce::Logger::writeToLog("DawCastRecorder: preview started (" + mode + ")");
    }
  }
  updateCamera();        // camera overlay thumbnail on/off
  updateOverlayStream(); // window / screen overlay thumbnail
}

void RecorderApp::stopPreview() {
  if (previewRecorder)
    previewRecorder->stopRecording();
  previewMode = {};
  previewBundleId = {};
  previewKey = {};
  previewFromCamera = false;
  previewPip = false;
  previewOverlayKind = 0;
  updateCamera();
  updateOverlayStream();
}

void RecorderApp::updateOverlayStream() {
  if (!overlayRecorder)
    return;
  const bool rec = recordingActive.load() && recordingOverlayKind.load() == 2;
  const bool prev = previewOverlayKind.load() == 2;
  if (!rec && !prev) {
    overlayRecorder->stopRecording();
    overlayStreamKey = {};
    return;
  }
  const juce::String mode = rec ? recordingOverlayMode : previewOverlayMode;
  const uint32_t windowId = rec ? recordingOverlayWindow : previewOverlayWindow;
  const juce::String key = mode + "|" + juce::String(windowId);
  if (key == overlayStreamKey && overlayRecorder->isRecording())
    return;
  overlayRecorder->stopRecording();
  overlayStreamKey = key;
  ScreenRecorder::ApplicationTarget target;
  auto captureMode = ScreenRecorder::CaptureMode::EntireDisplay;
  if (mode == "window") {
    captureMode = ScreenRecorder::CaptureMode::Window;
    target.windowID = windowId;
  }
  // 30 fps, ~1280 px wide is plenty for an overlay box.
  overlayRecorder->startRecording(captureMode, 30, 1280, 0, target, {});
  juce::Logger::writeToLog("DawCastRecorder: overlay stream " + key);
}

void RecorderApp::updateCamera() {
  if (!cameraRecorder)
    return;
  const bool recordingNeeds = recordingActive.load() &&
                             (recordingFromCamera.load() || recordingOverlayKind.load() == 1);
  const bool previewNeeds = previewFromCamera.load() || previewPip.load();
  if (recordingNeeds)
    cameraRecorder->start(recordingCameraId);
  else if (previewNeeds)
    cameraRecorder->start(previewCameraId);
  else
    cameraRecorder->stop();
}

void RecorderApp::listSources() {
  ScreenRecorder::listWindows([this](std::vector<ScreenRecorder::WindowInfo> windows) {
    juce::Array<juce::var> winList, camList;
    for (const auto &w : windows) {
      juce::DynamicObject::Ptr o(new juce::DynamicObject());
      o->setProperty("id", (juce::int64)w.windowID);
      o->setProperty("app", juce::String::fromUTF8(w.appName.c_str()));
      o->setProperty("title", juce::String::fromUTF8(w.title.c_str()));
      o->setProperty("w", w.width);
      o->setProperty("h", w.height);
      winList.add(juce::var(o.get()));
    }
    for (const auto &c : CameraRecorder::listDevices()) {
      juce::DynamicObject::Ptr o(new juce::DynamicObject());
      o->setProperty("id", juce::String::fromUTF8(c.uniqueID.c_str()));
      o->setProperty("name", juce::String::fromUTF8(c.name.c_str()));
      camList.add(juce::var(o.get()));
    }
    juce::DynamicObject::Ptr reply(new juce::DynamicObject());
    reply->setProperty("status", "sources");
    reply->setProperty("windows", winList);
    reply->setProperty("cameras", camList);
    const juce::String json = juce::JSON::toString(juce::var(reply.get()), true);
    juce::MessageManager::callAsync([this, json] {
      if (ipcServer)
        ipcServer->sendStatus(json);
    });
  });
}

void RecorderApp::sendPreviewFrame(const uint8_t *bgra, int stride, int w,
                                   int h, bool pipBubble) {
  if (bgra == nullptr || w <= 0 || h <= 0 || !ipcServer ||
      !ipcServer->hasClient())
    return;

  // Nearest-neighbour downsample (camera frames arrive at full size).
  const int maxW = pipBubble ? DawCastPreview::kPipMaxWidth : DawCastPreview::kMaxWidth;
  const int step = juce::jmax(1, (w + maxW - 1) / maxW);
  const int dw = juce::jmax(1, w / step), dh = juce::jmax(1, h / step);

  juce::Image img(juce::Image::RGB, dw, dh, false, juce::SoftwareImageType());
  {
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < dh; ++y) {
      const uint8_t *row = bgra + static_cast<size_t>(y * step) * static_cast<size_t>(stride);
      for (int x = 0; x < dw; ++x) {
        const uint8_t *src = row + static_cast<size_t>(x * step) * 4;
        bd.setPixelColour(x, y, juce::Colour(src[2], src[1], src[0]));
      }
    }
  }

  juce::MemoryOutputStream jpeg;
  juce::JPEGImageFormat fmt;
  fmt.setQuality(0.6f);
  if (!fmt.writeImageToStream(img, jpeg))
    return;

  juce::MemoryBlock msg(DawCastPreview::kHeaderSize + jpeg.getDataSize());
  DawCastPreview::writeHeader(static_cast<uint8_t *>(msg.getData()), dw, dh,
                              pipBubble);
  std::memcpy(static_cast<uint8_t *>(msg.getData()) + DawCastPreview::kHeaderSize,
              jpeg.getData(), jpeg.getDataSize());
  ipcServer->sendBinary(msg);
}

void RecorderApp::handleCaptureError(const juce::String &reason,
                                     bool fromPreview) {
  juce::DynamicObject::Ptr obj(new juce::DynamicObject());
  obj->setProperty("status", fromPreview ? "preview_error" : "error");
  obj->setProperty("reason", reason);
  if (!fromPreview && recordingActive.load()) {
    stopCapture(); // finalises whatever was written and reports "done"
  }
  if (ipcServer)
    ipcServer->sendStatus(juce::JSON::toString(juce::var(obj.get()), true));
}
