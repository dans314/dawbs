#include "PluginEditor.h"

using namespace dawcast::ui;

namespace {
struct FormatInfo {
  int presetId, aspectW, aspectH;
  const char *title, *subtitle;
};
constexpr FormatInfo kFormats[] = {
    {DawCastProcessor::kVertical, 9, 16, "9:16", "Reels"},
    {DawCastProcessor::kPortrait, 4, 5, "4:5", "Feed"},
    {DawCastProcessor::kSquare, 1, 1, "1:1", "Square"},
    {DawCastProcessor::kLandscape, 16, 9, "16:9", "YouTube"},
};
constexpr int kQualities[] = {720, 1080, 1440, 2160};

constexpr int kWidth = 960;
constexpr int kHeight = 612;
constexpr int kFooterH = 34;
constexpr int kLeftW = 432;
constexpr int kBandW = 138;
constexpr int kPad = 16;
constexpr int kLabelW = 92;
const char *kVersion = "v0.3";

int captureIndexFor(const juce::String &mode) {
  return mode == "application" ? 1 : mode == "window" ? 2 : mode == "camera" ? 3 : 0;
}
const char *captureModeFor(int index) {
  return index == 1 ? "application" : index == 2 ? "window" : index == 3 ? "camera" : "display";
}
juce::String bitrateText(int w, int h) {
  const double mbps = juce::jlimit(4.0, 80.0, (double)w * h * 60 * 0.10 / 1.0e6);
  return juce::String(juce::roundToInt(mbps)) + " MBPS";
}
} // namespace

DawCastEditor::DawCastEditor(DawCastProcessor &p)
    : AudioProcessorEditor(&p), processorRef(p) {
  setLookAndFeel(&lookAndFeel);

  // ─── Left: live preview + output ───────────────────────────
  livePreview.setCrop({processorRef.getCropCentreX(), processorRef.getCropCentreY(),
                       processorRef.getCropZoom()});
  livePreview.onCropChanged = [this](const dawcast::CropBox &b) {
    processorRef.setCrop(b.centreX, b.centreY, b.zoom);
    refreshPreview();
  };
  addAndMakeVisible(livePreview);
  addAndMakeVisible(outputPreview);
  showTakeLink.onClick = [this] {
    const auto take = processorRef.getLastTake();
    if (take.existsAsFile())
      take.revealToUser();
  };
  addChildComponent(showTakeLink);

  // ─── Band ─────────────────────────────────────────────────
  recordButton.onClick = [this] { toggleRecording(); };
  addAndMakeVisible(recordButton);
  addAndMakeVisible(levelMeter);

  // ─── Right: format + quality ──────────────────────────────
  for (const auto &f : kFormats) {
    auto *tile = formatTiles.add(new FormatTile(f.aspectW, f.aspectH, f.title, f.subtitle));
    tile->setRadioGroupId(1001);
    tile->setToggleState(processorRef.getFormatPreset() == f.presetId,
                         juce::dontSendNotification);
    const int id = f.presetId;
    tile->onClick = [this, id] {
      processorRef.setFormatPreset(id);
      refreshPreview();
    };
    addAndMakeVisible(tile);
  }

  for (int i = 0; i < 4; ++i)
    if (kQualities[i] == processorRef.getQuality())
      qualityControl.setSelectedIndex(i);
  qualityControl.onChange = [this](int i) {
    processorRef.setQuality(kQualities[i]);
    refreshPreview();
  };
  addAndMakeVisible(qualityControl);

  framingControl.setSelectedIndex(!processorRef.getFramingFill() ? 2
                                  : processorRef.getFollowMouse() ? 1
                                                                  : 0);
  framingControl.setTooltip("Focus: you place the box. Follow mouse: the box glides after "
                            "your cursor while recording. Fit: whole source with bars.");
  framingControl.onChange = [this](int i) {
    processorRef.setFramingFill(i < 2);
    processorRef.setFollowMouse(i == 1);
    refreshPreview();
  };
  addAndMakeVisible(framingControl);

  // ─── Source ───────────────────────────────────────────────
  if (processorRef.getCaptureMode() == "region")
    processorRef.setCaptureMode("display");
  lastCaptureIndex = captureIndexFor(processorRef.getCaptureMode());
  captureControl.setSelectedIndex(lastCaptureIndex);
  captureControl.onChange = [this](int i) { applyCaptureIndex(i); };
  addAndMakeVisible(captureControl);
  sourceDetail.onClick = [this] {
    const int i = captureControl.getSelectedIndex();
    if (i == 2)
      requestMenu(PendingMenu::Window);
    else if (i == 3)
      requestMenu(PendingMenu::Camera);
  };
  addAndMakeVisible(sourceDetail);

  // ─── Camera bubble ────────────────────────────────────────
  bubbleControl.setSelectedIndex(processorRef.getPipEnabled()
                                     ? (processorRef.getPipCircle() ? 1 : 2)
                                     : 0);
  bubbleControl.onChange = [this](int i) {
    processorRef.setPipEnabled(i > 0);
    if (i > 0)
      processorRef.setPipCircle(i == 1);
    if (i > 0 && processorRef.getCameraId().isEmpty())
      requestMenu(PendingMenu::BubbleCamera);
    processorRef.setPreviewWanted(true);
    refreshPreview();
  };
  addAndMakeVisible(bubbleControl);
  bubbleCornerControl.setSelectedIndex(processorRef.getPipCorner());
  bubbleCornerControl.onChange = [this](int i) {
    processorRef.setPipCorner(i);
    refreshPreview();
  };
  addAndMakeVisible(bubbleCornerControl);
  bubbleSizeControl.setSelectedIndex(processorRef.getPipSize() - 1);
  bubbleSizeControl.onChange = [this](int i) {
    processorRef.setPipSize(i + 1);
    refreshPreview();
  };
  addAndMakeVisible(bubbleSizeControl);
  bubbleCameraLink.onClick = [this] { requestMenu(PendingMenu::BubbleCamera); };
  addAndMakeVisible(bubbleCameraLink);

  // ─── Text ─────────────────────────────────────────────────
  overlayEditor.setMultiLine(true, true);
  overlayEditor.setReturnKeyStartsNewLine(true);
  overlayEditor.setScrollbarsShown(false);
  overlayEditor.setFont(fonts::sans(14.0f));
  overlayEditor.setIndents(10, 8);
  overlayEditor.setTextToShowWhenEmpty("Add a title or caption", colours::inkMuted);
  overlayEditor.setColour(juce::TextEditor::textColourId, colours::ink);
  overlayEditor.setColour(juce::TextEditor::backgroundColourId, colours::paperBright);
  overlayEditor.setText(processorRef.getOverlayText(), juce::dontSendNotification);
  overlayEditor.applyColourToAllText(colours::ink);
  overlayEditor.onTextChange = [this] {
    processorRef.setOverlayText(overlayEditor.getText());
    refreshPreview();
  };
  addAndMakeVisible(overlayEditor);

  fontSelector.setFont(processorRef.getTextStyle().font);
  fontSelector.onChange = [this](const juce::String &f) {
    auto st = processorRef.getTextStyle();
    st.font = f;
    processorRef.setTextStyle(st);
    refreshPreview();
  };
  addAndMakeVisible(fontSelector);
  styleButton.setTooltip("Size, colour, box, outline, shadow, spacing, alignment...");
  styleButton.onClick = [this] { openStylePanel(); };
  addAndMakeVisible(styleButton);

  {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    const bool tall = h > w * 3 / 2;
    const float y = processorRef.getTextStyle().posY;
    placeControl.setSelectedIndex(std::abs(y - dawcast::TextStyle::presetY(0, tall)) < 0.02f ? 0
                                  : std::abs(y - 0.5f) < 0.02f                               ? 1
                                                                                             : 2);
  }
  placeControl.onChange = [this](int i) {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    auto st = processorRef.getTextStyle();
    st.posY = dawcast::TextStyle::presetY(i, h > w * 3 / 2);
    processorRef.setTextStyle(st);
    refreshPreview();
  };
  addAndMakeVisible(placeControl);

  // ─── Save ─────────────────────────────────────────────────
  codecControl.setSelectedIndex(processorRef.getUseProRes() ? 1 : 0);
  codecControl.onChange = [this](int i) {
    processorRef.setUseProRes(i == 1);
    repaint();
  };
  addAndMakeVisible(codecControl);
  folderButton.setLeadingIcon(true);
  folderButton.onClick = [this] { showFolderMenu(); };
  updateFolderButton();
  addAndMakeVisible(folderButton);

  updateSourceDetail();
  refreshPreview();
  slowUpdate();
  processorRef.setPreviewWanted(true);
  startTimerHz(30);
  setSize(kWidth, kHeight);
}

DawCastEditor::~DawCastEditor() {
  stopTimer();
  processorRef.setPreviewWanted(false);
  setLookAndFeel(nullptr);
}

// ─── Behaviour ───────────────────────────────────────────────────

void DawCastEditor::toggleRecording() {
  if (processorRef.isRecording()) {
    processorRef.stopRecording();
    return;
  }
  const juce::String mode = processorRef.getCaptureMode();
  if (mode == "window" && processorRef.getWindowId() == 0) {
    requestMenu(PendingMenu::Window);
    return;
  }
  IPCClient::StartParams params;
  params.sampleRate = processorRef.getCurrentSampleRate();
  params.captureMode = mode;
  if (mode == "application")
    params.applicationBundleId = DawCastProcessor::getHostBundleID();
  processorRef.startRecording(params);
}

void DawCastEditor::applyCaptureIndex(int i) {
  if (i == 2) { // Window: pick which one
    requestMenu(PendingMenu::Window);
    return;
  }
  if (i == 3) { // Camera: pick if none chosen yet (re-click to change)
    if (processorRef.getCameraId().isEmpty() || lastCaptureIndex == 3) {
      requestMenu(PendingMenu::Camera);
      if (processorRef.getCameraId().isEmpty())
        return;
    }
  }
  lastCaptureIndex = i;
  processorRef.setCaptureMode(captureModeFor(i));
  livePreview.setFrame({});
  lastPreviewSerial = -1;
  processorRef.setPreviewWanted(true);
  updateSourceDetail();
  refreshPreview();
}

void DawCastEditor::requestMenu(PendingMenu which) {
  pendingMenu = which;
  pendingSince = tick;
  processorRef.requestSources();
}

void DawCastEditor::showSourceMenu(PendingMenu which) {
  juce::Array<juce::var> windows, cameras;
  int serial = 0;
  processorRef.getSources(windows, cameras, serial);

  juce::PopupMenu menu;
  if (which == PendingMenu::Window) {
    menu.addSectionHeader("RECORD WHICH WINDOW?");
    for (int i = 0; i < windows.size(); ++i) {
      const auto &w = windows.getReference(i);
      juce::String title = w["title"].toString();
      juce::String label = w["app"].toString();
      if (title.isNotEmpty())
        label << juce::String::fromUTF8(" — ") << title.substring(0, 60);
      menu.addItem(i + 1, label, true,
                   (juce::int64)w["id"] == processorRef.getWindowId());
    }
    if (windows.isEmpty())
      menu.addItem(-1, "No windows found (check Screen Recording permission)", false);
  } else {
    menu.addSectionHeader(which == PendingMenu::BubbleCamera ? "CAMERA FOR THE BUBBLE"
                                                             : "RECORD WHICH CAMERA?");
    for (int i = 0; i < cameras.size(); ++i) {
      const auto &c = cameras.getReference(i);
      menu.addItem(i + 1, c["name"].toString(), true,
                   c["id"].toString() == processorRef.getCameraId());
    }
    if (cameras.isEmpty())
      menu.addItem(-1, "No cameras found", false);
  }

  auto *target = which == PendingMenu::BubbleCamera ? static_cast<juce::Component *>(&bubbleControl)
                                                    : static_cast<juce::Component *>(&captureControl);
  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(target),
      [safe = juce::Component::SafePointer<DawCastEditor>(this), which, windows,
       cameras](int id) {
        if (safe == nullptr)
          return;
        auto &self = *safe;
        if (id <= 0) { // cancelled: fall back to the previous source
          self.captureControl.setSelectedIndex(self.lastCaptureIndex);
          if (which == PendingMenu::BubbleCamera && self.processorRef.getCameraId().isEmpty()) {
            self.processorRef.setPipEnabled(false);
            self.bubbleControl.setSelectedIndex(0);
          }
          self.refreshPreview();
          return;
        }
        if (which == PendingMenu::Window) {
          const auto &w = windows.getReference(id - 1);
          juce::String label = w["app"].toString();
          if (w["title"].toString().isNotEmpty())
            label << juce::String::fromUTF8(" — ") << w["title"].toString();
          self.processorRef.setWindow((juce::int64)w["id"], label);
          self.lastCaptureIndex = 2;
          self.processorRef.setCaptureMode("window");
          self.captureControl.setSelectedIndex(2);
        } else {
          const auto &c = cameras.getReference(id - 1);
          self.processorRef.setCamera(c["id"].toString(), c["name"].toString());
          if (which == PendingMenu::Camera) {
            self.lastCaptureIndex = 3;
            self.processorRef.setCaptureMode("camera");
            self.captureControl.setSelectedIndex(3);
          }
        }
        self.livePreview.setFrame({});
        self.lastPreviewSerial = -1;
        self.processorRef.setPreviewWanted(true);
        self.updateSourceDetail();
        self.refreshPreview();
      });
}

void DawCastEditor::updateSourceDetail() {
  const int i = captureControl.getSelectedIndex();
  juce::String text;
  if (i == 0)
    text = "MAIN DISPLAY";
  else if (i == 1)
    text = "THIS DAW'S WINDOWS";
  else if (i == 2)
    text = processorRef.getWindowLabel().isNotEmpty()
               ? processorRef.getWindowLabel().toUpperCase() + juce::String::fromUTF8("  ›")
               : juce::String("CHOOSE A WINDOW") + juce::String::fromUTF8("  ›");
  else
    text = processorRef.getCameraLabel().isNotEmpty()
               ? processorRef.getCameraLabel().toUpperCase() + juce::String::fromUTF8("  ›")
               : juce::String("CHOOSE A CAMERA") + juce::String::fromUTF8("  ›");
  sourceDetail.setButtonText(text);
  sourceDetail.setEnabled(i >= 2);

  const bool cameraMain = i == 3;
  bubbleCameraLink.setButtonText(
      cameraMain ? juce::String("CAMERA IS THE MAIN SOURCE")
      : processorRef.getCameraLabel().isNotEmpty()
          ? "CAM: " + processorRef.getCameraLabel().toUpperCase() + juce::String::fromUTF8("  ›")
          : juce::String("CHOOSE CAMERA") + juce::String::fromUTF8("  ›"));
}

void DawCastEditor::openStylePanel() {
  int w = 1080, h = 1920;
  processorRef.getOutputSize(w, h);
  auto panel = std::make_unique<TextStylePanel>(processorRef.getTextStyle(),
                                                processorRef.getOverlayText(), w, h);
  panel->setLookAndFeel(&lookAndFeel);
  panel->onChange = [safe = juce::Component::SafePointer<DawCastEditor>(this)](
                        const dawcast::TextStyle &st) {
    if (safe == nullptr)
      return;
    safe->processorRef.setTextStyle(st);
    safe->fontSelector.setFont(st.font);
    safe->refreshPreview();
  };
  auto &box = juce::CallOutBox::launchAsynchronously(std::move(panel),
                                                     styleButton.getScreenBounds(), nullptr);
  box.setLookAndFeel(&lookAndFeel);
}

void DawCastEditor::refreshPreview() {
  int w = 1920, h = 1080;
  processorRef.getOutputSize(w, h);
  const bool fill = processorRef.getFramingFill();
  const dawcast::CropBox box{processorRef.getCropCentreX(), processorRef.getCropCentreY(),
                             processorRef.getCropZoom()};
  livePreview.setFormat(w, h);
  livePreview.setFill(fill);
  livePreview.setCrop(box);
  livePreview.setFollow(fill && processorRef.getFollowMouse());
  followCrop = box;
  outputPreview.setFormat(w, h);
  outputPreview.setFill(fill);
  outputPreview.setCaption(processorRef.getOverlayText(), processorRef.getTextStyle());

  dawcast::PipSettings pip;
  pip.enabled = processorRef.getPipEnabled() && processorRef.getCaptureMode() != "camera";
  pip.corner = processorRef.getPipCorner();
  pip.size = DawCastProcessor::pipSizeFraction(processorRef.getPipSize());
  pip.circle = processorRef.getPipCircle();
  outputPreview.setPip(pip, processorRef.getPipPreviewFrame());

  int serial = 0;
  outputPreview.setSource(processorRef.getPreviewFrame(serial), box);
  repaint(footerArea);
  repaint(outputInfoArea);
}

void DawCastEditor::showFolderMenu() {
  const juce::String current = processorRef.getOutputPath();
  juce::PopupMenu menu;
  const char *names[] = {"Movies", "Desktop", "Downloads"};
  for (int i = 1; i <= 3; ++i)
    menu.addItem(i, names[i - 1], true, current == pathForPreset(i).getFullPathName());
  menu.addSeparator();
  menu.addItem(4, "Choose folder...");

  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(&folderButton),
      [safeThis = juce::Component::SafePointer<DawCastEditor>(this)](int id) {
        if (safeThis == nullptr || id == 0)
          return;
        auto &self = *safeThis;
        if (id >= 1 && id <= 3) {
          self.processorRef.setOutputPath(pathForPreset(id).getFullPathName());
          self.updateFolderButton();
          return;
        }
        self.fileChooser = std::make_unique<juce::FileChooser>(
            "Select output folder", juce::File(self.processorRef.getOutputPath()));
        self.fileChooser->launchAsync(
            juce::FileBrowserComponent::openMode |
                juce::FileBrowserComponent::canSelectDirectories,
            [safeThis](const juce::FileChooser &fc) {
              if (safeThis == nullptr)
                return;
              const auto result = fc.getResult();
              if (result.isDirectory()) {
                safeThis->processorRef.setOutputPath(result.getFullPathName());
                safeThis->updateFolderButton();
              }
            });
      });
}

void DawCastEditor::updateFolderButton() {
  const juce::String path = processorRef.getOutputPath();
  const juce::String home =
      juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
  folderButton.setButtonText(path.startsWith(home) ? "~" + path.substring(home.length()) : path);
  folderButton.setTooltip(path);
}

void DawCastEditor::timerCallback() {
  ++tick;
  levelMeter.pushLevels(processorRef.takePeakLevel(0), processorRef.takePeakLevel(1));

  int serial = 0;
  const juce::Image frame = processorRef.getPreviewFrame(serial);
  if (serial != lastPreviewSerial) {
    lastPreviewSerial = serial;
    livePreview.setFrame(frame);
    outputPreview.setSource(frame, livePreview.getCrop());
  }
  // Follow mouse: mirror what the recorder will do, so the box can be seen
  // gliding after the cursor (screen / DAW sources map onto the main display).
  if (processorRef.getFramingFill() && processorRef.getFollowMouse() &&
      livePreview.getFrame().isValid()) {
    const juce::String mode = processorRef.getCaptureMode();
    if (mode == "display" || mode == "application") {
      if (auto *display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
        const auto area = display->logicalBounds.toFloat();
        const auto m = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
        int w = 1080, h = 1920;
        processorRef.getOutputSize(w, h);
        const auto &f = livePreview.getFrame();
        followCrop.zoom = livePreview.getCrop().zoom;
        followCrop = dawcast::followStep(followCrop, (m.x - area.getX()) / area.getWidth(),
                                         (m.y - area.getY()) / area.getHeight(), f.getWidth(),
                                         f.getHeight(), w, h, 0.22);
        livePreview.showCropPosition(followCrop);
        outputPreview.setSource(frame, followCrop);
      }
    }
  }

  if (processorRef.getPipEnabled() && tick % 3 == 0)
    refreshPreview(); // bubble thumbnail (~10 fps)

  if (pendingMenu != PendingMenu::None) {
    juce::Array<juce::var> w, c;
    int sourcesSerial = 0;
    processorRef.getSources(w, c, sourcesSerial);
    if (sourcesSerial != lastSourcesSerial) {
      lastSourcesSerial = sourcesSerial;
      const auto which = pendingMenu;
      pendingMenu = PendingMenu::None;
      showSourceMenu(which);
    } else if (tick - pendingSince > 90) { // 3 s without an answer
      pendingMenu = PendingMenu::None;
      captureControl.setSelectedIndex(lastCaptureIndex);
    }
  }

  if (tick % 5 == 0)
    slowUpdate();
}

void DawCastEditor::slowUpdate() {
  const bool rec = processorRef.isRecording();
  const bool ready = processorRef.isRecorderReady();
  const bool connected = processorRef.getIPCClient().isConnected();

  recordButton.setRecording(rec);
  recordButton.setEnabled(rec || ready);

  const juce::String previewMsg = processorRef.getPreviewMessage();
  livePreview.setMessage(previewMsg.isNotEmpty() ? previewMsg
                         : connected ? juce::String("Starting the preview...")
                                     : juce::String("Starting the recorder..."));
  livePreview.setLocked(rec);

  const juce::int64 startMs = processorRef.getRecordingStartTime();
  const juce::String newTime =
      (rec && startMs > 0) ? formatElapsed(juce::Time::currentTimeMillis() - startMs)
                           : "00:00:00";
  const juce::String newHint = rec ? "TAP TO STOP" : ready ? "TAP TO RECORD" : "STARTING...";
  bool isErr = false;
  const juce::String newStatus = processorRef.getStatusMessage(isErr);
  if (newTime != timeText || newHint != hintText || newStatus != statusText ||
      isErr != statusIsError) {
    timeText = newTime;
    hintText = newHint;
    statusText = newStatus;
    statusIsError = isErr;
    repaint();
  }
  showTakeLink.setVisible(!rec && !isErr && processorRef.getLastTake().existsAsFile());

  const bool cameraMain = processorRef.getCaptureMode() == "camera";
  for (auto *t : formatTiles)
    t->setEnabled(!rec);
  for (juce::Component *c :
       std::initializer_list<juce::Component *>{&qualityControl, &framingControl, &captureControl,
                                                &placeControl, &codecControl, &folderButton,
                                                &fontSelector, &styleButton})
    c->setEnabled(!rec);
  sourceDetail.setEnabled(!rec && captureControl.getSelectedIndex() >= 2);
  bubbleControl.setEnabled(!rec && !cameraMain);
  const bool bubbleOn = processorRef.getPipEnabled() && !cameraMain;
  bubbleCornerControl.setEnabled(!rec && bubbleOn);
  bubbleSizeControl.setEnabled(!rec && bubbleOn);
  bubbleCameraLink.setEnabled(!rec && !cameraMain);
  overlayEditor.setReadOnly(rec);
  overlayEditor.setAlpha(rec ? 0.5f : 1.0f);
}

juce::String DawCastEditor::formatElapsed(juce::int64 elapsedMs) noexcept {
  const auto totalSec = (int)(elapsedMs / 1000);
  return juce::String::formatted("%02d:%02d:%02d", totalSec / 3600, (totalSec % 3600) / 60,
                                 totalSec % 60);
}

juce::File DawCastEditor::pathForPreset(int id) noexcept {
  switch (id) {
  case 2:
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("DawCast");
  case 3:
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Downloads/DawCast");
  default:
    return juce::File::getSpecialLocation(juce::File::userMoviesDirectory).getChildFile("DawCast");
  }
}

// ─── Painting ────────────────────────────────────────────────────

void DawCastEditor::paint(juce::Graphics &g) {
  g.fillAll(colours::paper);

  // Hairline rules
  g.setColour(colours::line);
  g.fillRect(leftPanel.getX(), outputHeaderArea.getY() - 10, leftPanel.getWidth(), 1);
  for (int y : rowRules)
    g.fillRect(rightPanel.getX(), y, rightPanel.getWidth(), 1);

  // ── Left panel text
  g.setColour(colours::accent);
  g.setFont(fonts::label(22.0f));
  g.drawText("LIVE PREVIEW", previewHeaderArea, juce::Justification::centredLeft);
  g.setColour(colours::inkSoft);
  g.setFont(fonts::italic(12.0f));
  g.drawText(!processorRef.getFramingFill()
                 ? juce::String("Fit: the whole source is recorded, with bars.")
             : processorRef.getFollowMouse()
                 ? juce::String("Follow mouse: the box glides after your cursor. Corner or scroll sets the zoom.")
                 : juce::String("Drag the box to frame. Corner or scroll to resize. Double-click to reset."),
             previewHintArea, juce::Justification::centredLeft, true);

  g.setColour(colours::accent);
  g.setFont(fonts::label(22.0f));
  g.drawText("OUTPUT", outputHeaderArea, juce::Justification::centredLeft);

  {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    auto r = outputInfoArea;
    g.setColour(colours::ink);
    g.setFont(fonts::label(34.0f));
    g.drawText(juce::String(w) + juce::String::fromUTF8(" × ") + juce::String(h),
               r.removeFromTop(40), juce::Justification::centredLeft);
    g.setColour(colours::inkSoft);
    g.setFont(fonts::label(15.0f));
    g.drawText(juce::String::fromUTF8("60 FPS · ") +
                   (processorRef.getUseProRes() ? juce::String("PRORES 422 HQ")
                                                : juce::String::fromUTF8("H.264 · ") + bitrateText(w, h)),
               r.removeFromTop(20), juce::Justification::centredLeft);
  }
  if (statusText.isNotEmpty()) {
    g.setColour(statusIsError ? colours::warn : colours::inkSoft);
    g.setFont(statusIsError ? fonts::sans(12.5f, true) : fonts::italic(12.5f));
    g.drawFittedText(statusText, statusArea, juce::Justification::topLeft, 5);
  }

  // ── Centre band
  g.setColour(colours::band);
  g.fillRect(bandArea);
  g.setColour(juce::Colours::white);
  g.setFont(fonts::label(40.0f));
  {
    auto r = wordmarkArea;
    g.drawText("DAW", r.removeFromTop(r.getHeight() / 2), juce::Justification::centred);
    g.drawText("CAST", r, juce::Justification::centred);
  }
  g.setFont(fonts::label(25.0f, false));
  g.drawText(timeText, timeArea, juce::Justification::centred);
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.setFont(fonts::label(13.0f));
  g.drawText(hintText, recHintArea, juce::Justification::centred);
  g.setColour(juce::Colours::white.withAlpha(0.3f));
  g.fillRect(bandArea.getX() + 22, recHintArea.getBottom() + 12, bandArea.getWidth() - 44, 1);
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.setFont(fonts::label(13.0f));
  g.drawText("L   IN   R", meterLabelArea, juce::Justification::centred);

  // ── Right panel row labels
  g.setColour(colours::accent);
  g.setFont(fonts::label(17.0f));
  for (const auto &l : rowLabels)
    g.drawText(l.first, l.second, juce::Justification::centredLeft);

  // ── Footer bar
  g.setColour(colours::footer);
  g.fillRect(footerArea);
  {
    auto r = footerArea.reduced(kPad, 0);
    g.setFont(fonts::label(16.0f, false));
    g.setColour(juce::Colours::white);
    const juce::String left = juce::String("DawCast  |  ") + kVersion + "  |  " +
                              juce::String(processorRef.getCurrentSampleRate() / 1000.0, 1) +
                              " kHz  |  master bus, no virtual audio device";
    g.drawText(left, r, juce::Justification::centredLeft);

    const bool rec = processorRef.isRecording();
    const bool ready = processorRef.isRecorderReady();
    const juce::String state = rec ? "REC" : ready ? "READY" : "STARTING";
    const auto stateFont = fonts::label(16.0f);
    const float sw = juce::GlyphArrangement::getStringWidth(stateFont, state);
    auto sr = r.removeFromRight((int)sw + 18);
    g.setColour(rec ? juce::Colour(0xffff6b5a) : ready ? colours::haint : colours::inkMuted);
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(
        {(float)sr.getX() + 4.0f, (float)sr.getCentreY()}));
    g.setColour(juce::Colours::white);
    g.setFont(stateFont);
    g.drawText(state, sr.withTrimmedLeft(14), juce::Justification::centredLeft);
  }
}

// ─── Layout ──────────────────────────────────────────────────────

void DawCastEditor::resized() {
  auto all = getLocalBounds();
  footerArea = all.removeFromBottom(kFooterH);
  leftPanel = all.removeFromLeft(kLeftW);
  bandArea = all.removeFromLeft(kBandW);
  rightPanel = all;

  // ── Left panel
  {
    auto r = leftPanel.reduced(kPad, 0);
    r.removeFromTop(10);
    previewHeaderArea = r.removeFromTop(32);
    livePreview.setBounds(r.removeFromTop(236));
    r.removeFromTop(6);
    previewHintArea = r.removeFromTop(16);
    r.removeFromTop(20);
    outputHeaderArea = r.removeFromTop(28);
    r.removeFromTop(6);
    auto bottom = r.withTrimmedBottom(14);
    outputPreview.setBounds(bottom.removeFromLeft(130));
    bottom.removeFromLeft(18);
    outputInfoArea = bottom.removeFromTop(64);
    bottom.removeFromTop(10);
    showTakeLink.setBounds(bottom.removeFromBottom(22).withWidth(150));
    statusArea = bottom;
  }

  // ── Band
  {
    auto r = bandArea.reduced(10, 0);
    r.removeFromTop(16);
    wordmarkArea = r.removeFromTop(82);
    r.removeFromTop(8);
    timeArea = r.removeFromTop(30);
    r.removeFromTop(10);
    recordButton.setBounds(r.removeFromTop(92).withSizeKeepingCentre(92, 92));
    r.removeFromTop(6);
    recHintArea = r.removeFromTop(18);
    r.removeFromTop(30);
    meterLabelArea = r.removeFromBottom(20);
    r.removeFromBottom(6);
    levelMeter.setBounds(r.withSizeKeepingCentre(40, r.getHeight() - 8));
  }

  // ── Right panel rows
  rowLabels.clear();
  rowRules.clear();
  auto r = rightPanel.reduced(kPad, 0);
  r.removeFromTop(4);
  auto row = [&](const juce::String &label, int height) {
    auto rr = r.removeFromTop(height);
    rowLabels.add({label, rr.removeFromLeft(kLabelW).withHeight(36)});
    rowRules.add(rr.getBottom());
    return rr;
  };
  auto centreRow = [](juce::Rectangle<int> rr, int h) {
    return rr.withSizeKeepingCentre(rr.getWidth(), h);
  };

  {
    auto rr = row("FORMAT", 78).reduced(0, 8);
    const int gap = 6, n = formatTiles.size();
    const int tileW = (rr.getWidth() - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
      formatTiles[i]->setBounds(rr.removeFromLeft(tileW));
      rr.removeFromLeft(gap);
    }
  }
  qualityControl.setBounds(centreRow(row("QUALITY", 46), 28));
  framingControl.setBounds(centreRow(row("FRAMING", 46), 28));
  {
    auto rr = row("SOURCE", 68).reduced(0, 8);
    captureControl.setBounds(rr.removeFromTop(28));
    rr.removeFromTop(4);
    sourceDetail.setBounds(rr);
  }
  {
    auto rr = row("BUBBLE", 98).reduced(0, 8);
    bubbleControl.setBounds(rr.removeFromTop(28));
    rr.removeFromTop(6);
    auto line = rr.removeFromTop(28);
    bubbleSizeControl.setBounds(line.removeFromRight(96));
    line.removeFromRight(8);
    bubbleCornerControl.setBounds(line);
    rr.removeFromTop(2);
    bubbleCameraLink.setBounds(rr);
  }
  overlayEditor.setBounds(row("TEXT", 62).reduced(0, 7));
  {
    auto rr = centreRow(row("FONT", 46), 30);
    styleButton.setBounds(rr.removeFromRight(86));
    rr.removeFromRight(8);
    fontSelector.setBounds(rr);
  }
  placeControl.setBounds(centreRow(row("PLACE", 46), 28));
  {
    auto rr = centreRow(row("SAVE", 46), 30);
    codecControl.setBounds(rr.removeFromLeft(132));
    rr.removeFromLeft(8);
    folderButton.setBounds(rr);
  }
  if (!rowRules.isEmpty())
    rowRules.removeLast(); // no rule under the last row
}
