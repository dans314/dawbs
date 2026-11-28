#include "Version.h"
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
              .withOutput("Output", juce::AudioChannelSet::stereo(), true)
              // Voice from a DAW track (MIC > From a DAW track): route your vocal
              // track into this sidechain. Only the recording hears it.
              .withInput("Voice (sidechain)", juce::AudioChannelSet::stereo(), false)) {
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

bool DawCastProcessor::isBusesLayoutSupported(const BusesLayout &layouts) const {
  const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
  if (in != out || (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()))
    return false;
  if (layouts.inputBuses.size() > 1) { // the voice sidechain: off, mono or stereo
    const auto sc = layouts.inputBuses[1];
    return sc.isDisabled() || sc == juce::AudioChannelSet::mono() || sc == juce::AudioChannelSet::stereo();
  }
  return true;
}

void DawCastProcessor::prepareToPlay(double sampleRate,
                                     int samplesPerBlock) {
  currentSampleRate = sampleRate;
  // Voice from a DAW track: mixed + ducked into the recording only.
  recordMix.setSize(2, juce::jmax(64, samplesPerBlock), false, false, true);
  voiceMono.assign((size_t)juce::jmax(64, samplesPerBlock), 0.0f);
  voiceDucker.prepare(sampleRate);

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
  if (gainDb != cachedGainDb) { // pow() only when the gain moves
    cachedGainDb = gainDb;
    cachedGain = gainDb == 0.0f ? 1.0f : std::pow(10.0f, gainDb / 20.0f);
  }
  const float gain = cachedGain;
  for (int ch = 0; ch < juce::jmin(2, buffer.getNumChannels()); ++ch) {
    const float m = buffer.getMagnitude(ch, 0, n) * gain;
    if (m >= 0.999f)
      lastClipMs.store(juce::Time::getMillisecondCounter());
    auto &slot = peak[(size_t)ch];
    float prev = slot.load(std::memory_order_relaxed);
    while (m > prev && !slot.compare_exchange_weak(prev, m)) {
    }
  }

  // Mid / side copy for the editor's live visualizer preview (only while
  // the window is open).
  if (editorsOpen.load(std::memory_order_relaxed) > 0 && buffer.getNumChannels() > 0) {
    int w = previewWrite.load(std::memory_order_relaxed);
    const int size = (int)previewAudio.size();
    const float *l = buffer.getReadPointer(0);
    const float *r = buffer.getNumChannels() > 1 ? buffer.getReadPointer(1) : l;
    const float half = 0.5f * gain;
    for (int i = 0; i < n; ++i) {
      previewAudio[(size_t)w] = half * (l[i] + r[i]);
      previewSide[(size_t)w] = half * (l[i] - r[i]);
      if (++w == size)
        w = 0;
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

  // Voice from a DAW track (sidechain): level for the UI, and a note that it's connected.
  auto *scBus = getBusCount(true) > 1 ? getBus(true, 1) : nullptr;
  const bool scOn = scBus != nullptr && scBus->isEnabled() && scBus->getNumberOfChannels() > 0;
  sidechainConnected.store(scOn);
  juce::AudioBuffer<float> voice;
  if (scOn) {
    voice = getBusBuffer(buffer, true, 1);
    float m = 0.0f;
    for (int ch = 0; ch < voice.getNumChannels(); ++ch)
      m = juce::jmax(m, voice.getMagnitude(ch, 0, n));
    if (m > 0.001f) // above -60 dBFS: something is coming in
      lastVoiceMs.store(juce::Time::getMillisecondCounter());
  }

  // 入力バッファをそのままスルーしつつ、録画中のみリングバッファに書き込む
  // (the DAW's own output is never changed)
  if (recordingActive.load()) {
    auto main = getBusBuffer(buffer, true, 0);
    if (micSourceRt.load() == 2 && scOn && n <= recordMix.getNumSamples() &&
        n <= (int)voiceMono.size() && main.getNumChannels() > 0) {
      // Mix the voice over the master, ducking the master while you talk.
      for (int ch = 0; ch < 2; ++ch)
        recordMix.copyFrom(ch, 0, main, juce::jmin(ch, main.getNumChannels() - 1), 0, n);
      recordMix.applyGain(0, n, gain);
      const int vch = voice.getNumChannels();
      for (int i = 0; i < n; ++i) {
        float v = 0.0f;
        for (int ch = 0; ch < vch; ++ch)
          v += voice.getSample(ch, i);
        voiceMono[(size_t)i] = v / (float)vch;
      }
      voiceDucker.setParams(duckDbRt.load(), micGainRt.load());
      voiceDucker.process(recordMix.getArrayOfWritePointers(), 2, voiceMono.data(), n);
      ringBuffer.write(recordMix, n, 1.0f, limiterOn.load());
    } else {
      ringBuffer.write(main, n, gain, limiterOn.load());
    }
  } else {
    voiceDucker.reset();
  }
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
  xml->setAttribute("skin", skin);
  xml->setAttribute("skinDark", skinDark ? 1 : 0);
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
    skin = xml->getIntAttribute("skin", skin);
    skinDark = xml->getIntAttribute("skinDark", skinDark ? 1 : 0) != 0;
    setInputGainDb((float)xml->getDoubleAttribute("inputGainDb", 0.0));
    limiterOn.store(xml->getIntAttribute("limiter", 1) != 0);
    displayId = xml->getStringAttribute("displayId", "0").getLargeIntValue();
    displayLabel = xml->getStringAttribute("displayLabel");
    snapToGrid = xml->getIntAttribute("snapToGrid", 0) != 0;
    if (xml->hasAttribute("quickEdits"))
      quickEdits = dawcast::QuickEdits::fromVar(juce::JSON::parse(xml->getStringAttribute("quickEdits")));
    micSourceRt.store(quickEdits.micSource);
    duckDbRt.store(dawcast::duckDbFor(quickEdits.micDuck));
    micGainRt.store(quickEdits.micGainDb);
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
    xml->removeAttribute("editorWidth"); // window size and skin aren't edits
    xml->removeAttribute("skin");
    xml->removeAttribute("skinDark");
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
  setStateInformation(m.getData(), (int)m.getSize());
  editorWidth = width;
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
    if (quickEdits.micSource != 1) // off, or the voice comes in through the sidechain
      ex->setProperty("micDevice", juce::String());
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
    // EXTRA: what the recorder needs that isn't in QuickEdits itself
    ex->setProperty("camBgArgb", juce::String::toHexString((juce::int64)quickEdits.camBgArgb()));
    if (quickEdits.brandKit.isNotEmpty()) {
      const auto kit = dawcast::brandKitNamed(quickEdits.brandKit);
      if (!kit.isEmpty())
        ex->setProperty("brandKitData", kit.toVar());
    }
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
  if (!recordingActive.load() || stopping.load() || paused.load())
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
  if (quickEdits.micSource == 2 && !sidechainConnected.load())
    setStatusMessage("MIC is set to a DAW track, but nothing is routed into DawBS's sidechain yet, so "
                     "this take has no voice. In Bitwig: DawBS's device header > sidechain > pick your vocal track.",
                     true);
  IPCClient::StartParams params;
  params.sampleRate = currentSampleRate;
  params.captureMode = captureMode == "region" ? juce::String("display") : captureMode;
  params.applicationBundleId = getHostBundleID(); // also picks the display
  startRecording(params);
}

void DawCastProcessor::handleAsyncUpdate() {
  // Start / stop with the DAW transport.
  if (!quickEdits.followDaw)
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

void DawCastProcessor::copyPreviewAudio(float *dest, int n, float *side) const noexcept {
  const int size = (int)previewAudio.size();
  n = juce::jmin(n, size);
  const int end = previewWrite.load(std::memory_order_acquire);
  for (int i = 0; i < n; ++i) {
    dest[i] = previewAudio[(size_t)((end - n + i + size) % size)];
    if (side != nullptr)
      side[i] = previewSide[(size_t)((end - n + i + size) % size)];
  }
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
    // After an update the DAW can keep the old plug-in loaded while the new
    // recorder starts (or the reverse): say so instead of recording wrongly.
    if (const juce::String rv = v["version"].toString(); rv != DAWBS_VERSION) {
      juce::Logger::writeToLog("DawBS: version mismatch: plug-in " DAWBS_VERSION ", recorder " +
                               (rv.isEmpty() ? juce::String("(older)") : rv));
      setStatusMessage("DawBS was updated: quit and reopen your DAW so the new version runs.", true);
    }
    juce::MessageManager::callAsync([this, aliveFlag = alive] {
      if (aliveFlag->load())
        sendHotkeys();
    });
    const juce::SpinLock::ScopedLockType sl(uiLock);
    previewSentFor = {}; // (re)start preview on the new connection
  } else if (status == "recording") {
    recordingStartMs.store(juce::Time::currentTimeMillis());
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
        if (recordingActive.load())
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
    recordingActive.store(false);
    stopping.store(false);
    ringBuffer.clearRecordingStart();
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
      sourceMics.clear();
      if (auto *m = v["mics"].getArray())
        sourceMics = *m; // {name, inputs[]} (or plain names from an older recorder)
    }
    ++sourcesSerial;
  } else if (status == "warning") {
    if (reason == "mic open failed")
      setStatusMessage("Couldn't open the mic, so this take has no voice. Check System Settings > "
                       "Privacy & Security > Microphone for DawBSRecorder, or pick another mic.", true);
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
                (pip ? overlaySource + overlayFile : juce::String()) + "|bg" + juce::String(quickEdits.camBg) +
                quickEdits.camBgImage + juce::String::toHexString((juce::int64)quickEdits.camBgArgb())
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
  obj->setProperty("camBg", quickEdits.camBg);
  obj->setProperty("camBgImage", quickEdits.camBgImage);
  obj->setProperty("camBgArgb", juce::String::toHexString((juce::int64)quickEdits.camBgArgb()));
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

juce::Array<juce::var> DawCastProcessor::getMics() const {
  const juce::SpinLock::ScopedLockType sl(uiLock);
  return sourceMics;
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
