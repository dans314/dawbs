#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "PreviewProtocol.h"
#include "HostInfo.h"
#include "SessionName.h"
#include "UserPrefs.h"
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
                   .getChildFile("DawBS")
                   .getFullPathName();
  // A fresh instance starts with your chosen saved mark (a saved project's
  // own mark replaces it in setStateInformation).
  dawcast::applyDefaultMark(quickEdits);

  // The DAW-undo hook (see pollEditHistory). Automatable so every host lists
  // it and puts its changes on the undo list; automation of it is ignored.
  editParam = new juce::AudioParameterInt(juce::ParameterID{"editStep", 1}, "Edit step (undo)", 0,
                                          kMaxEditStep, 0);
  addParameter(editParam);
  editParam->addListener(this);

  // Log to ~/Library/Logs/DawBS/plugin.log (shared by all instances).
  if (pluginInstanceCount.fetch_add(1) == 0 &&
      juce::Logger::getCurrentLogger() == nullptr) {
    const auto logFile =
        juce::File::getSpecialLocation(juce::File::userHomeDirectory)
            .getChildFile("Library/Logs/DawBS/plugin.log");
    logFile.getParentDirectory().createDirectory();
    pluginLogger().reset(new juce::FileLogger(
        logFile, "DawBS plugin loaded in " + getHostBundleID(), 512 * 1024));
    juce::Logger::setCurrentLogger(pluginLogger().get());
  }

  ipcClient.setStatusCallback([this, aliveFlag = alive](const juce::String &json) {
    if (!json.contains("\"session\"") && !json.contains("capture_bounds"))
      juce::Logger::writeToLog("DawBS: status from recorder: " + json);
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
    if (DawCastPreview::isPipPreview(msg.getData())) {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      pipPreviewFrame = img;
      return;
    }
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
    stopping.store(false);
    replayActive.store(false);
    if (recordingActive.exchange(false))
      setStatusMessage("Recorder stopped unexpectedly. The take may be incomplete.", true);
    recordingStartMs.store(0);
    relaunchScheduled.store(true);
  });

  startTimer(1000);
}

DawCastProcessor::~DawCastProcessor() {
  if (editParam != nullptr)
    editParam->removeListener(this);
  // ① alive フラグを落として遅延ラムダ（callAfterDelay 等）を無効化
  alive->store(false);

  // ② 1000ms 再起動タイマーをキャンセル
  stopTimer();
  cancelPendingUpdate();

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
  // Peak meter for the UI (max since the editor last read it), after the
  // recording gain, before the limiter: shows when the input is too hot.
  const int n = buffer.getNumSamples();
  const float gainDb = inputGainDb.load();
  const float gain = gainDb == 0.0f ? 1.0f : std::pow(10.0f, gainDb / 20.0f);
  for (int ch = 0; ch < juce::jmin(2, buffer.getNumChannels()); ++ch) {
    const float m = buffer.getMagnitude(ch, 0, n) * gain;
    if (m >= 0.999f)
      lastClipMs.store(juce::Time::getMillisecondCounter());
    auto &slot = peak[(size_t)ch];
    float prev = slot.load(std::memory_order_relaxed);
    while (m > prev && !slot.compare_exchange_weak(prev, m)) {
    }
  }

  // Mono copy for the editor's live visualizer preview.
  {
    int w = previewWrite.load(std::memory_order_relaxed);
    const int chans = juce::jmin(2, buffer.getNumChannels());
    for (int i = 0; i < n; ++i) {
      float v = 0.0f;
      for (int ch = 0; ch < chans; ++ch)
        v += buffer.getSample(ch, i);
      previewAudio[(size_t)w] = chans > 0 ? gain * v / (float)chans : 0.0f;
      w = (w + 1) % (int)previewAudio.size();
    }
    previewWrite.store(w, std::memory_order_release);
  }

  // DAW transport → recorder + footer BPM + file names + auto record.
  if (auto *ph = getPlayHead()) {
    if (const auto pos = ph->getPosition()) {
      const double bpm = pos->getBpm().orFallback(0.0);
      const double ppq = pos->getPpqPosition().orFallback(0.0);
      const bool playing = pos->getIsPlaying();
      const int bpb = pos->getTimeSignature() ? pos->getTimeSignature()->numerator : 4;
      hostBpm.store(bpm);
      hostBeat.store(ppq);
      hostBeatsPerBar.store(bpb);
      hostPlaying.store(playing);
      ringBuffer.setTransport(bpm, ppq, playing, bpb);
      if (playing != lastHostPlaying.exchange(playing))
        triggerAsyncUpdate();
    }
  }

  // 入力バッファをそのままスルーしつつ、録画中のみリングバッファに書き込む
  if (recordingActive.load())
    ringBuffer.write(buffer, buffer.getNumSamples(), gain, limiterOn.load());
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
  xml->setAttribute("quality", quality);
  xml->setAttribute("customW", customW);
  xml->setAttribute("customH", customH);
  xml->setAttribute("followMouse", followMouse ? 1 : 0);
  xml->setAttribute("windowId", juce::String(windowId));
  xml->setAttribute("windowLabel", windowLabel);
  xml->setAttribute("cameraId", cameraId);
  xml->setAttribute("cameraLabel", cameraLabel);
  xml->setAttribute("overlaySource", overlaySource);
  xml->setAttribute("overlayFile", overlayFile);
  xml->setAttribute("editorWidth", editorWidth);
  xml->setAttribute("inputGainDb", (double)inputGainDb.load());
  xml->setAttribute("limiter", limiterOn.load() ? 1 : 0);
  xml->setAttribute("displayId", juce::String(displayId));
  xml->setAttribute("displayLabel", displayLabel);
  xml->setAttribute("snapToGrid", snapToGrid ? 1 : 0);
  xml->setAttribute("quickEdits", juce::JSON::toString(quickEdits.toVar(), true));
  xml->setAttribute("pipCorner", pipCorner);
  xml->setAttribute("pipPosX", pipPosX);
  xml->setAttribute("pipPosY", pipPosY);
  xml->setAttribute("pipSize", pipSize);
  xml->setAttribute("pipCircle", pipCircle ? 1 : 0);
  xml->setAttribute("textStyle", juce::JSON::toString(textStyle.toVar(), true));
  xml->setAttribute("styleVersion", 2);
  xml->setAttribute("framingFill", framingFill ? 1 : 0);
  xml->setAttribute("overlayText", overlayText);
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
    if (xml->hasAttribute("formatPreset")) {
      const int fp = xml->getIntAttribute("formatPreset", formatPreset);
      if (fp == 2 && !xml->hasAttribute("quality"))
        quality = 2160; // old "16:9 4K" tile
      setFormatPreset(fp);
    } else if (xml->hasAttribute("resolution4K")) { // sessions saved by DawCast
      setFormatPreset(kLandscape);
      quality = xml->getIntAttribute("resolution4K") != 0 ? 2160 : 1080;
    }
    setQuality(xml->getIntAttribute("quality", quality));
    setCustomSize(xml->getIntAttribute("customW", customW), xml->getIntAttribute("customH", customH));
    followMouse = xml->getIntAttribute("followMouse", followMouse ? 1 : 0) != 0;
    windowId = xml->getStringAttribute("windowId", juce::String(windowId)).getLargeIntValue();
    windowLabel = xml->getStringAttribute("windowLabel", windowLabel);
    cameraId = xml->getStringAttribute("cameraId", cameraId);
    cameraLabel = xml->getStringAttribute("cameraLabel", cameraLabel);
    overlaySource = xml->getStringAttribute(
        "overlaySource", xml->getIntAttribute("pipEnabled", 0) != 0 ? "camera" : "off");
    if (overlaySource == "window" || overlaySource == "display")
      overlaySource = "off"; // window / screen overlays were removed
    setOverlayFile(xml->getStringAttribute("overlayFile"));
    editorWidth = xml->getIntAttribute("editorWidth", editorWidth);
    setInputGainDb((float)xml->getDoubleAttribute("inputGainDb", 0.0));
    limiterOn.store(xml->getIntAttribute("limiter", 1) != 0);
    displayId = xml->getStringAttribute("displayId", "0").getLargeIntValue();
    displayLabel = xml->getStringAttribute("displayLabel");
    snapToGrid = xml->getIntAttribute("snapToGrid", 0) != 0;
    if (xml->hasAttribute("quickEdits"))
      quickEdits = dawcast::QuickEdits::fromVar(juce::JSON::parse(xml->getStringAttribute("quickEdits")));
    quickEdits.replaySeconds = 0.0; // replay is never re-armed on load
    setPipCorner(xml->getIntAttribute("pipCorner", pipCorner));
    pipPosX = xml->getDoubleAttribute("pipPosX", -1.0);
    pipPosY = xml->getDoubleAttribute("pipPosY", -1.0);
    setPipSize(xml->getIntAttribute("pipSize", pipSize));
    pipCircle = xml->getIntAttribute("pipCircle", pipCircle ? 1 : 0) != 0;
    if (xml->hasAttribute("textStyle")) {
      textStyle = dawcast::TextStyle::fromVar(
          juce::JSON::parse(xml->getStringAttribute("textStyle")));
      if (xml->getIntAttribute("styleVersion", 1) < 2)
      {
        textStyle.box = false; // v0.5.7: text defaults to no box, shadow instead
        textStyle.shadow = juce::jmax(textStyle.shadow, 0.6f);
      }
    } else { // earlier builds: position / size / font settings
      const juce::String pos = xml->getStringAttribute("overlayPosition", "top");
      int w = 1080, h = 1920;
      getOutputSize(w, h);
      textStyle.posY = dawcast::TextStyle::presetY(
          pos == "center" ? 1 : pos == "bottom" ? 2 : 0, h > w * 3 / 2);
      const int lvl = xml->getIntAttribute("overlaySize", 2);
      textStyle.size = lvl == 1 ? 0.04f : lvl == 3 ? 0.075f : 0.055f;
      textStyle.font = xml->getStringAttribute("overlayFont", textStyle.font);
    }
    framingFill = xml->getIntAttribute("framingFill", framingFill ? 1 : 0) != 0;
    overlayText = xml->getStringAttribute("overlayText", overlayText);
    setCrop(xml->getDoubleAttribute("cropCentreX", cropCentreX),
            xml->getDoubleAttribute("cropCentreY", cropCentreY),
            xml->getDoubleAttribute("cropZoom", cropZoom));
  }
}

// ─── Undo history ──────────────────────────────────────────────────────────

juce::MemoryBlock DawCastProcessor::editSnapshot() const {
  juce::MemoryBlock m;
  const_cast<DawCastProcessor *>(this)->getStateInformation(m);
  if (auto xml = getXmlFromBinary(m.getData(), (int)m.getSize())) {
    xml->removeAttribute("editorWidth"); // window size isn't an edit
    juce::MemoryBlock out;
    copyXmlToBinary(*xml, out);
    return out;
  }
  return m;
}

void DawCastProcessor::parameterValueChanged(int, float newValue) {
  if (publishingStep.load())
    return; // our own announcement
  // Undo / redo come from the DAW's UI (message thread). Automation playback
  // arrives on the audio thread: ignore it, settings never jump mid-song.
  if (!juce::MessageManager::existsAndIsCurrentThread())
    return;
  requestedStep.store(juce::roundToInt(newValue * (float)kMaxEditStep));
}

void DawCastProcessor::publishStep(int step) {
  currentStep = step;
  if (editParam == nullptr)
    return;
  publishingStep.store(true);
  editParam->beginChangeGesture();
  editParam->setValueNotifyingHost(editParam->convertTo0to1((float)step));
  editParam->endChangeGesture();
  publishingStep.store(false);
}

void DawCastProcessor::restoreSnapshot(const juce::MemoryBlock &m) {
  const int width = editorWidth;
  const bool replayWasOn = quickEdits.replaySeconds > 0.0;
  const double replay = quickEdits.replaySeconds;
  setStateInformation(m.getData(), (int)m.getSize());
  editorWidth = width;
  if (replayWasOn || isReplayBuffering())
    quickEdits.replaySeconds = replay; // don't drop a running replay buffer
  lastSeenState = editSnapshot();
  editPending = false;
  ++restoreSerial;
}

void DawCastProcessor::pollEditHistory() {
  // 1) The DAW moved the step (its undo / redo).
  const int want = requestedStep.exchange(-1);
  if (want >= 0 && want != currentStep) {
    for (const auto &e : editHistory)
      if (e.step == want) {
        currentStep = want;
        restoreSnapshot(e.data);
        return;
      }
    // Unknown step (a reopened project): adopt it as the starting point.
    currentStep = want;
    editHistory.clear();
    editHistory.push_back({want, editSnapshot()});
    lastSeenState = editHistory.back().data;
    return;
  }

  // 2) Our own settings changed: wait until they settle (a drag, typing).
  auto now = editSnapshot();
  if (editHistory.empty()) {
    editHistory.push_back({currentStep, now});
    lastSeenState = now;
    return;
  }
  const auto ms = juce::Time::getMillisecondCounter();
  if (now != lastSeenState) {
    lastSeenState = now;
    editPending = true;
    editChangedMs = ms;
    return;
  }
  if (!editPending || ms - editChangedMs < 400)
    return;
  editPending = false;
  // Find the snapshot we're on; anything after it (redo branch) is dropped.
  auto it = std::find_if(editHistory.begin(), editHistory.end(),
                         [this](const EditSnap &e) { return e.step == currentStep; });
  if (it != editHistory.end()) {
    if (it->data == now)
      return; // changed and changed back
    editHistory.erase(it + 1, editHistory.end());
  }
  int next = currentStep + 1;
  if (next > kMaxEditStep) { // wrap: start a fresh history
    editHistory.clear();
    next = 1;
  }
  editHistory.push_back({next, now});
  if ((int)editHistory.size() > kMaxSnaps)
    editHistory.erase(editHistory.begin());
  publishStep(next);
}

bool DawCastProcessor::canUndo() const {
  return !editHistory.empty() && editHistory.front().step != currentStep;
}

bool DawCastProcessor::canRedo() const {
  return !editHistory.empty() && editHistory.back().step != currentStep;
}

void DawCastProcessor::undo() {
  pollEditHistory(); // commit a change that hasn't settled yet
  if (editPending) { // still mid-change: settle it now so undo goes back past it
    editChangedMs = 0;
    pollEditHistory();
  }
  for (size_t i = 1; i < editHistory.size(); ++i)
    if (editHistory[i].step == currentStep) {
      restoreSnapshot(editHistory[i - 1].data);
      publishStep(editHistory[i - 1].step);
      return;
    }
}

void DawCastProcessor::redo() {
  for (size_t i = 0; i + 1 < editHistory.size(); ++i)
    if (editHistory[i].step == currentStep) {
      restoreSnapshot(editHistory[i + 1].data);
      publishStep(editHistory[i + 1].step);
      return;
    }
}

// ─── 録画制御 ─────────────────────────────────────────────────────────────

void DawCastProcessor::startRecording(const IPCClient::StartParams &params) {
  if (recordingActive.load())
    return;

  // 未接続なら再接続を試みる
  if (!ipcClient.isConnected() && !ipcClient.connect(launcher.currentPort())) {
    juce::Logger::writeToLog("DawBS: cannot connect to recorder");
    setStatusMessage("Can't reach the recorder yet. Wait for Ready, then try again.", true);
    relaunchScheduled.store(true);
    return;
  }

  IPCClient::StartParams p = params;
  p.sampleRate = currentSampleRate;
  p.outputPath = outputPath;
  p.useProRes = useProRes;
  getOutputSize(p.outputWidth, p.outputHeight);
  p.windowId = windowId;
  p.followMouse = followMouse && framingFill;
  p.cameraId = cameraId;
  p.pipEnabled = getPipEnabled();
  p.extras = quickEdits.toVar();
  if (auto *ex = p.extras.getDynamicObject()) {
    ex->setProperty("overlaySource", getPipEnabled() ? overlaySource : juce::String("off"));
    ex->setProperty("overlayFile", overlayFile);
    double aspect = 0.75; // camera 4:3
    if (overlaySource == "image" && overlayImage.isValid())
      aspect = (double)overlayImage.getHeight() / juce::jmax(1, overlayImage.getWidth());
    else if (overlaySource == "video")
      aspect = 0.5625;
    ex->setProperty("pipAspect", juce::jlimit(0.3, 1.8, aspect));
    ex->setProperty("pipFit", overlaySource != "camera" && !pipCircle);
    ex->setProperty("fileBase", currentFileBase());
    ex->setProperty("fileBaseAuto", quickEdits.fileName.trim().isEmpty());
    ex->setProperty("sessionHint", getHostSessionName());
    ex->setProperty("bpm", hostBpm.load());
    ex->setProperty("displayId", displayId);
    ex->setProperty("pipPosX", pipPosX);
    ex->setProperty("pipPosY", pipPosY);
  }
  p.pipCorner = pipCorner;
  p.pipSize = pipSizeFraction(pipSize);
  p.pipCircle = pipCircle;
  p.textStyle = textStyle.toVar();
  p.framing = framingFill ? "fill" : "fit";
  p.overlayText = overlayText;
  p.cropCentreX = cropCentreX;
  p.cropCentreY = cropCentreY;
  p.cropZoom = cropZoom;
  setStatusMessage({}, false);
  paused.store(false);
  pausedTotalMs.store(0);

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

void DawCastProcessor::outputDimensions(int preset, int q, int &w,
                                        int &h) noexcept {
  // q = short side. Long side keeps the aspect, rounded to even pixels.
  auto even = [](double v) { return juce::jmax(2, juce::roundToInt(v / 2.0) * 2); };
  switch (preset) {
  case kVertical:
    w = q;
    h = even(q * 16.0 / 9.0);
    break;
  case kSquare:
    w = h = q;
    break;
  case kPortrait:
    w = q;
    h = even(q * 5.0 / 4.0);
    break;
  default: // 16:9
    w = even(q * 16.0 / 9.0);
    h = q;
    break;
  }
}

juce::String DawCastProcessor::getHostBundleID() noexcept {
  // The DAW app itself (not a plug-in helper process): see HostInfo.mm.
  return getDawBundleId();
}

juce::String DawCastProcessor::autoFileBase() const {
  juce::String session;
  {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    session = recorderSessionName;
  }
  if (session.isEmpty())
    session = getHostSessionName(); // DAWs that host plug-ins in-process
  return dawcast::defaultFileBase(session, hostBpm.load());
}

void DawCastProcessor::playSound(const char *name) {
  if (!ipcClient.isConnected())
    return;
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "sound");
  obj->setProperty("name", juce::String(name));
  ipcClient.sendCommand(juce::var(obj));
}

void DawCastProcessor::startWithCountdown() {
  if (countdownEndMs.load() > 0) { // pressed again during the count-in: cancel
    countdownEndMs.store(0);
    playSound("Pop");
    return;
  }
  if (recordingActive.load())
    return;
  const int secs = quickEdits.countdown;
  if (secs <= 0) {
    playSound("Tink");
    startRecordingFromSettings();
    return;
  }
  const juce::int64 end = juce::Time::currentTimeMillis() + secs * 1000;
  countdownEndMs.store(end);
  // One tick per second (audible with the window minimised), then record.
  for (int i = 0; i < secs; ++i)
    juce::Timer::callAfterDelay(i * 1000, [this, aliveFlag = alive, end] {
      if (aliveFlag->load() && countdownEndMs.load() == end)
        playSound("Tink");
    });
  juce::Timer::callAfterDelay(secs * 1000, [this, aliveFlag = alive, end] {
    if (!aliveFlag->load() || countdownEndMs.load() != end)
      return; // cancelled (or restarted)
    countdownEndMs.store(0);
    if (!recordingActive.load())
      startRecordingFromSettings();
  });
}

void DawCastProcessor::sendHotkeys() {
  if (!ipcClient.isConnected())
    return;
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "set_hotkeys");
  obj->setProperty("preset", quickEdits.hotkeys);
  ipcClient.sendCommand(juce::var(obj));
}

void DawCastProcessor::requestSessionInfo() {
  if (!ipcClient.isConnected())
    return;
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "session_info");
  obj->setProperty("bundleId", getHostBundleID());
  ipcClient.sendCommand(juce::var(obj));
}

juce::String DawCastProcessor::currentFileBase() const {
  const juce::String custom = quickEdits.fileName.trim();
  return custom.isNotEmpty() ? custom : autoFileBase();
}

void DawCastProcessor::setOverlayFile(const juce::String &path) {
  overlayFile = path;
  const juce::File f(path);
  overlayImage = {};
  if (f.existsAsFile() && f.hasFileExtension("png;jpg;jpeg;gif;heic;tif;tiff;bmp"))
    overlayImage = juce::ImageFileFormat::loadFrom(f);
}

void DawCastProcessor::pauseRecording() {
  if (!recordingActive.load() || replayActive.load() || stopping.load() || paused.load())
    return;
  paused.store(true);
  pausedAtMs.store(juce::Time::currentTimeMillis());
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "pause");
  ipcClient.sendCommand(juce::var(obj));
}

void DawCastProcessor::resumeRecording() {
  if (!paused.load())
    return;
  paused.store(false);
  pausedTotalMs.fetch_add(juce::Time::currentTimeMillis() - pausedAtMs.load());
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "resume");
  ipcClient.sendCommand(juce::var(obj));
}

juce::int64 DawCastProcessor::getElapsedMs() const noexcept {
  const juce::int64 start = recordingStartMs.load();
  if (start <= 0)
    return 0;
  const juce::int64 now = paused.load() ? pausedAtMs.load() : juce::Time::currentTimeMillis();
  return juce::jmax<juce::int64>(0, now - start - pausedTotalMs.load());
}

void DawCastProcessor::stopRecording() {
  if (!recordingActive.load() || stopping.load())
    return;
  if (paused.load())
    resumeRecording(); // the fade-out (if any) needs running time
  // Keep feeding audio until the recorder says it's done: a fade-out keeps
  // recording for a moment after the button press.
  stopping.store(true);
  ipcClient.sendStop();
  // Safety: if the recorder never answers, stop feeding after a while.
  juce::Timer::callAfterDelay(6000, [this, aliveFlag = alive] {
    if (aliveFlag->load() && stopping.load()) {
      stopping.store(false);
      recordingActive.store(false);
      replayActive.store(false);
      recordingStartMs.store(0);
      ringBuffer.clearRecordingStart();
    }
  });
}

void DawCastProcessor::startRecordingFromSettings() {
  if (recordingActive.load())
    return;
  if (captureMode == "window" && windowId == 0) {
    setStatusMessage("Pick a window first (Record > Source > Window).", true);
    return;
  }
  IPCClient::StartParams params;
  params.sampleRate = currentSampleRate;
  params.captureMode = captureMode == "region" ? juce::String("display") : captureMode;
  params.applicationBundleId = getHostBundleID(); // also picks the display
  startRecording(params);
  replayActive.store(quickEdits.replaySeconds > 0.0 && recordingActive.load());
}

void DawCastProcessor::setReplayArmed(bool armed) {
  if (armed) {
    if (!recordingActive.load() && quickEdits.replaySeconds > 0.0)
      startRecordingFromSettings();
  } else if (replayActive.load()) {
    stopRecording();
  }
}

void DawCastProcessor::saveReplay() {
  if (!replayActive.load())
    return;
  if (getElapsedMs() < 3000) { // nothing worth saving yet: don't make a tiny file
    setStatusMessage("Replay buffer is still filling. Tap again in a moment.", false);
    return;
  }
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "replay_save");
  ipcClient.sendCommand(juce::var(obj));
  const int have = (int)juce::jmin<juce::int64>((juce::int64)quickEdits.replaySeconds, getElapsedMs() / 1000);
  setStatusMessage("Saving the last " + juce::String(have) + " seconds...", false);
}

void DawCastProcessor::handleAsyncUpdate() {
  // Start / stop with the DAW transport.
  if (!quickEdits.followDaw || quickEdits.replaySeconds > 0.0)
    return;
  const bool playing = hostPlaying.load();
  if (playing && !recordingActive.load() && recorderReady.load()) {
    startRecordingFromSettings();
    autoStarted.store(recordingActive.load());
  } else if (!playing && recordingActive.load() && autoStarted.load()) {
    autoStarted.store(false);
    stopRecording();
  }
}

void DawCastProcessor::copyPreviewAudio(float *dest, int n) const noexcept {
  const int size = (int)previewAudio.size();
  n = juce::jmin(n, size);
  const int end = previewWrite.load(std::memory_order_acquire);
  for (int i = 0; i < n; ++i)
    dest[i] = previewAudio[(size_t)((end - n + i + size) % size)];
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
    juce::Logger::writeToLog("DawBS: (re)launching recorder");
    launcher.relaunch();
    return; // give it a second to start listening
  }
  if (ipcClient.connect(launcher.currentPort(), 250))
    juce::Logger::writeToLog("DawBS: connected to recorder on port " +
                             juce::String(launcher.currentPort()));
}

// ─── Status, preview, messages ───────────────────────────────────

void DawCastProcessor::handleStatus(const juce::String &json) {
  const juce::var v = juce::JSON::parse(json);
  const juce::String status = v["status"].toString();
  const juce::String reason = v["reason"].toString();

  if (status == "ready") {
    recorderReady.store(true);
    juce::MessageManager::callAsync([this, aliveFlag = alive] {
      if (aliveFlag->load())
        sendHotkeys();
    });
    const juce::SpinLock::ScopedLockType sl(uiLock);
    previewSentFor = {}; // (re)start preview on the new connection
  } else if (status == "recording") {
    recordingStartMs.store(juce::Time::currentTimeMillis());
  } else if (status == "replay_saved") {
    const juce::File clip(v["path"].toString());
    {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      lastTake = clip;
    }
    setStatusMessage("Saved replay " + clip.getFileName(), false);
  } else if (status == "replay_stopped") {
    recordingActive.store(false);
    replayActive.store(false);
    stopping.store(false);
    recordingStartMs.store(0);
    ringBuffer.clearRecordingStart();
  } else if (status == "session") {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    recorderSessionName = v["name"].toString();
  } else if (status == "hotkey") {
    // Global shortcut from the recorder (works with the window minimised).
    const juce::String action = v["action"].toString();
    juce::MessageManager::callAsync([this, aliveFlag = alive, action] {
      if (!aliveFlag->load())
        return;
      if (action == "record") {
        if (replayActive.load())
          saveReplay();
        else if (!recordingActive.load() && quickEdits.replaySeconds > 0.0 && recorderReady.load())
          setReplayArmed(true); // replay on: the shortcut starts the buffer
        else if (recordingActive.load())
          stopRecording();
        else if (recorderReady.load())
          startWithCountdown(); // same count-in as the button (or cancels it)
      } else if (action == "pause" && recordingActive.load()) {
        if (paused.load())
          resumeRecording();
        else
          pauseRecording();
      }
    });
  } else if (status == "capture_bounds") {
    juce::StringArray p;
    p.addTokens(v["rect"].toString(), ",", "");
    if (p.size() == 4) {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      captureBounds = {p[0].getDoubleValue(), p[1].getDoubleValue(), p[2].getDoubleValue(),
                       p[3].getDoubleValue()};
    }
  } else if (status == "paused" || status == "resumed") {
    // state already set by pause/resumeRecording
  } else if (status == "processing") {
    // Take finished; the per-app versions are being made.
    recordingActive.store(false);
    stopping.store(false);
    paused.store(false);
    ringBuffer.clearRecordingStart();
    recordingStartMs.store(0);
    setStatusMessage(v["what"].toString(), false);
  } else if (status == "trim_saved" || status == "trim_skipped") {
    bool err = false;
    const juce::String prev = getStatusMessage(err);
    const double cut = (double)v["cutSeconds"];
    const juce::String line =
        status == "trim_saved"
            ? "Trimmed: " + juce::File(v["path"].toString()).getFileName() + " (" +
                  juce::String::formatted("%d:%02d", (int)cut / 60, (int)cut % 60) +
                  " of silence cut)"
            : "Trim: nothing cut (" + v["why"].toString() + ")";
    setStatusMessage(prev + "\n" + line, false);
  } else if (status == "cancelled") {
    recordingActive.store(false);
    recordingStartMs.store(0);
  } else if (status == "error") {
    if (reason != "replay_save_failed") {
      recordingActive.store(false);
      replayActive.store(false);
      stopping.store(false);
      ringBuffer.clearRecordingStart();
    }
    recordingStartMs.store(0);
    setStatusMessage(describeError(reason), true);
  } else if (status == "sources") {
    {
      const juce::SpinLock::ScopedLockType sl(uiLock);
      sourceWindows.clear();
      sourceCameras.clear();
      if (auto *w = v["windows"].getArray())
        sourceWindows = *w;
      if (auto *c = v["cameras"].getArray())
        sourceCameras = *c;
      sourceDisplays.clear();
      if (auto *d = v["displays"].getArray())
        sourceDisplays = *d;
    }
    ++sourcesSerial;
  } else if (status == "preview_error") {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    previewMessage = describeError(reason);
  } else if (status == "done") {
    recordingActive.store(false);
    stopping.store(false);
    ringBuffer.clearRecordingStart();
    recordingStartMs.store(0);
    paused.store(false);
    const juce::File take(v["path"].toString());
    juce::String msg = "Saved " + take.getFileName();
    if (auto *extra = v["extra"].getArray())
      for (const auto &e : *extra)
        msg << "\n" << e.toString();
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
  const juce::String mode = captureMode == "region" ? "display" : captureMode;
  const bool pip = getPipEnabled();
  // Everything the preview depends on; resend only when it changes.
  // While recording, the preview can be frozen / switched off (Freeze / Off):
  // the recorder then stops its preview capture entirely, saving CPU + RAM.
  const bool pausedForTake = recordingActive.load() && quickEdits.recPreview != 0;
  const juce::String want =
      previewWanted.load() && !pausedForTake
          ? mode + "|" + juce::String(windowId) + "|" + juce::String(displayId) + "|" + cameraId + "|" +
                (pip ? overlaySource + overlayFile : juce::String())
          : juce::String();
  juce::String sent;
  {
    const juce::SpinLock::ScopedLockType sl(uiLock);
    sent = previewSentFor;
    previewSentFor = want;
    if (!pip)
      pipPreviewFrame = {};
  }
  if (want == sent)
    return;
  if (want.isEmpty()) {
    ipcClient.sendPreviewStop();
    return;
  }
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "preview_start");
  obj->setProperty("captureMode", mode);
  obj->setProperty("applicationBundleId", getHostBundleID());
  obj->setProperty("displayId", displayId);
  obj->setProperty("windowId", windowId);
  obj->setProperty("cameraId", cameraId);
  obj->setProperty("pipEnabled", pip);
  obj->setProperty("overlaySource", pip ? overlaySource : juce::String("off"));
  obj->setProperty("overlayFile", overlayFile);
  ipcClient.sendCommand(juce::var(obj));
}

juce::Array<juce::var> DawCastProcessor::getDisplays() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return sourceDisplays;
}

juce::Rectangle<double> DawCastProcessor::getCaptureBounds() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return captureBounds;
}

void DawCastProcessor::requestSources() {
  auto *obj = new juce::DynamicObject(); // NOSONAR - owned by juce::var
  obj->setProperty("cmd", "list_sources");
  ipcClient.sendCommand(juce::var(obj));
}

void DawCastProcessor::getSources(juce::Array<juce::var> &windows,
                                  juce::Array<juce::var> &cameras,
                                  int &serial) const {
  serial = sourcesSerial.load();
  const juce::SpinLock::ScopedLockType sl(uiLock);
  windows = sourceWindows;
  cameras = sourceCameras;
}

juce::Image DawCastProcessor::getPipPreviewFrame() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return pipPreviewFrame;
}

juce::String DawCastProcessor::describeError(const juce::String &reason) {
  if (reason == "screen_recording_permission_denied" ||
      reason == "no_video_frames" || reason.startsWith("capture_") ||
      reason == "screen_capture_unavailable")
    return "Screen Recording is off for DawBSRecorder. Turn it on in System "
           "Settings > Privacy & Security > Screen & System Audio Recording. "
           "DawBS restarts its recorder to pick up the change; press record "
           "again in a few seconds.";
  if (reason == "window_not_found")
    return "That window is gone (closed or moved off-screen). Pick the window again.";
  if (reason == "camera_permission_pending")
    return "macOS is asking to let DawBSRecorder use the camera. Click Allow "
           "(the prompt may be behind your DAW window).";
  if (reason == "camera_permission_denied")
    return "Camera access is off for DawBSRecorder. Turn it on in System "
           "Settings > Privacy & Security > Camera, then try again.";
  if (reason == "camera_not_found" || reason == "camera_open_failed")
    return "Couldn't open the camera. Check it's connected and not in use by another app.";
  if (reason == "trim_failed")
    return "Couldn't make the trimmed copy. The full take is saved.";
  if (reason == "per_app_failed")
    return "Couldn't make the per-app versions; the clean recording was kept instead.";
  if (reason == "muxer open failed")
    return "Couldn't create the video file. Check the output folder exists and is writable.";
  if (reason == "shared memory open failed")
    return "The recorder couldn't receive audio from the plugin. Remove and re-add DawBS.";
  return reason.isNotEmpty() ? "Recorder error: " + reason : "Recorder error";
}

juce::AudioProcessor *JUCE_CALLTYPE createPluginFilter() {
  return new DawCastProcessor(); // NOSONAR - required by JUCE plugin API
}
