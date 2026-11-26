#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "PreviewProtocol.h"
#include <CoreFoundation/CoreFoundation.h>

namespace {
std::atomic<int> pluginInstanceCount{0};
std::unique_ptr<juce::FileLogger> &pluginLogger() {
  static std::unique_ptr<juce::FileLogger> logger;
  return logger;
}
} // namespace

DawCastProcessor::DawCastProcessor()
    : AudioProcessor(
          BusesProperties()
              .withInput("Input", juce::AudioChannelSet::stereo(), true)
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {
  outputPath = juce::File::getSpecialLocation(juce::File::userMoviesDirectory)
                   .getChildFile("DawCast")
                   .getFullPathName();

  // Log to ~/Library/Logs/DawCast/plugin.log (shared by all instances).
  if (pluginInstanceCount.fetch_add(1) == 0 &&
      juce::Logger::getCurrentLogger() == nullptr) {
    const auto logFile =
        juce::File::getSpecialLocation(juce::File::userHomeDirectory)
            .getChildFile("Library/Logs/DawCast/plugin.log");
    logFile.getParentDirectory().createDirectory();
    pluginLogger().reset(new juce::FileLogger(
        logFile, "DawCast plugin loaded in " + getHostBundleID(), 512 * 1024));
    juce::Logger::setCurrentLogger(pluginLogger().get());
  }

  ipcClient.setStatusCallback([this, aliveFlag = alive](const juce::String &json) {
    juce::Logger::writeToLog("DawCastPlugin: status from recorder: " + json);
    if (aliveFlag->load())
      handleStatus(json);
  });

  ipcClient.setPreviewCallback([this, aliveFlag = alive](const juce::MemoryBlock &msg) {
    if (!aliveFlag->load())
      return;
    int32_t w = 0, h = 0;
    DawCastPreview::readHeader(static_cast<const uint8_t *>(msg.getData()), w, h);
    auto img = juce::ImageFileFormat::loadFrom(
        static_cast<const uint8_t *>(msg.getData()) + DawCastPreview::kHeaderSize,
        msg.getSize() - DawCastPreview::kHeaderSize);
    if (!img.isValid())
      return;
    {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      previewFrame = img;
      previewMessage = {};
    }
    ++previewSerial;
  });

  // Recorder gone (crash, TCC kill, quit): flag for relaunch by the timer.
  ipcClient.setDisconnectCallback([this, aliveFlag = alive] {
    if (!aliveFlag->load())
      return;
    recorderReady.store(false);
    if (recordingActive.exchange(false))
      setStatusMessage("Recorder stopped unexpectedly. The take may be incomplete.", true);
    recordingStartMs.store(0);
    relaunchScheduled.store(true);
  });

  startTimer(1000);
}

DawCastProcessor::~DawCastProcessor() {
  // ① alive フラグを落として遅延ラムダ（callAfterDelay 等）を無効化
  alive->store(false);

  // ② 1000ms 再起動タイマーをキャンセル
  stopTimer();

  if (recordingActive.load())
    ipcClient.sendStop();

  // ③ disconnect() によって connectionLost() → 切断コールバックが発火するが、
  //    コールバックを nullptr にしておくことで Recorder の再起動を防ぐ。
  ipcClient.setDisconnectCallback(nullptr);

  // Recorder プロセスに quit を通知してから切断する。
  // Recorder は onConnectionLost でも systemRequestedQuit() するため二重安全。
  // open --background で起動しているため ChildProcess::kill()
  // では終了できない。
  ipcClient.sendQuit();
  // sendQuit() の TCP 送信が flush されるよう disconnect() 前に少し待つ。
  juce::Thread::sleep(50);
  ipcClient.disconnect();
  launcher.quit(); // running フラグをリセット

  if (pluginInstanceCount.fetch_sub(1) == 1 && pluginLogger() != nullptr) {
    juce::Logger::setCurrentLogger(nullptr);
    pluginLogger().reset();
  }
}

void DawCastProcessor::prepareToPlay(double sampleRate,
                                     int /*samplesPerBlock*/) {
  currentSampleRate = sampleRate;

  // 共有メモリを初期化（失敗してもローカルバッファにフォールバック）
  ringBuffer.initSharedMemory();

  // 録画アプリを起動（未起動の場合のみ）
  if (!launcher.isRunning()) {
    recorderReady.store(false); // 起動中はグレイアウト
    launcher.launch();
    // open --background は即時に戻るが Recorder の listen
    // 開始まで時間がかかる。 800ms 待ってから接続を試みる。失敗しても REC
    // 押下時に再試行される。
    juce::Timer::callAfterDelay(
        800, [this, aliveFlag = alive, port = launcher.currentPort()] {
          if (aliveFlag->load() && !ipcClient.isConnected())
            ipcClient.connect(port);
        });
  } else if (!ipcClient.isConnected()) {
    ipcClient.connect(launcher.currentPort());
  }
}

void DawCastProcessor::releaseResources() {
  // No resources to release: ring buffer and IPC are managed by the processor lifetime.
}

void DawCastProcessor::processBlock(juce::AudioBuffer<float> &buffer,
                                    juce::MidiBuffer & /*midiMessages*/) {
  // Peak meter for the UI (max since the editor last read it).
  const int n = buffer.getNumSamples();
  for (int ch = 0; ch < juce::jmin(2, buffer.getNumChannels()); ++ch) {
    const float m = buffer.getMagnitude(ch, 0, n);
    auto &slot = peak[(size_t)ch];
    float prev = slot.load(std::memory_order_relaxed);
    while (m > prev && !slot.compare_exchange_weak(prev, m)) {
    }
  }

  // 入力バッファをそのままスルーしつつ、録画中のみリングバッファに書き込む
  if (recordingActive.load())
    ringBuffer.write(buffer, buffer.getNumSamples());
}

juce::AudioProcessorEditor *DawCastProcessor::createEditor() {
  return new DawCastEditor(*this); // NOSONAR - required by JUCE plugin API
}

void DawCastProcessor::getStateInformation(juce::MemoryBlock &destData) {
  auto xml = std::make_unique<juce::XmlElement>("DawCastState");
  xml->setAttribute("outputPath", outputPath);
  xml->setAttribute("captureMode", captureMode);
  xml->setAttribute("useProRes", useProRes ? 1 : 0);
  xml->setAttribute("formatPreset", formatPreset);
  xml->setAttribute("framingFill", framingFill ? 1 : 0);
  xml->setAttribute("overlayText", overlayText);
  xml->setAttribute("overlayPosition", overlayPosition);
  xml->setAttribute("overlaySize", overlaySize);
  xml->setAttribute("exportResolve", exportResolve ? 1 : 0);
  xml->setAttribute("exportPremiere", exportPremiere ? 1 : 0);
  xml->setAttribute("cropCentreX", cropCentreX);
  xml->setAttribute("cropCentreY", cropCentreY);
  xml->setAttribute("cropZoom", cropZoom);
  copyXmlToBinary(*xml, destData);
}

void DawCastProcessor::setStateInformation(const void *data, // NOSONAR - required by JUCE AudioProcessor API
                                           int sizeInBytes) {
  if (auto xml = getXmlFromBinary(data, sizeInBytes)) {
    outputPath = xml->getStringAttribute("outputPath", outputPath);
    captureMode = xml->getStringAttribute("captureMode", captureMode);
    useProRes = xml->getIntAttribute("useProRes", useProRes ? 1 : 0) != 0;
    if (xml->hasAttribute("formatPreset"))
      setFormatPreset(xml->getIntAttribute("formatPreset", formatPreset));
    else if (xml->hasAttribute("resolution4K")) // sessions saved by DawCast
      setFormatPreset(xml->getIntAttribute("resolution4K") != 0 ? kLandscape4K
                                                                : kLandscapeHD);
    framingFill = xml->getIntAttribute("framingFill", framingFill ? 1 : 0) != 0;
    overlayText = xml->getStringAttribute("overlayText", overlayText);
    overlayPosition =
        xml->getStringAttribute("overlayPosition", overlayPosition);
    setOverlaySize(xml->getIntAttribute("overlaySize", overlaySize));
    if (xml->hasAttribute("projectExport")) { // earlier build's single setting
      const int pe = xml->getIntAttribute("projectExport");
      exportResolve = (pe == 1 || pe == 3);
      exportPremiere = (pe == 2 || pe == 3);
    }
    exportResolve = xml->getIntAttribute("exportResolve", exportResolve ? 1 : 0) != 0;
    exportPremiere = xml->getIntAttribute("exportPremiere", exportPremiere ? 1 : 0) != 0;
    setCrop(xml->getDoubleAttribute("cropCentreX", cropCentreX),
            xml->getDoubleAttribute("cropCentreY", cropCentreY),
            xml->getDoubleAttribute("cropZoom", cropZoom));
  }
}

// ─── 録画制御 ─────────────────────────────────────────────────────────────

void DawCastProcessor::startRecording(const IPCClient::StartParams &params) {
  if (recordingActive.load())
    return;

  // 未接続なら再接続を試みる
  if (!ipcClient.isConnected() && !ipcClient.connect(launcher.currentPort())) {
    juce::Logger::writeToLog("DawCastPlugin: cannot connect to recorder");
    setStatusMessage("Can't reach the recorder yet. Wait for Ready, then try again.", true);
    relaunchScheduled.store(true);
    return;
  }

  IPCClient::StartParams p = params;
  p.sampleRate = currentSampleRate;
  p.outputPath = outputPath;
  p.useProRes = useProRes;
  presetDimensions(formatPreset, p.outputWidth, p.outputHeight);
  p.framing = framingFill ? "fill" : "fit";
  p.overlayText = overlayText;
  p.overlayPosition = overlayPosition;
  p.overlaySize = overlaySize;
  p.projectExport = exportResolve && exportPremiere ? "both"
                    : exportResolve                 ? "resolve"
                    : exportPremiere                ? "premiere"
                                                    : "none";
  p.cropCentreX = cropCentreX;
  p.cropCentreY = cropCentreY;
  p.cropZoom = cropZoom;
  setStatusMessage({}, false);

  ipcClient.sendStart(p);
  // タイマーは Recorder からの "recording" 応答で開始する。
  // Region モードはオーバーレイ選択完了後、それ以外は beginCapture() 完了後。
  recordingActive.store(true);

  // 録画開始時刻を共有メモリに書き込む（mach_absolute_time）。
  // Recorder 側が映像タイムスタンプ（SCK / CMSampleBuffer = 同一クロック）と
  // 同じ原点で音声 PTS を計算するために使う。長時間録画でも A/V
  // ズレが生じない。
  ringBuffer.setRecordingStart();
}

void DawCastProcessor::presetDimensions(int presetId, int &w,
                                        int &h) noexcept {
  switch (presetId) {
  case kLandscape4K:
    w = 3840;
    h = 2160;
    break;
  case kVertical:
    w = 1080;
    h = 1920;
    break;
  case kSquare:
    w = 1080;
    h = 1080;
    break;
  case kPortrait:
    w = 1080;
    h = 1350;
    break;
  default:
    w = 1920;
    h = 1080;
    break;
  }
}

juce::String DawCastProcessor::getHostBundleID() noexcept {
  // プラグインをホストしているアプリ（DAW）の Bundle ID を CFBundle
  // から取得する。
  if (CFBundleRef main = CFBundleGetMainBundle()) {
    if (CFStringRef bid = CFBundleGetIdentifier(main)) {
      std::string buf(256, '\0');
      if (CFStringGetCString(bid, buf.data(), static_cast<CFIndex>(buf.size()),
                             kCFStringEncodingUTF8))
        return juce::String::fromUTF8(buf.c_str());
    }
  }
  return {};
}

void DawCastProcessor::stopRecording() {
  if (!recordingActive.load())
    return;

  ipcClient.sendStop();
  recordingActive.store(false);
  recordingStartMs.store(0);
  ringBuffer.clearRecordingStart();
}

void DawCastProcessor::timerCallback() {
  if (!launcher.isRunning())
    return; // prepareToPlay() hasn't launched it yet

  if (ipcClient.isConnected()) {
    failedConnects = 0;
    syncPreview();
    return;
  }

  // Not connected: retry a few times, then start a fresh recorder.
  if (relaunchScheduled.exchange(false) || ++failedConnects > 8) {
    failedConnects = 0;
    recorderReady.store(false);
    {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      previewSentFor = {};
    }
    juce::Logger::writeToLog("DawCastPlugin: (re)launching recorder");
    launcher.relaunch();
    return; // give it a second to start listening
  }
  if (ipcClient.connect(launcher.currentPort(), 250))
    juce::Logger::writeToLog("DawCastPlugin: connected to recorder on port " +
                             juce::String(launcher.currentPort()));
}

// ─── Status, preview, messages ───────────────────────────────────

void DawCastProcessor::handleStatus(const juce::String &json) {
  const juce::var v = juce::JSON::parse(json);
  const juce::String status = v["status"].toString();
  const juce::String reason = v["reason"].toString();

  if (status == "ready") {
    recorderReady.store(true);
    const juce::SpinLock::ScopedLockType sl(uiLock);
    previewSentFor = {}; // (re)start preview on the new connection
  } else if (status == "recording") {
    recordingStartMs.store(juce::Time::currentTimeMillis());
  } else if (status == "cancelled") {
    recordingActive.store(false);
    recordingStartMs.store(0);
  } else if (status == "error") {
    recordingActive.store(false);
    recordingStartMs.store(0);
    setStatusMessage(describeError(reason), true);
  } else if (status == "preview_error") {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    previewMessage = describeError(reason);
  } else if (status == "done") {
    recordingActive.store(false);
    recordingStartMs.store(0);
    const juce::File take(v["path"].toString());
    juce::String msg = "Saved " + take.getFileName();
    if (auto *projects = v["projects"].getArray(); projects && !projects->isEmpty())
      msg << " + " << projects->size() << (projects->size() == 1 ? " project file" : " project files");
    {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      lastTake = take;
    }
    setStatusMessage(msg, false);
  }
}

void DawCastProcessor::setStatusMessage(const juce::String &msg, bool isError) {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  statusMessage = msg;
  statusIsError = isError;
}

juce::String DawCastProcessor::getStatusMessage(bool &isError) const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  isError = statusIsError;
  return statusMessage;
}

juce::File DawCastProcessor::getLastTake() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return lastTake;
}

juce::Image DawCastProcessor::getPreviewFrame(int &serial) const {
  serial = previewSerial.load();
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return previewFrame;
}

juce::String DawCastProcessor::getPreviewMessage() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return previewMessage;
}

void DawCastProcessor::setPreviewWanted(bool wanted) {
  previewWanted.store(wanted);
  syncPreview();
}

void DawCastProcessor::syncPreview() {
  if (!ipcClient.isConnected())
    return;
  // Preview follows the capture mode (Region uses the full display).
  const juce::String mode = captureMode == "application" ? "application" : "display";
  const juce::String want = previewWanted.load() ? mode : juce::String();
  juce::String sent;
  {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    sent = previewSentFor;
    previewSentFor = want;
  }
  if (want == sent)
    return;
  if (want.isEmpty())
    ipcClient.sendPreviewStop();
  else
    ipcClient.sendPreviewStart(mode, mode == "application" ? getHostBundleID()
                                                           : juce::String());
}

juce::String DawCastProcessor::describeError(const juce::String &reason) {
  if (reason == "screen_recording_permission_denied" ||
      reason == "no_video_frames" || reason.startsWith("capture_") ||
      reason == "screen_capture_unavailable")
    return "Screen Recording is off for DawCastRecorder. Turn it on in System "
           "Settings > Privacy & Security > Screen & System Audio Recording, "
           "then remove and re-add DawCast.";
  if (reason == "muxer open failed")
    return "Couldn't create the video file. Check the output folder exists and is writable.";
  if (reason == "shared memory open failed")
    return "The recorder couldn't receive audio from the plugin. Remove and re-add DawCast.";
  return reason.isNotEmpty() ? "Recorder error: " + reason : "Recorder error";
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new DawCastProcessor(); // NOSONAR - required by JUCE plugin API
}
