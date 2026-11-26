#include "RecorderApp.h"
#include "../SharedAudio.h"
#include "AudioReceiver.h"
#include "FFmpegMuxer.h"
#include "IPCServer.h"
#include "OutputManager.h"
#include "ProjectExporter.h"
#include "RecordingBorderWindow.h"
#include "RegionSelectorWindow.h"
#include "ScreenRecorder.h"
#include "../PreviewProtocol.h"

#include <CoreMedia/CoreMedia.h>
#include <juce_graphics/juce_graphics.h>
#include <CoreVideo/CoreVideo.h>

// ─── 音声ポンプスレッド ────────────────────────────────────────────
// AudioReceiver をポーリングして FFmpegMuxer に流す専用スレッド。

struct RecorderApp::AudioPumpThread : public juce::Thread {
  AudioPumpThread(AudioReceiver &ar, FFmpegMuxer &fm,
                  juce::CriticalSection &lock, double recStartSecs, double sr)
      : juce::Thread("DawCast Audio Pump"), receiver(ar), muxer(fm),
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
        juce::ScopedLock sl(muxerLock);
        muxer.writeAudioSamples(chunk, chunkHostTimeSecs);
      } else {
        juce::Thread::sleep(5);
      }
    }
  }

  AudioReceiver &receiver;
  FFmpegMuxer &muxer;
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
std::shared_ptr<const dawcast::Overlay>
renderTextOverlay(const juce::String &rawText, const juce::String &position,
                  int sizeLevel, int canvasW, int canvasH) {
  const juce::String text = rawText.trim();
  if (text.isEmpty() || canvasW <= 0 || canvasH <= 0)
    return nullptr;

  const bool portrait = canvasH > canvasW;
  const float base = static_cast<float>(std::min(canvasW, canvasH));
  float scale = 0.055f; // medium
  if (sizeLevel == 1)
    scale = 0.04f;
  else if (sizeLevel == 3)
    scale = 0.075f;
  const float fontPx = base * scale;
  const float pad = fontPx * 0.45f;
  const float maxTextW = static_cast<float>(canvasW) * 0.84f - 2.0f * pad;

  juce::AttributedString as;
  as.append(text, juce::Font(juce::FontOptions(fontPx, juce::Font::bold)),
            juce::Colours::white);
  as.setJustification(juce::Justification::centred);
  as.setWordWrap(juce::AttributedString::byWord);

  juce::TextLayout layout;
  layout.createLayout(as, maxTextW);
  const float textW = std::min(maxTextW, layout.getWidth());
  const float textH = layout.getHeight();
  const float boxW = textW + 2.0f * pad;
  const float boxH = textH + 2.0f * pad;

  // Safe-zone aware vertical placement.
  const auto h = static_cast<float>(canvasH);
  const float topY = h * (portrait ? 0.12f : 0.06f);
  const float bottomLimit = h * (portrait ? 0.72f : 0.92f);
  float boxY = topY;
  if (position == "center")
    boxY = (h - boxH) * 0.5f;
  else if (position == "bottom")
    boxY = bottomLimit - boxH;
  boxY = juce::jlimit(0.0f, std::max(0.0f, h - boxH), boxY);
  const float boxX = (static_cast<float>(canvasW) - boxW) * 0.5f;

  juce::Image img(juce::Image::ARGB, canvasW, canvasH, true,
                  juce::SoftwareImageType());
  {
    juce::Graphics g(img);
    const juce::Rectangle<float> box(boxX, boxY, boxW, boxH);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(box, fontPx * 0.35f);
    layout.draw(g, box.reduced(pad).withSizeKeepingCentre(textW, textH));
  }

  // JUCE ARGB images are premultiplied and stored B,G,R,A in memory on
  // Apple Silicon (little-endian) — the same layout as the capture frames.
  auto ov = std::make_shared<dawcast::Overlay>();
  ov->width = canvasW;
  ov->height = canvasH;
  ov->bgra.resize(static_cast<size_t>(canvasW) * canvasH * 4);
  {
    const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < canvasH; ++y) {
      const uint8_t *line = bd.getLinePointer(y);
      uint8_t *dst = ov->bgra.data() + static_cast<size_t>(y) * canvasW * 4;
      if (bd.pixelStride == 4) {
        std::memcpy(dst, line, static_cast<size_t>(canvasW) * 4);
      } else {
        for (int x = 0; x < canvasW; ++x) {
          const auto c = bd.getPixelColour(x, y);
          const auto a = c.getAlpha();
          dst[x * 4 + 0] = static_cast<uint8_t>(c.getBlue() * a / 255);
          dst[x * 4 + 1] = static_cast<uint8_t>(c.getGreen() * a / 255);
          dst[x * 4 + 2] = static_cast<uint8_t>(c.getRed() * a / 255);
          dst[x * 4 + 3] = a;
        }
      }
    }
  }
  ov->computeBounds();
  return ov;
}
} // namespace

// ─── RecorderApp ──────────────────────────────────────────────────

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
          static_cast<int>(CVPixelBufferGetHeight(pixbuf)));
      CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    }
    previewEncoding = false;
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
  stopPreview();
  if (recordingActive.load())
    stopCapture();

  if (ipcServer)
    ipcServer->stop();
}

void RecorderApp::systemRequestedQuit() { quit(); }

// ─── コマンドハンドラ（メッセージスレッド） ───────────────────────

void RecorderApp::handleCommand(const juce::String &jsonStr) {
  const juce::var parsed = juce::JSON::parse(jsonStr);
  if (!parsed.isObject())
    return;

  const juce::String cmd = parsed["cmd"].toString();

  if (cmd == "start" && !recordingActive.load())
    startCapture(parsed);
  else if (cmd == "stop" && recordingActive.load())
    stopCapture();
  else if (cmd == "preview_start")
    startPreview(parsed);
  else if (cmd == "preview_stop")
    stopPreview();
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
  if (!ScreenRecorder::hasScreenRecordingPermission()) {
    ipcServer->sendStatus(
        R"({"status":"error","reason":"screen_recording_permission_denied"})");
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
    muxSettings.crop.zoom =
        json.hasProperty("cropZoom") ? (double)json["cropZoom"] : 1.0;
    muxSettings.overlay = renderTextOverlay(
        json["overlayText"].toString(), json["overlayPosition"].toString(),
        static_cast<int>(json["overlaySize"]), kOutputWidth, kOutputHeight);

    currentProjectExport = json["projectExport"].toString();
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
      *audioReceiver, *ffmpegMuxer, muxerLock, recStartSecs, sampleRate);
  audioPump->startThread();

  // ── ScreenRecorder 起動 ────────────────────────────────────────
  // キャプチャは常にネイティブ解像度 (display.width × backingScaleFactor)。
  // Retina ディスプレイで 4K 選択時は真の 4K、それ以外は swscale で拡縮される。
  // CustomRegion は ScreenRecorder 内部で region.width × scale に設定される。
  if (!screenRecorder->startRecording(mode, kOutputFps, /*width=*/0,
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
  // region モード時のみ録画中の枠インジケータを表示する
  if (modeStr == "region" && regionW > 0 && regionH > 0 && recordingBorder)
    recordingBorder->show(regionX, regionY, regionW, regionH);
  ipcServer->sendStatus(R"({"status":"recording"})");
  DBG("DawCastRecorder: recording started → " +
      currentOutputFile.getFullPathName());
}

void RecorderApp::stopCapture() {
  recordingActive = false;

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

  // ── Resolve / Premiere timeline beside the recording ─────────
  juce::Array<juce::File> projectFiles;
  if (ffmpegMuxer && currentProjectExport.isNotEmpty() &&
      currentProjectExport != "none") {
    dawcast::RecordingInfo info;
    info.mediaFile = currentOutputFile;
    info.width = currentWidth;
    info.height = currentHeight;
    info.fps = currentFps;
    info.sampleRate = static_cast<int>(currentSampleRate);
    info.audioChannels = DawCastShm::kNumChannels;
    info.durationFrames = static_cast<juce::int64>(
        std::ceil(ffmpegMuxer->getLastDurationSeconds() * currentFps));
    projectFiles =
        dawcast::ProjectExporter::writeProjects(info, currentProjectExport);
  }

  // 完了通知: {"status":"done","path":"..."} をプラグインへ返す
  if (ipcServer) {
    juce::DynamicObject::Ptr obj(new juce::DynamicObject());
    obj->setProperty("status", juce::var(juce::String("done")));
    obj->setProperty("path", juce::var(currentOutputFile.getFullPathName()));
    juce::Array<juce::var> projects;
    for (const auto &f : projectFiles)
      projects.add(juce::var(f.getFullPathName()));
    obj->setProperty("projects", juce::var(projects));
    ipcServer->sendStatus(juce::JSON::toString(juce::var(obj.get())));
  }

  DBG("DawCastRecorder: recording stopped → " +
      currentOutputFile.getFullPathName());
}

// ─── Live preview ─────────────────────────────────────────────────

void RecorderApp::startPreview(const juce::var &json) {
  const juce::String mode = json["captureMode"].toString();
  const juce::String bundleId = json["applicationBundleId"].toString();
  if (previewRecorder->isRecording() && mode == previewMode &&
      bundleId == previewBundleId)
    return;
  stopPreview();

  if (!ScreenRecorder::hasScreenRecordingPermission()) {
    ipcServer->sendStatus(
        R"({"status":"preview_error","reason":"screen_recording_permission_denied"})");
    return;
  }

  previewMode = mode;
  previewBundleId = bundleId;
  ScreenRecorder::ApplicationTarget appTarget;
  auto captureMode = ScreenRecorder::CaptureMode::EntireDisplay;
  if (mode == "application") {
    captureMode = ScreenRecorder::CaptureMode::Application;
    appTarget.bundleID = bundleId.toStdString();
  }
  previewRecorder->startRecording(captureMode, DawCastPreview::kFps,
                                  DawCastPreview::kMaxWidth, /*height=*/0,
                                  appTarget, {});
  juce::Logger::writeToLog("DawCastRecorder: preview started (" + mode + ")");
}

void RecorderApp::stopPreview() {
  if (previewRecorder)
    previewRecorder->stopRecording();
  previewMode = {};
  previewBundleId = {};
}

void RecorderApp::sendPreviewFrame(const uint8_t *bgra, int stride, int w,
                                   int h) {
  if (bgra == nullptr || w <= 0 || h <= 0 || !ipcServer ||
      !ipcServer->hasClient())
    return;

  juce::Image img(juce::Image::RGB, w, h, false, juce::SoftwareImageType());
  {
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) {
      const uint8_t *src = bgra + static_cast<size_t>(y) * static_cast<size_t>(stride);
      for (int x = 0; x < w; ++x, src += 4)
        bd.setPixelColour(x, y, juce::Colour(src[2], src[1], src[0]));
    }
  }

  juce::MemoryOutputStream jpeg;
  juce::JPEGImageFormat fmt;
  fmt.setQuality(0.6f);
  if (!fmt.writeImageToStream(img, jpeg))
    return;

  juce::MemoryBlock msg(DawCastPreview::kHeaderSize + jpeg.getDataSize());
  DawCastPreview::writeHeader(static_cast<uint8_t *>(msg.getData()), w, h);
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
