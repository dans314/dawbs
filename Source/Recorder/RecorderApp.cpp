#include "RecorderApp.h"
#include "../ExportOptions.h"
#include "SessionDetect.h"
#include "AudioExport.h"
#include "../SharedAudio.h"
#include "AudioReceiver.h"
#include "CameraRecorder.h"
#include "CameraBackground.h"
#include "ClipTools.h"
#include "EffectsEngine.h"
#include "MicInput.h"
#include "VoiceDuck.h"
#include <mach/mach_time.h>
#include "FFmpegMuxer.h"
#include "IPCServer.h"
#include "OutputManager.h"
#include "RecordingBorderWindow.h"
#include "RegionSelectorWindow.h"
#include "ScreenRecorder.h"
#include "VideoFileSource.h"
#include "HotKeys.h"
#include "Reburn.h"
#include "../PreviewProtocol.h"
#include "../Caption.h"
#include "../SessionName.h"
#include "../QuickEdits.h"

#include <ApplicationServices/ApplicationServices.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>

// ─── 音声ポンプスレッド ────────────────────────────────────────────
// AudioReceiver をポーリングして FFmpegMuxer に流す専用スレッド。

struct RecorderApp::AudioPumpThread : public juce::Thread {
  AudioPumpThread(AudioReceiver &ar, FFmpegMuxer &fm, EffectsEngine &fx,
                  juce::CriticalSection &lock, double recStartSecs, double sr,
                  MicInput *micIn = nullptr, float duckDb = 0.0f, float micGainDb = 0.0f)
      : juce::Thread("DawBS Audio Pump"), receiver(ar), muxer(fm), effects(fx),
        muxerLock(lock), recordingStartSecs(recStartSecs), sampleRate(sr), mic(micIn) {
    if (mic != nullptr) {
      ducker.prepare(sr);
      ducker.setParams(duckDb, micGainDb);
      micBuf.assign(1024, 0.0f);
    }
  }

  void run() override {
    juce::AudioBuffer<float> buf(DawCastShm::kNumChannels, 1024);
    // Samples since the record press: the receiver starts at the press (v0.6.3),
    // minus anything already too old for the ring.
    int64_t samplesRead = receiver.samplesSkippedAtOpen();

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
        effects.pushAudio(chunk, chunkHostTimeSecs); // the visual reacts to the music only
        if (mic != nullptr) { // voice in, track ducked under it
          mic->pull(micBuf.data(), got, sampleRate);
          if (voiceTap) // COLLECT ALL: the dry voice as its own file
            voiceTap(micBuf.data(), got, chunkHostTimeSecs);
          ducker.process(chunk.getArrayOfWritePointers(), chunk.getNumChannels(), micBuf.data(), got);
        }
        // Never wait for the video thread here: the shared ring only holds
        // ~1.4 s, and blocking while a big frame is encoded made it overflow
        // (audible glitches). Queue the audio and hand it over whenever the
        // muxer is free.
        // makeCopyOf: a plain copy of `chunk` would only reference `buf`,
        // which the next read overwrites (that garbled the audio).
        juce::AudioBuffer<float> copy;
        copy.makeCopyOf(chunk);
        pending.push_back({std::move(copy), chunkHostTimeSecs});
        flushPending(false);
      } else {
        flushPending(false);
        juce::Thread::sleep(3);
      }
    }
    flushPending(true);
  }

  void flushPending(bool force) {
    if (pending.empty())
      return;
    // Force when stopping, or if the backlog grows past ~2 s.
    const bool mustWait = force || pending.size() > 96;
    if (mustWait)
      muxerLock.enter();
    else if (!muxerLock.tryEnter())
      return;
    for (auto &p : pending)
      muxer.writeAudioSamples(p.first, p.second);
    muxerLock.exit();
    pending.clear();
  }
  std::vector<std::pair<juce::AudioBuffer<float>, double>> pending;

  AudioReceiver &receiver;
  FFmpegMuxer &muxer;
  EffectsEngine &effects;
  juce::CriticalSection &muxerLock;
  double recordingStartSecs; // mach_absolute_time を秒変換した録画開始時刻
  double sampleRate;
  MicInput *mic = nullptr;     // optional voice mic (owned by RecorderApp)
  std::function<void(const float *, int, double)> voiceTap; // set before startThread()
  dawcast::VoiceDucker ducker;
  std::vector<float> micBuf;
};

// ─── Static-screen frame repeat ───────────────────────────────────
struct RecorderApp::FrameRepeater : public juce::Thread {
  FrameRepeater(RecorderApp &a, int fps) : juce::Thread("DawBS Frame Repeat"), app(a),
                                           periodMs(1000.0 / juce::jmax(1, fps)) {}
  void run() override {
    while (!threadShouldExit()) {
      // Follow: while the frame is still gliding toward the mouse, keep frames
      // coming at the full rate (ScreenCaptureKit sends nothing once the
      // screen is still, and the glide would stall or stutter).
      const bool gliding = app.followMouse.load() && app.ffmpegMuxer != nullptr && app.ffmpegMuxer->isFollowMoving();
      wait(gliding ? 4 : 50);
      const double now = juce::Time::getMillisecondCounterHiRes();
      // Otherwise only when the screen has been still for a while; 10
      // repeats a second is plenty for a still image.
      if (now - app.lastScreenFrameMs.load() < (gliding ? periodMs : 250.0))
        continue;
      CVPixelBufferRef pb = nullptr;
      {
        const juce::SpinLock::ScopedLockType l(app.lastFrameLock);
        pb = static_cast<CVPixelBufferRef>(app.lastScreenFrame);
        if (pb != nullptr)
          CVPixelBufferRetain(pb);
      }
      if (pb == nullptr)
        continue;
      app.writeScreenFrame(pb, RecorderApp::hostNowSeconds());
      CVPixelBufferRelease(pb);
      app.lastScreenFrameMs = gliding ? now : now - 150.0; // next: one frame / ~100 ms
    }
  }
  RecorderApp &app;
  double periodMs;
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

/** Like renderOverlay, but keeps only the rows that have pixels (a caption
 *  band): word pop makes one per word, so they must stay small. */
std::shared_ptr<const dawcast::Overlay> renderBandOverlay(int canvasW, int canvasH, const DrawFn &draw) {
  auto full = renderOverlay(canvasW, canvasH, draw);
  if (!full)
    return nullptr;
  auto band = std::make_shared<dawcast::Overlay>();
  band->width = canvasW;
  band->height = full->lastRow - full->firstRow + 1;
  band->originY = full->firstRow;
  const size_t rowBytes = static_cast<size_t>(canvasW) * 4;
  band->bgra.assign(full->bgra.begin() + static_cast<std::ptrdiff_t>(rowBytes * static_cast<size_t>(full->firstRow)),
                    full->bgra.begin() + static_cast<std::ptrdiff_t>(rowBytes * static_cast<size_t>(full->lastRow + 1)));
  band->computeBounds();
  return band->empty() ? nullptr : band;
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
      juce::Logger::writeToLog("DawBSRecorder: no plugin connected, quitting");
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
  // Replay buffers left behind by a crash or a force-quit: free that disk space.
  for (const auto &old : juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .findChildFiles(juce::File::findDirectories, false, "DawBSReplay_*"))
    old.deleteRecursively();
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
            .getChildFile("Library/Logs/DawBS/recorder.log");
    logFile.getParentDirectory().createDirectory();
    fileLogger = std::make_unique<juce::FileLogger>(
        logFile, "DawBSRecorder started (port " + juce::String(ipcPort) + ")",
        512 * 1024);
    juce::Logger::setCurrentLogger(fileLogger.get());
  }

  ipcServer = std::make_unique<IPCServer>();
  screenRecorder = std::make_unique<ScreenRecorder>();
  previewRecorder = std::make_unique<ScreenRecorder>();
  cameraRecorder = std::make_unique<CameraRecorder>();
  cameraBg = std::make_unique<CameraBackground>();
  overlayRecorder = std::make_unique<ScreenRecorder>();
  videoSource = std::make_unique<VideoFileSource>();

  // Global shortcuts (work while the plug-in window is minimised): tell the
  // plug-in, which starts / stops / pauses with its current settings.
  HotKeys::setCallback([this](const juce::String &action) {
    if (action == "record") {
      if (recordingActive.load())
        HotKeys::playSound("Pop"); // a start makes its own count-in ticks
    } else if (recordingActive.load())
      HotKeys::playSound(paused ? "Tink" : "Morse");
    juce::Logger::writeToLog("DawBSRecorder: shortcut " + action);
    if (ipcServer)
      ipcServer->sendStatus("{\"status\":\"hotkey\",\"action\":\"" + action + "\"}");
  });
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
    setLastScreenFrame(pixbuf);
    writeScreenFrame(pixbuf, ts);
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
    { // tell the plugin which part of the desktop the preview shows (follow-mouse)
      double bx = 0, by = 0, bw = 0, bh = 0;
      previewRecorder->getCaptureBounds(bx, by, bw, bh);
      const juce::String key = juce::String(bx) + "," + juce::String(by) + "," +
                               juce::String(bw) + "," + juce::String(bh);
      juce::MessageManager::callAsync([this, key] {
        if (key == lastBoundsSent || !ipcServer)
          return;
        lastBoundsSent = key;
        ipcServer->sendStatus("{\"status\":\"capture_bounds\",\"rect\":\"" + key + "\"}");
      });
    }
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
      const bool fatal = recordingActive.load() && recordingFromCamera.load() &&
                         reason != "camera_permission_pending";
      handleCaptureError(reason, !fatal);
    });
  });

  // Camera frames feed: the recording (as main source or bubble) and the
  // previews (main preview in camera mode, or the bubble thumbnail).
  cameraRecorder->setFrameCallback([this](CMSampleBufferRef sampleBuffer,
                                          double ts) {
    CVPixelBufferRef raw = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (!raw)
      return;
    // EXTRA > CAMERA BG: the bubble and the preview get the processed frame;
    // the camera's own file (and camera-as-main-source) keep the plain one.
    CVPixelBufferRef processed =
        recordingFromCamera.load() || previewFromCamera.load() ? nullptr : cameraBg->process(raw);
    CVPixelBufferRef pixbuf = processed != nullptr ? processed : raw;
    CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    const auto *data =
        static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf));
    const auto stride = static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf));
    const auto w = static_cast<int>(CVPixelBufferGetWidth(pixbuf));
    const auto h = static_cast<int>(CVPixelBufferGetHeight(pixbuf));
    const bool hasAlpha = processed != nullptr && cameraBg->mode() == CameraBackground::kRemove;

    if (recordingActive.load()) {
      if (recordingFromCamera.load()) {
        juce::ScopedLock sl(muxerLock);
        ffmpegMuxer->writeVideoFrame(data, stride, w, h, ts);
      } else if (recordingOverlayKind.load() == 1) {
        ffmpegMuxer->updatePipFrame(data, stride, w, h); // own lock: screen frames don't wait
        if (processed == nullptr) {
          writeCameraFile(data, stride, w, h, ts);
        } else { // the plain camera for the camera file
          CVPixelBufferLockBaseAddress(raw, kCVPixelBufferLock_ReadOnly);
          writeCameraFile(static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(raw)),
                          static_cast<int>(CVPixelBufferGetBytesPerRow(raw)),
                          static_cast<int>(CVPixelBufferGetWidth(raw)),
                          static_cast<int>(CVPixelBufferGetHeight(raw)), ts);
          CVPixelBufferUnlockBaseAddress(raw, kCVPixelBufferLock_ReadOnly);
        }
      }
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
        sendPreviewFrame(data, stride, w, h, true, hasAlpha);
      }
    }
    CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
    if (processed != nullptr)
      CVPixelBufferRelease(processed);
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
    if (recordingActive.load() && recordingOverlayKind.load() == 2)
      ffmpegMuxer->updatePipFrame(data, stride, w, h);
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
    juce::Logger::writeToLog("DawBSRecorder: could not listen on port " +
                             juce::String(ipcPort));
  watchdog = std::make_unique<Watchdog>(*this);

  DBG("DawBSRecorder: IPCServer listening on port " + juce::String(ipcPort));
}

void RecorderApp::shutdown() {
  watchdog.reset();
  replayTimer.reset();
  stopPreview();
  if (cameraRecorder)
    cameraRecorder->stop();
  if (overlayRecorder)
    overlayRecorder->stopRecording();
  if (videoSource)
    videoSource->stop();
  HotKeys::setPreset(0);
  if (recordingActive.load())
    stopCapture();

  if (ipcServer)
    ipcServer->stop();
}

void RecorderApp::systemRequestedQuit() { quit(); }

void RecorderApp::setLastScreenFrame(void *pixelBuffer) {
  auto *pb = static_cast<CVPixelBufferRef>(pixelBuffer);
  if (pb != nullptr)
    CVPixelBufferRetain(pb);
  CVPixelBufferRef old = nullptr;
  {
    const juce::SpinLock::ScopedLockType l(lastFrameLock);
    old = static_cast<CVPixelBufferRef>(lastScreenFrame);
    lastScreenFrame = pb;
  }
  if (old != nullptr)
    CVPixelBufferRelease(old);
  lastScreenFrameMs = juce::Time::getMillisecondCounterHiRes();
}

void RecorderApp::writeScreenFrame(void *pixelBuffer, double ts) {
  auto *pixbuf = static_cast<CVPixelBufferRef>(pixelBuffer);
  CVPixelBufferLockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
  const auto *data = static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(pixbuf));
  const auto stride = static_cast<int>(CVPixelBufferGetBytesPerRow(pixbuf));
  const auto srcW = static_cast<int>(CVPixelBufferGetWidth(pixbuf));
  const auto srcH = static_cast<int>(CVPixelBufferGetHeight(pixbuf));
  {
    juce::ScopedLock sl(muxerLock);
    if (followMouse.load() || clickRipplesOn.load() || (collectAll && recordingActive.load())) {
      double bx = 0, by = 0, bw = 0, bh = 0;
      screenRecorder->getCaptureBounds(bx, by, bw, bh);
      if (bw > 0 && bh > 0) {
        CGEventRef ev = CGEventCreate(nullptr);
        const CGPoint cursor = CGEventGetLocation(ev);
        CFRelease(ev);
        const double fx = (cursor.x - bx) / bw, fy = (cursor.y - by) / bh;
        const bool onScreen = fx >= 0.0 && fx <= 1.0 && fy >= 0.0 && fy <= 1.0;
        // Mouse on another screen: hold the frame where it is.
        if (onScreen)
          ffmpegMuxer->setFollowTarget(fx, fy, srcW / bw);
        // CLICKS: the button's state, polled (no Input Monitoring permission needed).
        const bool down = CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft);
        const bool clicked = down && !mouseWasDown;
        mouseWasDown = down;
        if (clicked && onScreen && clickRipplesOn.load() && recordingActive.load())
          ffmpegMuxer->noteClick(ts);
        // COLLECT ALL: the mouse path, on the take's timeline (pauses removed)
        if (collectAll && recordingActive.load() && onScreen) {
          bool inPause = false;
          const double pausedSecs = ffmpegMuxer->pausedBefore(ts, inPause);
          if (!inPause) {
            const juce::ScopedLock ml(mouseLock);
            if (takeStartHost < 0.0)
              takeStartHost = ts;
            if (clicked || ts - lastMouseLogTs >= 1.0 / 30.0) {
              lastMouseLogTs = ts;
              mousePath.push_back({ts - takeStartHost - pausedSecs, (float)fx, (float)fy, down});
            }
          }
        }
      }
    }
    if (recordingActive.load())
      ffmpegMuxer->writeVideoFrame(data, stride, srcW, srcH, ts);
  }
  if (fullFileWanted && recordingActive.load())
    writeFullFile(data, stride, srcW, srcH, ts);
  CVPixelBufferUnlockBaseAddress(pixbuf, kCVPixelBufferLock_ReadOnly);
}

// macOS only re-reads the Screen Recording permission when a process starts,
// so a switch flipped in System Settings is invisible to this process.
// Quit; the plugin starts a fresh recorder that sees the new setting.
void RecorderApp::restartForPermission(int delayMs) {
  if (permissionRestartPending || recordingActive.load())
    return;
  permissionRestartPending = true;
  juce::Logger::writeToLog("DawBSRecorder: no Screen Recording permission, restarting in " +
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
  else if (cmd == "pause" && recordingActive.load())
    pauseCapture();
  else if (cmd == "resume" && recordingActive.load())
    resumeCapture();
  else if (cmd == "replay_save" && recordingActive.load() && replaySeconds > 0.0)
    saveReplay();
  else if (cmd == "preview_start")
    startPreview(parsed);
  else if (cmd == "preview_stop")
    stopPreview();
  else if (cmd == "list_sources")
    listSources();
  else if (cmd == "sound")
    HotKeys::playSound(parsed["name"].toString().toRawUTF8());
  else if (cmd == "set_hotkeys")
    HotKeys::setPreset(static_cast<int>(parsed["preset"]));
  else if (cmd == "session_info")
    lookupSessionAsync(parsed["bundleId"].toString()); // replies with {"status":"session"}
  else if (cmd == "quit")
    quit(); // プラグイン(DAW)が終了する際にプロセスを正常終了させる
}

void RecorderApp::lookupSessionAsync(const juce::String &bundleId) {
  if (bundleId.isEmpty() || sessionLookupRunning.exchange(true))
    return;
  juce::Thread::launch([this, bundleId] {
    const auto r = SessionDetect::detect(bundleId.toStdString(), true);
    bool changed;
    {
      const juce::ScopedLock sl(sessionLock);
      changed = r.name != cachedSession || bundleId != cachedSessionBundle;
      cachedSession = r.name;
      cachedSessionBundle = bundleId;
      cachedSessionMs = juce::Time::getMillisecondCounter();
    }
    if (changed)
      juce::Logger::writeToLog("DawBSRecorder: session name '" + r.name + "'" +
                               (r.source.isNotEmpty() ? " from " + r.source : juce::String(" (not found)")) +
                               (r.path.isNotEmpty() ? " " + r.path : juce::String()));
    juce::MessageManager::callAsync([this, name = r.name] {
      sessionLookupRunning = false;
      if (ipcServer) {
        juce::DynamicObject::Ptr o(new juce::DynamicObject());
        o->setProperty("status", "session");
        o->setProperty("name", name);
        ipcServer->sendStatus(juce::JSON::toString(juce::var(o.get()), true));
      }
    });
  });
}

juce::String RecorderApp::sessionNameNow(const juce::String &bundleId) {
  {
    const juce::ScopedLock sl(sessionLock);
    if (bundleId == cachedSessionBundle && cachedSession.isNotEmpty() &&
        juce::Time::getMillisecondCounter() - cachedSessionMs < 60000)
      return cachedSession;
  }
  // No fresh answer: the quick sources only (title + open files), no Spotlight wait.
  const auto r = SessionDetect::detect(bundleId.toStdString(), false);
  juce::Logger::writeToLog("DawBSRecorder: session name at record '" + r.name + "'" +
                           (r.source.isNotEmpty() ? " from " + r.source : juce::String(" (not found)")));
  return r.name;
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

  // The DAW's bundle id also picks the display in Screen mode ("where my DAW is").
  appTarget.bundleID = json["applicationBundleId"].toString().toStdString();
  appTarget.displayID = static_cast<uint32_t>(static_cast<juce::int64>(json["displayId"]));
  if (modeStr == "application") {
    mode = ScreenRecorder::CaptureMode::Application;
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
  const int kOutputFps = static_cast<int>(json["fps"]) == 30 ? 30 : 60;
  const int codecSel = useProRes ? (int)dawcast::kCodecProRes
                       : json.hasProperty("codec") ? juce::jlimit(0, 1, static_cast<int>(json["codec"]))
                                                   : (int)dawcast::kCodecH264;
  exportSizeMode = json.hasProperty("sizeMode") ? juce::jlimit(0, 3, static_cast<int>(json["sizeMode"]))
                                                : dawcast::kSizeHigh;

  // ── 保存先ディレクトリ（プラグインから指定された場合は上書き） ────────
  if (takeBaseDir != juce::File()) // undo the last take's own folder first
    outputManager->setOutputDirectory(takeBaseDir);
  if (const juce::String outputPath = json["outputPath"].toString(); outputPath.isNotEmpty())
    outputManager->setOutputDirectory(juce::File(outputPath));
  takeBaseDir = outputManager->getOutputDirectory();

  // ── 出力ファイルパスを確定 ─────────────────────────────────────
  fileBase = OutputManager::sanitise(json["fileBase"].toString());
  if (static_cast<bool>(json["fileBaseAuto"])) {
    // The recorder can read the DAW's window title (the plug-in can't when
    // the DAW runs plug-ins in a helper process, as Bitwig does).
    juce::String session = sessionNameNow(json["applicationBundleId"].toString());
    if (session.isEmpty())
      session = json["sessionHint"].toString();
    fileBase = OutputManager::sanitise(
        dawcast::defaultFileBase(session, static_cast<double>(json["bpm"])));
  }
  if (fileBase.isEmpty())
    fileBase = "Session - DAWBS";
  const int platform = dawcast::platformFromString(json["platform"].toString().toStdString());
  const bool tallOut = dawcast::isTallFormat(kOutputWidth, kOutputHeight);
  perAppExport = platform == dawcast::kAllApps && tallOut &&
                 static_cast<double>(json["replaySeconds"]) <= 0.0;
  const bool proResOut = codecSel == dawcast::kCodecProRes && !perAppExport;
  exportHevc = codecSel == dawcast::kCodecHEVC;
  // A take that will make several files (WAV, camera, full screen, trimmed
  // copy, per-app versions) can get its own folder, named after the take.
  {
    const bool replayTake = static_cast<double>(json["replaySeconds"]) > 0.0;
    const bool cameraFile = static_cast<bool>(json["exportCamera"]) &&
                            json["overlaySource"].toString() == "camera" && modeStr != "camera";
    const bool fullFile = static_cast<bool>(json["exportFullScreen"]) && static_cast<bool>(json["followMouse"]);
    const bool several = static_cast<bool>(json["exportWav"]) || cameraFile || fullFile || perAppExport ||
                         static_cast<bool>(json["keepMaster"]) ||
                         static_cast<double>(json["trimLeadSeconds"]) > 0.0;
    if (static_cast<bool>(json["groupFolder"]) && several && !replayTake) {
      const auto folder = outputManager->getOutputDirectory().getNonexistentChildFile(fileBase, "", true);
      if (folder.createDirectory().wasOk()) {
        outputManager->setOutputDirectory(folder);
        juce::Logger::writeToLog("DawBSRecorder: take folder " + folder.getFullPathName());
      }
    }
  }
  containerSel = juce::jlimit(0, 2, static_cast<int>(json["container"]));
  currentOutputFile = outputManager->uniqueFile(fileBase, proResOut ? "mov" : containerSel > 0 ? "mkv" : "mp4");
  masterFile = juce::File();
  pendingVariants.clear();
  if (perAppExport) // clean master, finished per app after the take
    masterFile = currentOutputFile = outputManager->uniqueFile("." + fileBase + " master", "mp4");
  paused = false;

  // ── FFmpegMuxer を開く ─────────────────────────────────────────
  {
    FFmpegMuxer::Settings muxSettings;
    muxSettings.outputFile = currentOutputFile;
    muxSettings.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    muxSettings.numChannels = DawCastShm::kNumChannels;
    muxSettings.width = kOutputWidth;
    muxSettings.height = kOutputHeight;
    muxSettings.fps = kOutputFps;
    muxSettings.useProRes = proResOut;
    muxSettings.useHevc = exportHevc;
    // A per-app master is re-encoded afterwards: keep it at least High.
    const int masterSize = perAppExport ? juce::jmax(exportSizeMode, (int)dawcast::kSizeHigh) : exportSizeMode;
    muxSettings.videoBitrate = dawcast::videoBitrate(exportHevc ? dawcast::kCodecHEVC : dawcast::kCodecH264,
                                                     masterSize, kOutputWidth, kOutputHeight, kOutputFps);
    muxSettings.audioBitrate = dawcast::audioBitrate(exportSizeMode);
    muxSettings.framing = json["framing"].toString() == "fill"
                              ? dawcast::Framing::Fill
                              : dawcast::Framing::Fit;
    muxSettings.crop.centreX =
        json.hasProperty("cropCentreX") ? (double)json["cropCentreX"] : 0.5;
    muxSettings.crop.centreY =
        json.hasProperty("cropCentreY") ? (double)json["cropCentreY"] : 0.5;
    muxSettings.followMouse = static_cast<bool>(json["followMouse"]);
    muxSettings.sourceCrop = {static_cast<double>(json["cropL"]), static_cast<double>(json["cropT"]),
                              static_cast<double>(json["cropR"]), static_cast<double>(json["cropB"])};
    fullSourceCrop = muxSettings.sourceCrop;
    dawcast::followParams(json.hasProperty("followSpeed") ? static_cast<int>(json["followSpeed"]) : 1, muxSettings.followEase,
                          muxSettings.followDeadZone);
    // (followEase stays per 1/60 s: the muxer scales it by real time)
    followMouse = muxSettings.followMouse && !fromCamera;
    muxSettings.cursorHighlight = static_cast<bool>(json["cursorHighlight"]) && followMouse.load();
    // EXTRA > CLICKS
    muxSettings.clickRipples = static_cast<bool>(json["clickRipples"]) && !fromCamera;
    clickRipplesOn = muxSettings.clickRipples;
    mouseWasDown = false;
    muxSettings.crop.zoom =
        json.hasProperty("cropZoom") ? (double)json["cropZoom"] : 1.0;
    // EXTRA > SAFE ZONES off: no app safe areas at all.
    const bool safeZonesOn = !json.hasProperty("safeZones") || static_cast<bool>(json["safeZones"]);
    const dawcast::SafeZone zone =
        safeZonesOn ? dawcast::safeZoneFor(platform == dawcast::kAllApps ? dawcast::kUniversal : platform,
                                           kOutputWidth, kOutputHeight)
                    : dawcast::SafeZone{};
    const juce::String overlaySrc = json["overlaySource"].toString();
    const juce::File overlayFile(json["overlayFile"].toString());
    int overlayKind = overlaySrc == "camera" ? (fromCamera ? 0 : 1)
                      : (overlaySrc == "window" || overlaySrc == "display") ? 2
                      : overlaySrc == "image" ? 3
                      : overlaySrc == "video" ? 4
                                              : 0;
    overlayStillImage = {};
    recordingVideoFile = juce::File();
    if (overlayKind == 3) {
      overlayStillImage = overlayFile.existsAsFile()
                              ? juce::ImageFileFormat::loadFrom(overlayFile).convertedToFormat(
                                    juce::Image::ARGB)
                              : juce::Image();
      if (!overlayStillImage.isValid())
        overlayKind = 0;
    } else if (overlayKind == 4) {
      if (overlayFile.existsAsFile())
        recordingVideoFile = overlayFile;
      else
        overlayKind = 0;
    }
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
    // EXTRA > CAMERA BG: Remove gives the camera alpha; CUTOUT drops the bubble's shape.
    configureCameraBg(json);
    muxSettings.pip.srcAlpha = overlayKind == 1 && static_cast<int>(json["camBg"]) == 2;
    muxSettings.pip.cutout = overlayKind == 1 && static_cast<bool>(json["pipCutout"]) && muxSettings.pip.srcAlpha;
    if (json.hasProperty("pipPosX")) { // dragged in the preview
      muxSettings.pip.posX = static_cast<double>(json["pipPosX"]);
      muxSettings.pip.posY = static_cast<double>(json["pipPosY"]);
    }
    if (const auto bz = dawcast::bubbleZoneFor(platform, kOutputWidth, kOutputHeight); safeZonesOn && bz.active()) {
      muxSettings.pip.safeTop = bz.top;
      muxSettings.pip.safeBottom = bz.bottom;
      muxSettings.pip.safeLeft = bz.left;
      muxSettings.pip.safeRight = muxSettings.pip.corner >= 2 ? bz.rightFor(1.0, 1.0) : bz.right; // low: clear of the button rail
    }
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
      const float wmX = json.hasProperty("wmX") ? (float)static_cast<double>(json["wmX"]) : -1.0f;
      const float wmY = json.hasProperty("wmY") ? (float)static_cast<double>(json["wmY"]) : -1.0f;
      const juce::String title = json["titleText"].toString();
      const double titleSecs = static_cast<double>(json["titleSeconds"]);
      const bool hasTitle = title.trim().isNotEmpty() && titleSecs > 0.0;
      auto staticLayer = [&](const dawcast::SafeZone &z) { // kept as a band of rows: MBs smaller
        return renderBandOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
          dawcast::drawWatermark(g, r, W, H, wmText, logo, corner, opacity, z, wmX, wmY);
          dawcast::drawCaption(g, r, W, H, caption, style, z);
        });
      };
      auto titleLayer = [&](const dawcast::SafeZone &z) {
        return hasTitle ? renderBandOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
          dawcast::drawTitleCard(g, r, W, H, title, style, z);
        })
                        : nullptr;
      };
      const double fade = static_cast<double>(json["fadeSeconds"]);
      if (perAppExport) {
        // Master stays clean; each app gets its own text layer afterwards.
        for (int app : {dawcast::kTikTok, dawcast::kReels, dawcast::kShorts}) {
          const auto z = safeZonesOn ? dawcast::safeZoneFor(app, W, H) : dawcast::SafeZone{};
          Reburn::Variant v;
          v.output = outputManager->uniqueFile(fileBase + " - " + dawcast::platformLabel(app), "mp4");
          v.overlay = staticLayer(z);
          v.titleOverlay = titleLayer(z);
          v.titleSeconds = hasTitle ? titleSecs : 0.0;
          v.fadeInSeconds = v.fadeOutSeconds = fade;
          pendingVariants.push_back(v);
        }
      } else if (static_cast<bool>(json["fxWordPop"]) && dawcast::captionWordCount(caption) > 0 &&
                 dawcast::captionWordCount(caption) <= 40) {
        // Word pop: watermark stays; the caption builds up one word per hit.
        muxSettings.overlay = renderOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
          dawcast::drawWatermark(g, r, W, H, wmText, logo, corner, opacity, zone, wmX, wmY);
        });
        const int words = dawcast::captionWordCount(caption);
        for (int k = 1; k <= words; ++k)
          muxSettings.wordOverlays.push_back(renderBandOverlay(W, H, [&](juce::Graphics &g, juce::Rectangle<float> r) {
            dawcast::drawCaption(g, r, W, H, caption, style, zone, nullptr, k);
          }));
        if (hasTitle) {
          muxSettings.titleOverlay = titleLayer(zone);
          muxSettings.titleSeconds = titleSecs;
        }
      } else {
        muxSettings.overlay = staticLayer(zone);
        if (hasTitle) {
          muxSettings.titleOverlay = titleLayer(zone);
          muxSettings.titleSeconds = titleSecs;
        }
      }
    }
    muxSettings.fadeInSeconds = static_cast<double>(json["fadeSeconds"]);
    fadeSeconds = muxSettings.fadeInSeconds;
    lastTakeHadCards = false;

    // EXTRA > BRAND KIT: lower third over the take, intro before it, end card after it.
    brandKit = dawcast::BrandKit::fromVar(json["brandKitData"]);
    brandLogo = {};
    if (json.hasProperty("brandKitData") && !brandKit.isEmpty()) {
      if (const juce::File lf(brandKit.logo); brandKit.logo.isNotEmpty() && lf.existsAsFile())
        brandLogo = juce::ImageFileFormat::loadFrom(lf).convertedToFormat(juce::Image::ARGB);
      brandZone = zone;
      const auto kit = brandKit;
      const auto logo = brandLogo;
      // Draw with juce::Graphics straight onto the BGRA canvas (same byte order as ARGB).
      auto withGraphics = [](uint8_t *canvas, int stride, int w, int y0, int h,
                             const std::function<void(juce::Graphics &)> &draw) {
        juce::Image img(juce::Image::ARGB, w, h, false, juce::SoftwareImageType());
        {
          juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
          for (int y = 0; y < h; ++y)
            std::memcpy(bd.getLinePointer(y), canvas + (size_t)(y0 + y) * (size_t)stride, (size_t)w * 4);
        }
        {
          juce::Graphics g(img);
          g.addTransform(juce::AffineTransform::translation(0.0f, (float)-y0));
          draw(g);
        }
        const juce::Image::BitmapData bd(img, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < h; ++y) {
          uint8_t *dst = canvas + (size_t)(y0 + y) * (size_t)stride;
          std::memcpy(dst, bd.getLinePointer(y), (size_t)w * 4);
          for (int x = 0; x < w; ++x)
            dst[x * 4 + 3] = 255; // the canvas stays opaque
        }
      };
      if (static_cast<bool>(json["lowerThird"]) && kit.name.trim().isNotEmpty()) {
        muxSettings.brandLayer = [kit, z = zone, withGraphics](uint8_t *c, int stride, int w, int h, double t) {
          const float amount = dawcast::brand::lowerThirdAmount(t);
          if (amount <= 0.0f)
            return;
          // only the band where the lower third sits (bottom 40 %) is redrawn
          const int y0 = (int)(h * 0.4);
          withGraphics(c, stride, w, y0, h - y0, [&](juce::Graphics &g) {
            dawcast::brand::drawLowerThird(g, {0.0f, 0.0f, (float)w, (float)h}, w, h, kit, z, amount);
          });
        };
      }
      if (static_cast<bool>(json["brandIntro"])) {
        muxSettings.introSeconds = dawcast::brand::kIntroSeconds;
        muxSettings.introCard = [kit, logo, withGraphics](uint8_t *c, int stride, int w, int h, double t) {
          withGraphics(c, stride, w, 0, h, [&](juce::Graphics &g) {
            dawcast::brand::drawIntroCard(g, {0.0f, 0.0f, (float)w, (float)h}, w, h, kit, logo, t);
          });
        };
      }
      if (static_cast<bool>(json["brandOutro"])) {
        muxSettings.endSeconds = dawcast::brand::kEndSeconds;
        muxSettings.endCard = [kit, logo, withGraphics](uint8_t *c, int stride, int w, int h, double t) {
          withGraphics(c, stride, w, 0, h, [&](juce::Graphics &g) {
            dawcast::brand::drawEndCard(g, {0.0f, 0.0f, (float)w, (float)h}, w, h, kit, logo, t);
          });
        };
      }
    }
    trimLeadSeconds = static_cast<double>(json["trimLeadSeconds"]);
    lastTakeHadCards = muxSettings.introSeconds > 0.0 || muxSettings.endSeconds > 0.0;

    // Audio-synced visualizer.
    {
      EffectsEngine::Config fx;
      fx.visualizer.style = static_cast<int>(json["visStyle"]);
      fx.visualizer.position = static_cast<int>(json["visPosition"]);
      if (json.hasProperty("visY"))
        fx.visualizer.customY = (float)static_cast<double>(json["visY"]);
      if (json.hasProperty("visColour"))
        fx.visualizer.colour = (uint32_t)json["visColour"].toString().getHexValue64();
      fx.sampleRate = muxSettings.sampleRate;
      fx.fx.wordPop = !muxSettings.wordOverlays.empty();
      effects->configure(fx);
      if (effects->needsFrames())
        muxSettings.frameEffects = [this](uint8_t *c, int st, int w, int h, double t) {
          effects->draw(c, st, w, h, t);
        };
      muxSettings.fx = fx.fx;
      if (fx.fx.any())
        muxSettings.reactive = [this](double t) { return effects->reactiveAt(t); };
    }
    muxSettings.pip.layout = 0; // bubble

    // WAV of exactly what goes into the video (and the replay audio ring).
    exportWav = static_cast<bool>(json["exportWav"]);
    audioFormatSel = json.hasProperty("audioFormat") ? juce::jlimit(1, 3, static_cast<int>(json["audioFormat"])) : 1;
    {
      const juce::ScopedLock wl(wavLock);
      wavWriter.reset();
      currentWavFile = juce::File();
      replayAudio.setSize(0, 0);
      replayAudioPos = 0;
      replayAudioFilled = 0;
    }
    if (exportWav) {
      const double replayLen = static_cast<double>(json["replaySeconds"]);
      if (replayLen > 0.0) {
        const juce::ScopedLock wl(wavLock);
        replayAudio.setSize(DawCastShm::kNumChannels,
                            (int)(muxSettings.sampleRate * (replayLen + 15.0)));
        replayAudio.clear();
      } else {
        currentWavFile = outputManager->uniqueFile(fileBase, "wav");
        juce::WavAudioFormat wav;
        auto stream = std::make_unique<juce::FileOutputStream>(currentWavFile);
        if (stream->openedOk()) {
          if (auto *w = wav.createWriterFor(stream.get(), muxSettings.sampleRate,
                                            (unsigned)DawCastShm::kNumChannels, 24, {}, 0)) {
            stream.release(); // owned by the writer now
            const juce::ScopedLock wl(wavLock);
            wavWriter.reset(w);
          }
        }
        if (!wavWriter)
          currentWavFile = juce::File();
      }
    }
    // Camera bubble → also its own file?
    // EXTRA > COLLECT ALL: everything needed to reframe the take later.
    collectAll = static_cast<bool>(json["keepMaster"]) && !fromCamera;
    cameraFileWanted = (static_cast<bool>(json["exportCamera"]) || collectAll) && overlayKind == 1 &&
                       !fromCamera && static_cast<double>(json["replaySeconds"]) <= 0.0;
    cameraMuxOpen = false;
    cameraFile = cameraFileWanted ? outputManager->uniqueFile(fileBase + " - CAMERA", "mp4")
                                  : juce::File();
    // Follow mode → also the plain full-screen recording (Fit, no text) for post.
    fullFileWanted = ((static_cast<bool>(json["exportFullScreen"]) && followMouse.load()) || collectAll) &&
                     static_cast<double>(json["replaySeconds"]) <= 0.0;
    {
      const juce::ScopedLock ml(mouseLock);
      mousePath.clear();
      takeStartHost = lastMouseLogTs = -1.0;
    }
    mouseFile = collectAll ? outputManager->uniqueFile(fileBase + " - MOUSE", "json") : juce::File();
    {
      const juce::ScopedLock vl(voiceLock);
      voiceWriter.reset();
      voiceStartHost = -1.0;
    }
    voiceFile = juce::File();
    fullMuxOpen = false;
    fullLongSide = juce::jmax(kOutputWidth, kOutputHeight);
    fullFps = kOutputFps;
    fullFile = fullFileWanted ? outputManager->uniqueFile(fileBase + " - FULL SCREEN", "mp4") : juce::File();
    if (exportWav || cameraFileWanted || fullFileWanted)
      muxSettings.audioTap = [this](const juce::AudioBuffer<float> &b, double t) { tapAudio(b, t); };

    // Instant replay: record into rolling MPEG-TS segments instead of a take.
    replaySeconds = static_cast<double>(json["replaySeconds"]);
    if (replaySeconds > 0.0) {
      replayDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                      .getChildFile("DawBSReplay_" + juce::String(juce::Time::currentTimeMillis()));
      replayDir.createDirectory();
      replaySegments.clear();
      replaySegmentIndex = 0;
      const auto first = replayDir.getChildFile("seg00000.ts");
      replaySegments.push_back(first);
      muxSettings.outputFile = first;
      muxSettings.segmented = true;
      muxSettings.useProRes = false; // MPEG-TS segments carry H.264 only
      muxSettings.useHevc = false;
    }

    currentWidth = kOutputWidth;
    currentHeight = kOutputHeight;
    currentFps = kOutputFps;
    currentSampleRate = muxSettings.sampleRate;

    juce::ScopedLock sl(muxerLock);
    bool opened = ffmpegMuxer->open(muxSettings);
    if (!opened && muxSettings.useHevc) { // no HEVC encoder on this Mac: H.264 instead
      juce::Logger::writeToLog("DawBS: HEVC encoder unavailable, using H.264");
      muxSettings.useHevc = false;
      exportHevc = false;
      muxSettings.videoBitrate = dawcast::videoBitrate(dawcast::kCodecH264, exportSizeMode, kOutputWidth,
                                                       kOutputHeight, kOutputFps);
      opened = ffmpegMuxer->open(muxSettings);
    }
    if (!opened) {
      ipcServer->sendStatus(
          R"({"status":"error","reason":"muxer open failed"})");
      return;
    }
    if (overlayKind == 3 && overlayStillImage.isValid()) {
      const juce::Image::BitmapData bd(overlayStillImage, juce::Image::BitmapData::readOnly);
      ffmpegMuxer->updatePipFrame(bd.data, bd.lineStride, overlayStillImage.getWidth(),
                                  overlayStillImage.getHeight());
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
  if (json.hasProperty("timestamp")) // how long the start took (the audio is lined up either way since v0.6.3)
    juce::Logger::writeToLog("DawBSRecorder: audio opened " +
                             juce::String(juce::Time::currentTimeMillis() - (juce::int64)json["timestamp"]) +
                             " ms after record was pressed");
  // Optional mic: mixed into the take, with the master ducked while you talk.
  MicInput *micForTake = nullptr;
  if (const juce::String micName = json["micDevice"].toString(); micName.isNotEmpty()) {
    if (!micInput)
      micInput = std::make_unique<MicInput>();
    const int micChannel = json.hasProperty("micChannel") ? static_cast<int>(json["micChannel"]) : -1;
    if (micInput->open(micName, micChannel)) {
      micInput->startTake();
      micForTake = micInput.get();
    } else {
      ipcServer->sendStatus(R"({"status":"warning","reason":"mic open failed"})");
    }
  }
  audioPump = std::make_unique<AudioPumpThread>(
      *audioReceiver, *ffmpegMuxer, *effects, muxerLock, recStartSecs, sampleRate, micForTake,
      dawcast::duckDbFor(static_cast<int>(json["micDuck"])),
      static_cast<float>(static_cast<double>(json["micGainDb"])));
  if (collectAll && micForTake != nullptr) { // COLLECT ALL: the dry voice
    voiceFile = outputManager->uniqueFile(fileBase + " - VOICE", "wav");
    juce::WavAudioFormat wavFmt;
    auto stream = std::make_unique<juce::FileOutputStream>(voiceFile);
    if (stream->openedOk())
      if (auto *wr = wavFmt.createWriterFor(stream.get(), sampleRate > 0.0 ? sampleRate : 48000.0, 1, 24, {}, 0)) {
        stream.release();
        const juce::ScopedLock vl(voiceLock);
        voiceWriter.reset(wr);
      }
    if (voiceWriter)
      audioPump->voiceTap = [this](const float *m, int n, double t) { tapVoice(m, n, t); };
    else
      voiceFile = juce::File();
  }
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
    if (micInput)
      micInput->close();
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
  if (!fromCamera) {
    setLastScreenFrame(nullptr);
    frameRepeater = std::make_unique<FrameRepeater>(*this, kOutputFps);
    frameRepeater->startThread();
  }
  if (replaySeconds > 0.0) {
    if (!replayTimer)
      replayTimer = std::make_unique<ReplayTimer>(*this);
    replayTimer->startTimer((int)(kReplaySegmentSeconds * 1000.0));
  }
  updateCamera();        // camera as main source and/or overlay
  updateOverlayStream(); // window / screen overlay
  updateVideoSource();   // video file overlay
  // region モード時のみ録画中の枠インジケータを表示する
  if (modeStr == "region" && regionW > 0 && regionH > 0 && recordingBorder)
    recordingBorder->show(regionX, regionY, regionW, regionH);
  ipcServer->sendStatus(R"({"status":"recording"})");
  DBG("DawBSRecorder: recording started → " +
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
  const auto out = outputManager->uniqueFile(fileBase + " - REPLAY", "mp4");
  const double secs = replaySeconds;
  juce::Thread::launch([this, done, out, secs] {
    const double total = ClipTools::totalDuration(done);
    const bool ok = ClipTools::joinAndTrim(done, out, juce::jmax(0.0, total - secs), secs);
    juce::MessageManager::callAsync([this, ok, out] {
      if (ok && exportWav) { // same length as the clip, from the lossless ring
        writeReplayWav(out.withFileExtension("wav"), ClipTools::totalDuration({out}));
        convertAudioAsync(out.withFileExtension("wav"));
      }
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
  if (frameRepeater) {
    frameRepeater->stopThread(1000);
    frameRepeater.reset();
  }
  setLastScreenFrame(nullptr);

  // 音声ポンプ停止（最後のサンプルを書き終えるまで待つ）
  if (audioPump) {
    audioPump->stopThread(2000);
    audioPump.reset();
  }
  if (micInput)
    micInput->close(); // the mic is only open during a take

  // AudioReceiver を閉じる
  if (audioReceiver)
    audioReceiver->close();

  // Muxer をフラッシュして trailer を書き出す
  {
    juce::ScopedLock sl(muxerLock);
    if (ffmpegMuxer)
      ffmpegMuxer->close();
  }
  {
    const juce::ScopedLock wl(wavLock);
    wavWriter.reset(); // finishes the WAV header
  }
  {
    const juce::ScopedLock cl(cameraMuxLock);
    cameraFileWanted = false; // late camera frames must not reopen it
    if (cameraMuxOpen.exchange(false) && cameraMuxer) {
      cameraMuxer->close();
      if (cameraMuxer->getLastDurationSeconds() < 0.1)
        cameraFile.deleteFile();
    }
  }
  {
    const juce::ScopedLock fl(fullMuxLock);
    fullFileWanted = false;
    if (fullMuxOpen.exchange(false) && fullMuxer) {
      fullMuxer->close();
      if (fullMuxer->getLastDurationSeconds() < 0.1)
        fullFile.deleteFile();
    }
  }
  paused = false;
  recordingFromCamera = false;
  recordingPip = false;
  recordingOverlayKind = 0;
  recordingVideoFile = juce::File();
  updateCamera();
  updateOverlayStream();
  updateVideoSource();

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
    currentWavFile.deleteFile();
    fullFile.deleteFile();
    {
      const juce::ScopedLock vl(voiceLock);
      voiceWriter.reset();
    }
    voiceFile.deleteFile();
    juce::Logger::writeToLog("DawBSRecorder: empty take discarded");
    if (ipcServer)
      ipcServer->sendStatus(R"({"status":"error","reason":"no_video_frames"})");
    return;
  }
  juce::Logger::writeToLog("DawBSRecorder: take saved (" +
                           juce::String(tookSeconds, 1) + " s) " +
                           currentOutputFile.getFullPathName());

  if (perAppExport) {
    juce::StringArray collected; // written next to the per-app files
    finishCollectAll(collected);
    finishPerApp(tookSeconds);
    return;
  }
  juce::StringArray extra;
  const juce::File wav = currentWavFile.existsAsFile() ? currentWavFile : juce::File();
  // MKV + MP4: an upload-ready MP4 copy of the crash-safe MKV (stream copy, no re-encode).
  juce::File mp4Copy;
  if (containerSel == 2 && currentOutputFile.hasFileExtension("mkv")) {
    mp4Copy = outputManager->uniqueFile(currentOutputFile.getFileNameWithoutExtension(), "mp4");
    extra.add(mp4Copy.getFileName());
  }
  if (wav != juce::File())
    extra.add(audioOutName(wav).getFileName());
  if (cameraFile.existsAsFile())
    extra.add(cameraFile.getFileName());
  if (fullFile.existsAsFile())
    extra.add(fullFile.getFileName());
  finishCollectAll(extra);
  reportDone(currentOutputFile, extra);
  if (mp4Copy != juce::File()) {
    const auto mkv = currentOutputFile;
    juce::Thread::launch([mkv, mp4Copy] {
      const bool ok = ClipTools::joinAndTrim({mkv}, mp4Copy, 0.0, 0.0);
      juce::Logger::writeToLog("DawBSRecorder: MP4 copy " + juce::String(ok ? "saved " : "FAILED ") +
                               mp4Copy.getFullPathName());
    });
  }
  // Trim silence works on the take's own timeline: an intro / end card would
  // shift it (and the end card is silent), so it's skipped for branded takes.
  const bool branded = lastTakeHadCards;
  if ((branded || !makeTrimmed(currentOutputFile, ffmpegMuxer->getLastEnergyLog(), wav)) && wav != juce::File())
    convertAudioAsync(wav);
}

juce::File RecorderApp::audioOutName(const juce::File &wav) const {
  return audioFormatSel == 2 ? wav.withFileExtension("flac")
         : audioFormatSel == 3 ? wav.withFileExtension("mp3")
                               : wav;
}

juce::File RecorderApp::convertAudio(const juce::File &wav, int format) {
  return AudioExport::convert(wav, format);
}

void RecorderApp::convertAudioAsync(const juce::File &wav) {
  if (audioFormatSel <= 1 || !wav.existsAsFile())
    return;
  const int fmt = audioFormatSel;
  juce::Thread::launch([wav, fmt] { convertAudio(wav, fmt); });
}

void RecorderApp::reportDone(const juce::File &take, const juce::StringArray &extra) {
  if (!ipcServer)
    return;
  juce::DynamicObject::Ptr obj(new juce::DynamicObject());
  obj->setProperty("status", "done");
  obj->setProperty("path", take.getFullPathName());
  juce::Array<juce::var> names;
  for (const auto &e : extra)
    names.add(e);
  obj->setProperty("extra", names);
  ipcServer->sendStatus(juce::JSON::toString(juce::var(obj.get()), true));
}

// Trim silence: a second copy with the silent stretches cut out, keeping
// `trimLeadSeconds` before each spot where sound comes back (no re-encode).
bool RecorderApp::makeTrimmed(const juce::File &take, const std::vector<float> &energy,
                              const juce::File &wavSource) {
  if (trimLeadSeconds <= 0.0 || energy.empty())
    return false;
  const double total = energy.size() * 0.5;
  const auto wanted = ClipTools::soundSegments(energy, 0.5, trimLeadSeconds);
  double kept = 0.0;
  for (const auto &w : wanted)
    kept += w.end - w.start;
  if (wanted.empty() || total - kept < 3.0) {
    if (ipcServer)
      ipcServer->sendStatus(wanted.empty()
                                ? R"({"status":"trim_skipped","why":"all silence"})"
                                : R"({"status":"trim_skipped","why":"no silence to cut"})");
    return false;
  }
  const auto out = outputManager->uniqueFile(take.getFileNameWithoutExtension() + " - TRIMMED",
                                             take.getFileExtension().substring(1));
  const int audioFmt = audioFormatSel;
  juce::Thread::launch([this, take, out, wanted, wavSource, total, audioFmt] {
    std::vector<ClipTools::Segment> actual;
    const bool ok = ClipTools::keepSegments(take, out, wanted, &actual);
    double kept = 0.0;
    std::vector<std::pair<double, double>> parts;
    for (const auto &a : actual) {
      kept += a.end - a.start;
      parts.push_back({a.start, a.end});
    }
    if (ok && wavSource.existsAsFile())
      writeWavParts(wavSource, out.withFileExtension("wav"), parts);
    // done reading the WAVs: now turn them into FLAC / MP3 if chosen
    if (ok && wavSource.existsAsFile())
      convertAudio(out.withFileExtension("wav"), audioFmt);
    convertAudio(wavSource, audioFmt);
    const double cut = juce::jmax(0.0, total - kept);
    juce::MessageManager::callAsync([this, ok, out, cut] {
      if (!ipcServer)
        return;
      juce::DynamicObject::Ptr o(new juce::DynamicObject());
      o->setProperty("status", ok ? "trim_saved" : "error");
      if (ok) {
        o->setProperty("path", out.getFullPathName());
        o->setProperty("cutSeconds", cut);
      } else {
        o->setProperty("reason", "trim_failed");
      }
      ipcServer->sendStatus(juce::JSON::toString(juce::var(o.get()), true));
    });
  });
  return true;
}

bool RecorderApp::writeWavParts(const juce::File &source, const juce::File &dest,
                                const std::vector<std::pair<double, double>> &parts) {
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::AudioFormatReader> r(
      wav.createReaderFor(new juce::FileInputStream(source), true));
  if (!r || parts.empty())
    return false;
  dest.deleteFile();
  auto stream = std::make_unique<juce::FileOutputStream>(dest);
  if (!stream->openedOk())
    return false;
  std::unique_ptr<juce::AudioFormatWriter> w(
      wav.createWriterFor(stream.get(), r->sampleRate, r->numChannels, 24, {}, 0));
  if (!w)
    return false;
  stream.release();
  juce::AudioBuffer<float> buf((int)r->numChannels, 65536);
  for (const auto &p : parts) {
    auto from = (juce::int64)(p.first * r->sampleRate);
    const auto to = juce::jmin(r->lengthInSamples, (juce::int64)(p.second * r->sampleRate));
    while (from < to) {
      const int n = (int)juce::jmin<juce::int64>(buf.getNumSamples(), to - from);
      r->read(&buf, 0, n, from, true, true);
      w->writeFromAudioSampleBuffer(buf, 0, n);
      from += n;
    }
  }
  return true;
}

// One file per app: burn each app's text layer onto the clean master.
void RecorderApp::finishPerApp(double tookSeconds) {
  const auto master = masterFile;
  const auto variants = pendingVariants;
  const auto wav = currentWavFile;
  const auto energy = ffmpegMuxer->getLastEnergyLog();
  const auto base = fileBase;
  if (ipcServer)
    ipcServer->sendStatus(R"({"status":"processing","what":"Making the TikTok, Reels and Shorts versions..."})");
  const bool hevcOut = exportHevc;
  const double variantBps = dawcast::videoBitrate(hevcOut ? dawcast::kCodecHEVC : dawcast::kCodecH264,
                                                  exportSizeMode, currentWidth, currentHeight, currentFps);
  juce::Thread::launch([this, master, variants, wav, tookSeconds, energy, base, hevcOut, variantBps] {
    int lastPct = -1;
    const bool ok = Reburn::burnVariants(master, variants, hevcOut ? "hevc" : "", [&](float p) {
      const int pct = (int)(p * 100.0f);
      if (pct / 10 != lastPct / 10) {
        lastPct = pct;
        juce::MessageManager::callAsync([this, pct] {
          if (ipcServer)
            ipcServer->sendStatus("{\"status\":\"processing\",\"what\":\"Making the app versions... " +
                                  juce::String(pct) + "%\"}");
        });
      }
    }, variantBps);
    juce::MessageManager::callAsync([this, ok, master, variants, wav, tookSeconds, energy, base] {
      if (!ok) { // keep the clean master rather than lose the take
        const auto kept = outputManager->uniqueFile(base, "mp4");
        master.moveFileTo(kept);
        if (ipcServer)
          ipcServer->sendStatus(R"({"status":"error","reason":"per_app_failed"})");
        reportDone(kept, {});
        return;
      }
      master.deleteFile();
      juce::StringArray extra;
      for (size_t i = 1; i < variants.size(); ++i)
        if (variants[i].output.existsAsFile())
          extra.add(variants[i].output.getFileName());
      if (wav.existsAsFile())
        extra.add(audioOutName(wav).getFileName());
      if (cameraFile.existsAsFile())
        extra.add(cameraFile.getFileName());
      if (fullFile.existsAsFile())
        extra.add(fullFile.getFileName());
      reportDone(variants.front().output, extra);
      bool wavHandled = false; // a trim job converts the WAV itself once it's read
      for (size_t i = 0; i < variants.size(); ++i)
        if (variants[i].output.existsAsFile()) {
          const bool started = makeTrimmed(variants[i].output, energy,
                                           i == 0 && wav.existsAsFile() ? wav : juce::File());
          wavHandled |= started && i == 0;
        }
      if (!wavHandled && wav.existsAsFile())
        convertAudioAsync(wav);
    });
  });
}

// ─── Pause / resume ──────────────────────────────────────────────

void RecorderApp::pauseCapture() {
  if (paused || replaySeconds > 0.0 || fadingOut)
    return;
  paused = true;
  {
    juce::ScopedLock sl(muxerLock);
    ffmpegMuxer->pause(hostNowSeconds());
  }
  ipcServer->sendStatus(R"({"status":"paused"})");
}

void RecorderApp::resumeCapture() {
  if (!paused)
    return;
  paused = false;
  {
    juce::ScopedLock sl(muxerLock);
    ffmpegMuxer->resume(hostNowSeconds());
  }
  ipcServer->sendStatus(R"({"status":"resumed"})");
}

// ─── WAV export ──────────────────────────────────────────────────

void RecorderApp::writeCameraFile(const uint8_t *bgra, int stride, int w, int h, double ts) {
  if (!cameraFileWanted || bgra == nullptr || w < 2 || h < 2)
    return;
  bool inPause = false;
  const double paused = ffmpegMuxer->pausedBefore(ts, inPause); // has its own lock
  if (inPause)
    return;
  const juce::ScopedLock cl(cameraMuxLock);
  if (!cameraFileWanted || !recordingActive.load())
    return; // stopped meanwhile
  if (!cameraMuxOpen.load()) { // open at the camera's own size on its first frame
    if (!cameraMuxer)
      cameraMuxer = std::make_unique<FFmpegMuxer>();
    FFmpegMuxer::Settings cs;
    cs.outputFile = cameraFile;
    cs.width = w & ~1;
    cs.height = h & ~1;
    cs.fps = 30;
    cs.sampleRate = currentSampleRate;
    cs.numChannels = DawCastShm::kNumChannels;
    cs.framing = dawcast::Framing::Fit;
    if (!cameraMuxer->open(cs)) {
      juce::Logger::writeToLog("DawBSRecorder: camera file open failed");
      cameraFileWanted = false;
      return;
    }
    cameraMuxOpen = true;
    juce::Logger::writeToLog("DawBSRecorder: camera file " + cameraFile.getFullPathName());
  }
  cameraMuxer->writeVideoFrame(bgra, stride, w, h, ts - paused);
}

void RecorderApp::writeFullFile(const uint8_t *bgra, int stride, int w, int h, double ts) {
  if (!fullFileWanted || bgra == nullptr || w < 2 || h < 2)
    return;
  bool inPause = false;
  const double paused = ffmpegMuxer->pausedBefore(ts, inPause); // has its own lock
  if (inPause)
    return;
  const juce::ScopedLock fl(fullMuxLock);
  if (!fullFileWanted || !recordingActive.load())
    return;
  if (!fullMuxOpen.load()) { // open at the screen's shape on the first frame
    if (!fullMuxer)
      fullMuxer = std::make_unique<FFmpegMuxer>();
    const auto kept = fullSourceCrop.active() ? fullSourceCrop.apply(w, h) : dawcast::Rect{0, 0, w, h};
    const double scale = juce::jmin(1.0, fullLongSide / (double)juce::jmax(kept.w, kept.h));
    FFmpegMuxer::Settings fs;
    fs.outputFile = fullFile;
    fs.width = juce::jmax(2, (int)std::lround(kept.w * scale)) & ~1;
    fs.height = juce::jmax(2, (int)std::lround(kept.h * scale)) & ~1;
    fs.sourceCrop = fullSourceCrop;
    fs.fps = fullFps;
    fs.sampleRate = currentSampleRate;
    fs.numChannels = DawCastShm::kNumChannels;
    fs.framing = dawcast::Framing::Fit;
    fs.useHevc = exportHevc;
    fs.videoBitrate = dawcast::videoBitrate(exportHevc ? dawcast::kCodecHEVC : dawcast::kCodecH264, exportSizeMode,
                                            fs.width, fs.height, fs.fps);
    fs.audioBitrate = dawcast::audioBitrate(exportSizeMode);
    bool ok = fullMuxer->open(fs);
    if (!ok && fs.useHevc) {
      fs.useHevc = false;
      ok = fullMuxer->open(fs);
    }
    if (!ok) {
      juce::Logger::writeToLog("DawBSRecorder: full-screen file open failed");
      fullFileWanted = false;
      return;
    }
    fullMuxOpen = true;
    juce::Logger::writeToLog("DawBSRecorder: full-screen file " + fullFile.getFullPathName());
  }
  fullMuxer->writeVideoFrame(bgra, stride, w, h, ts - paused);
}

void RecorderApp::tapAudio(const juce::AudioBuffer<float> &b, double takeSeconds) {
  if (fullMuxOpen.load()) {
    const juce::ScopedLock fl(fullMuxLock);
    if (fullMuxer)
      fullMuxer->writeAudioSamples(b, takeSeconds);
  }
  if (cameraMuxOpen.load()) {
    const juce::ScopedLock cl(cameraMuxLock);
    if (cameraMuxer)
      cameraMuxer->writeAudioSamples(b, takeSeconds);
  }
  if (!exportWav)
    return;
  const juce::ScopedLock wl(wavLock);
  if (wavWriter)
    wavWriter->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
  if (replayAudio.getNumSamples() > 0) {
    const int len = replayAudio.getNumSamples();
    const int chans = juce::jmin(replayAudio.getNumChannels(), b.getNumChannels());
    for (int i = 0; i < b.getNumSamples(); ++i) {
      for (int ch = 0; ch < chans; ++ch)
        replayAudio.setSample(ch, replayAudioPos, b.getSample(ch, i));
      replayAudioPos = (replayAudioPos + 1) % len;
    }
    replayAudioFilled = juce::jmin<juce::int64>(len, replayAudioFilled + b.getNumSamples());
  }
}

bool RecorderApp::writeReplayWav(const juce::File &dest, double seconds) {
  juce::AudioBuffer<float> clip;
  {
    const juce::ScopedLock wl(wavLock);
    const int len = replayAudio.getNumSamples();
    if (len == 0 || replayAudioFilled == 0 || seconds <= 0.0)
      return false;
    const int n = (int)juce::jmin<juce::int64>(replayAudioFilled,
                                               (juce::int64)(seconds * currentSampleRate));
    clip.setSize(replayAudio.getNumChannels(), n);
    for (int i = 0; i < n; ++i)
      for (int ch = 0; ch < clip.getNumChannels(); ++ch)
        clip.setSample(ch, i, replayAudio.getSample(ch, (replayAudioPos - n + i + len) % len));
  }
  dest.deleteFile();
  juce::WavAudioFormat wav;
  auto stream = std::make_unique<juce::FileOutputStream>(dest);
  if (!stream->openedOk())
    return false;
  std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(
      stream.get(), currentSampleRate, (unsigned)clip.getNumChannels(), 24, {}, 0));
  if (!w)
    return false;
  stream.release();
  return w->writeFromAudioSampleBuffer(clip, 0, clip.getNumSamples());
}

bool RecorderApp::writeWavSection(const juce::File &source, const juce::File &dest,
                                  double start, double length) {
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::AudioFormatReader> r(
      wav.createReaderFor(new juce::FileInputStream(source), true));
  if (!r)
    return false;
  const auto from = (juce::int64)(start * r->sampleRate);
  const auto n = (int)juce::jmin<juce::int64>((juce::int64)(length * r->sampleRate),
                                              r->lengthInSamples - from);
  if (n <= 0)
    return false;
  juce::AudioBuffer<float> buf((int)r->numChannels, n);
  r->read(&buf, 0, n, from, true, true);
  dest.deleteFile();
  auto stream = std::make_unique<juce::FileOutputStream>(dest);
  if (!stream->openedOk())
    return false;
  std::unique_ptr<juce::AudioFormatWriter> w(
      wav.createWriterFor(stream.get(), r->sampleRate, r->numChannels, 24, {}, 0));
  if (!w)
    return false;
  stream.release();
  return w->writeFromAudioSampleBuffer(buf, 0, n);
}

// ─── Live preview ─────────────────────────────────────────────────

void RecorderApp::configureCameraBg(const juce::var &json) {
  if (cameraBg)
    cameraBg->configure(static_cast<int>(json["camBg"]),
                        json.hasProperty("camBgArgb") ? (juce::uint32)json["camBgArgb"].toString().getHexValue64()
                                                      : 0xffffffffu,
                        json["camBgImage"].toString());
}

void RecorderApp::tapVoice(const float *mono, int n, double hostSeconds) {
  bool inPause = false;
  ffmpegMuxer->pausedBefore(hostSeconds, inPause); // own lock
  if (inPause)
    return;
  const juce::ScopedLock vl(voiceLock);
  if (!voiceWriter)
    return;
  if (voiceStartHost < 0.0)
    voiceStartHost = hostSeconds;
  const float *chans[1] = {mono};
  voiceWriter->writeFromFloatArrays(chans, 1, n);
}

void RecorderApp::finishCollectAll(juce::StringArray &extra) {
  if (!collectAll)
    return;
  double voiceOffset = 0.0;
  {
    const juce::ScopedLock vl(voiceLock);
    voiceWriter.reset(); // finishes the WAV header
    if (voiceStartHost >= 0.0 && takeStartHost >= 0.0)
      voiceOffset = voiceStartHost - takeStartHost;
  }
  if (voiceFile.existsAsFile())
    extra.add(voiceFile.getFileName());
  if (mouseFile == juce::File())
    return;
  // Mouse path + what was collected, for REFRAME in DawBSRecorder.
  juce::String js;
  js << "{\n  \"version\": 1,\n";
  js << "  \"take\": " << juce::JSON::toString(currentOutputFile.getFileName()) << ",\n";
  js << "  \"fullScreen\": " << juce::JSON::toString(fullFile.existsAsFile() ? fullFile.getFileName() : juce::String()) << ",\n";
  js << "  \"camera\": " << juce::JSON::toString(cameraFile.existsAsFile() ? cameraFile.getFileName() : juce::String()) << ",\n";
  js << "  \"voice\": " << juce::JSON::toString(voiceFile.existsAsFile() ? voiceFile.getFileName() : juce::String()) << ",\n";
  js << "  \"voiceOffsetSeconds\": " << juce::String(voiceOffset, 4) << ",\n";
  js << "  \"mouse\": [";
  {
    const juce::ScopedLock ml(mouseLock);
    for (size_t i = 0; i < mousePath.size(); ++i) {
      const auto &p = mousePath[i];
      js << (i == 0 ? "\n    " : ",\n    ") << "[" << juce::String(p.t, 3) << ", " << juce::String(p.x, 4) << ", "
         << juce::String(p.y, 4) << ", " << (p.down ? 1 : 0) << "]";
    }
    mousePath.clear();
    mousePath.shrink_to_fit();
  }
  js << "\n  ]\n}\n";
  if (mouseFile.replaceWithText(js))
    extra.add(mouseFile.getFileName());
}

void RecorderApp::startPreview(const juce::var &json) {
  configureCameraBg(json);
  const juce::String mode = json["captureMode"].toString();
  const juce::String bundleId = json["applicationBundleId"].toString();
  const auto windowId =
      static_cast<uint32_t>(static_cast<juce::int64>(json["windowId"]));
  previewCameraId = json["cameraId"].toString().toStdString();
  {
    const juce::String ov = json["overlaySource"].toString();
    previewOverlayKind = ov == "camera" ? (mode == "camera" ? 0 : 1)
                         : (ov == "window" || ov == "display") ? 2
                         : ov == "video" ? 4
                                         : 0;
    previewVideoFile = ov == "video" ? juce::File(json["overlayFile"].toString()) : juce::File();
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
    updateVideoSource();
    juce::Logger::writeToLog("DawBSRecorder: camera preview");
    return;
  }
  previewFromCamera = false;

  const juce::String key = mode + "|" + bundleId + "|" + juce::String(windowId) + "|" +
                          json["displayId"].toString();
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
      appTarget.bundleID = bundleId.toStdString();
      appTarget.displayID = static_cast<uint32_t>(static_cast<juce::int64>(json["displayId"]));
      if (mode == "application") {
        captureMode = ScreenRecorder::CaptureMode::Application;
      } else if (mode == "window") {
        captureMode = ScreenRecorder::CaptureMode::Window;
        appTarget.windowID = windowId;
      }
      previewRecorder->startRecording(captureMode, DawCastPreview::kFps,
                                      DawCastPreview::kMaxWidth, /*height=*/0,
                                      appTarget, {});
      juce::Logger::writeToLog("DawBSRecorder: preview started (" + mode + ")");
    }
  }
  updateCamera();        // camera overlay thumbnail on/off
  updateOverlayStream(); // window / screen overlay thumbnail
  updateVideoSource();   // video file overlay thumbnail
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
  previewVideoFile = juce::File();
  updateCamera();
  updateOverlayStream();
  updateVideoSource();
}

void RecorderApp::updateVideoSource() {
  if (!videoSource)
    return;
  const bool rec = recordingActive.load() && recordingOverlayKind.load() == 4 &&
                   recordingVideoFile.existsAsFile();
  const bool prev = previewOverlayKind.load() == 4 && previewVideoFile.existsAsFile();
  if (!rec && !prev) {
    videoSource->stop();
    return;
  }
  const juce::File file = rec ? recordingVideoFile : previewVideoFile;
  videoSource->start(file, 960, [this](const uint8_t *bgra, int stride, int w, int h) {
    if (recordingActive.load() && recordingOverlayKind.load() == 4)
      ffmpegMuxer->updatePipFrame(bgra, stride, w, h);
    if (previewOverlayKind.load() == 4) {
      const double now = juce::Time::getMillisecondCounterHiRes();
      if (now - lastPipPreviewMs.load() >= 1000.0 / DawCastPreview::kFps) {
        lastPipPreviewMs = now;
        sendPreviewFrame(bgra, stride, w, h, true);
      }
    }
  });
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
  juce::Logger::writeToLog("DawBSRecorder: overlay stream " + key);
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
    juce::Array<juce::var> dispList;
    for (const auto &d : ScreenRecorder::listDisplays()) {
      juce::DynamicObject::Ptr o(new juce::DynamicObject());
      o->setProperty("id", (juce::int64)d.displayID);
      o->setProperty("name", juce::String::fromUTF8(d.name.c_str()));
      o->setProperty("w", d.width);
      o->setProperty("h", d.height);
      o->setProperty("main", d.isMain);
      dispList.add(juce::var(o.get()));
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
    reply->setProperty("displays", dispList);
    juce::var replyVar(reply.get());
    juce::MessageManager::callAsync([this, replyVar] {
      // Microphones (Core Audio inputs), listed on the message thread.
      juce::Array<juce::var> micList;
      for (const auto &m : MicInput::listInputs()) {
        juce::DynamicObject::Ptr o(new juce::DynamicObject());
        o->setProperty("name", m.name);
        juce::Array<juce::var> ins;
        for (const auto &c : m.channels)
          ins.add(c);
        o->setProperty("inputs", ins);
        micList.add(juce::var(o.get()));
      }
      if (auto *o = replyVar.getDynamicObject())
        o->setProperty("mics", micList);
      if (ipcServer)
        ipcServer->sendStatus(juce::JSON::toString(replyVar, true));
    });
  });
}

void RecorderApp::sendPreviewFrame(const uint8_t *bgra, int stride, int w,
                                   int h, bool pipBubble, bool withAlpha) {
  if (bgra == nullptr || w <= 0 || h <= 0 || !ipcServer ||
      !ipcServer->hasClient())
    return;

  // Nearest-neighbour downsample (camera frames arrive at full size).
  const int maxW = pipBubble ? DawCastPreview::kPipMaxWidth : DawCastPreview::kMaxWidth;
  const int step = juce::jmax(1, (w + maxW - 1) / maxW);
  const int dw = juce::jmax(1, w / step), dh = juce::jmax(1, h / step);

  juce::Image img(withAlpha ? juce::Image::ARGB : juce::Image::RGB, dw, dh, false, juce::SoftwareImageType());
  {
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < dh; ++y) {
      const uint8_t *row = bgra + static_cast<size_t>(y * step) * static_cast<size_t>(stride);
      for (int x = 0; x < dw; ++x) {
        const uint8_t *src = row + static_cast<size_t>(x * step) * 4;
        if (withAlpha) // premultiplied in, so the PNG keeps the cut-out shape
          bd.setPixelColour(x, y, juce::Colour(juce::PixelARGB(src[3], src[2], src[1], src[0])));
        else
          bd.setPixelColour(x, y, juce::Colour(src[2], src[1], src[0]));
      }
    }
  }

  // Camera with its background removed: PNG keeps the transparency (the plugin
  // reads either format).
  juce::MemoryOutputStream jpeg;
  if (withAlpha) {
    juce::PNGImageFormat png;
    if (!png.writeImageToStream(img, jpeg))
      return;
  } else {
    juce::JPEGImageFormat fmt;
    fmt.setQuality(0.6f);
    if (!fmt.writeImageToStream(img, jpeg))
      return;
  }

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
