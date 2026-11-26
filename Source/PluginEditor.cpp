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
constexpr double kReplayOptions[] = {0.0, 30.0, 60.0};
constexpr double kBestOptions[] = {0.0, 15.0, 30.0, 60.0};
constexpr double kTitleOptions[] = {0.0, 1.0, 2.0, 3.0};
constexpr double kFadeOptions[] = {0.0, 0.5, 1.0, 2.0};

constexpr int kWidth = 960;
constexpr int kHeight = 640;
constexpr int kFooterH = 34;
constexpr int kLeftW = 432;
constexpr int kBandW = 138;
constexpr int kPad = 16;
constexpr int kLabelW = 92;
constexpr int kTabsH = 46;
const char *kVersion = "v0.4";

int captureIndexFor(const juce::String &mode) {
  return mode == "application" ? 1 : mode == "window" ? 2 : mode == "camera" ? 3 : 0;
}
const char *captureModeFor(int index) {
  return index == 1 ? "application" : index == 2 ? "window" : index == 3 ? "camera" : "display";
}
int overlayIndexFor(const juce::String &src) {
  return src == "camera" ? 1 : src == "window" ? 2 : src == "display" ? 3 : 0;
}
template <size_t N> int indexOf(const double (&opts)[N], double v) {
  for (size_t i = 0; i < N; ++i)
    if (std::abs(opts[i] - v) < 1e-6)
      return (int)i;
  return 0;
}
juce::String bitrateText(int w, int h) {
  const double mbps = juce::jlimit(4.0, 80.0, (double)w * h * 60 * 0.10 / 1.0e6);
  return juce::String(juce::roundToInt(mbps)) + " MBPS";
}
void setupField(juce::TextEditor &ed, const juce::String &placeholder, const juce::String &text) {
  ed.setMultiLine(false);
  ed.setFont(fonts::sans(14.0f));
  ed.setIndents(10, 6);
  ed.setColour(juce::TextEditor::textColourId, colours::ink);
  ed.setColour(juce::TextEditor::backgroundColourId, colours::paperBright);
  ed.setTextToShowWhenEmpty(placeholder, colours::inkMuted);
  ed.setText(text, juce::dontSendNotification);
  ed.applyColourToAllText(colours::ink);
}
} // namespace

DawCastEditor::DawCastEditor(DawCastProcessor &p)
    : AudioProcessorEditor(&p), processorRef(p) {
  setLookAndFeel(&lookAndFeel);
  const auto quick = processorRef.getQuickEdits();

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
  recordButton.onClick = [this] { onRecordButton(); };
  addAndMakeVisible(recordButton);
  addAndMakeVisible(levelMeter);

  // ─── Tabs ─────────────────────────────────────────────────
  pageTabs.onChange = [this](int i) { setPage(i); };
  addAndMakeVisible(pageTabs);

  // ═══ RECORD page ═══════════════════════════════════════════
  for (const auto &f : kFormats) {
    auto *tile = formatTiles.add(new FormatTile(f.aspectW, f.aspectH, f.title, f.subtitle));
    tile->setRadioGroupId(1001);
    tile->setToggleState(processorRef.getFormatPreset() == f.presetId, juce::dontSendNotification);
    const int id = f.presetId;
    tile->onClick = [this, id] {
      processorRef.setFormatPreset(id);
      refreshPreview();
    };
    addChildComponent(tile);
  }
  for (int i = 0; i < 4; ++i)
    if (kQualities[i] == processorRef.getQuality())
      qualityControl.setSelectedIndex(i);
  qualityControl.onChange = [this](int i) {
    processorRef.setQuality(kQualities[i]);
    refreshPreview();
  };
  framingControl.setSelectedIndex(!processorRef.getFramingFill() ? 2
                                  : processorRef.getFollowMouse() ? 1
                                                                  : 0);
  framingControl.setTooltip("Focus: you place the box. Follow: the box glides after your "
                            "mouse while recording. Fit: whole source with bars.");
  framingControl.onChange = [this](int i) {
    processorRef.setFramingFill(i < 2);
    processorRef.setFollowMouse(i == 1);
    refreshPreview();
  };
  if (processorRef.getCaptureMode() == "region")
    processorRef.setCaptureMode("display");
  lastCaptureIndex = captureIndexFor(processorRef.getCaptureMode());
  captureControl.setSelectedIndex(lastCaptureIndex);
  captureControl.onChange = [this](int i) { applyCaptureIndex(i); };
  sourceDetail.onClick = [this] {
    const int i = captureControl.getSelectedIndex();
    if (i == 2)
      requestMenu(PendingMenu::Window);
    else if (i == 3)
      requestMenu(PendingMenu::Camera);
  };
  followDawTag.setToggleState(quick.followDaw, juce::dontSendNotification);
  followDawTag.setTooltip("Recording starts when you press play in your DAW and stops when you stop.");
  followDawTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.followDaw = followDawTag.getToggleState(); });
  };
  replayControl.setSelectedIndex(0); // replay is never armed on open
  replayControl.setTooltip("Keeps recording in the background. Press the big button to save "
                           "the last 30 or 60 seconds, any time something good happens.");
  replayControl.onChange = [this](int i) {
    const bool wasBuffering = processorRef.isReplayBuffering();
    editQuick([i](dawcast::QuickEdits &q) { q.replaySeconds = kReplayOptions[i]; });
    if (wasBuffering)
      processorRef.setReplayArmed(false); // re-armed by slowUpdate once stopped
    else if (i > 0)
      processorRef.setReplayArmed(true);
    slowUpdate();
  };
  bestPartControl.setSelectedIndex(indexOf(kBestOptions, quick.bestPartSeconds));
  bestPartControl.setTooltip("After each take, also save the loudest 15/30/60 seconds as its own clip.");
  bestPartControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.bestPartSeconds = kBestOptions[i]; });
  };
  codecControl.setSelectedIndex(processorRef.getUseProRes() ? 1 : 0);
  codecControl.onChange = [this](int i) {
    processorRef.setUseProRes(i == 1);
    repaint();
  };
  folderButton.setLeadingIcon(true);
  folderButton.onClick = [this] { showFolderMenu(); };
  updateFolderButton();

  // ═══ LAYERS page ═══════════════════════════════════════════
  lastOverlayIndex = overlayIndexFor(processorRef.getOverlaySource());
  overlaySourceControl.setSelectedIndex(lastOverlayIndex);
  overlaySourceControl.setTooltip("A second feed on top of the recording: your camera, "
                                  "another window, or the whole screen.");
  overlaySourceControl.onChange = [this](int i) { applyOverlayIndex(i); };
  overlayLayoutControl.setSelectedIndex(quick.overlayLayout);
  overlayLayoutControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.overlayLayout = i; });
  };
  overlayShapeControl.setSelectedIndex(processorRef.getPipCircle() ? 0 : 1);
  overlayShapeControl.onChange = [this](int i) {
    processorRef.setPipCircle(i == 0);
    refreshPreview();
  };
  overlayCornerControl.setSelectedIndex(processorRef.getPipCorner());
  overlayCornerControl.onChange = [this](int i) {
    processorRef.setPipCorner(i);
    refreshPreview();
  };
  overlaySizeControl.setSelectedIndex(processorRef.getPipSize() - 1);
  overlaySizeControl.onChange = [this](int i) {
    processorRef.setPipSize(i + 1);
    refreshPreview();
  };
  overlayDetail.onClick = [this] {
    const int i = overlaySourceControl.getSelectedIndex();
    if (i == 1)
      requestMenu(PendingMenu::OverlayCamera);
    else if (i == 2)
      requestMenu(PendingMenu::OverlayWindow);
  };

  visStyleControl.setSelectedIndex(quick.visStyle);
  visStyleControl.setTooltip("Audio-reactive layer burned into the video, in sync with your track.");
  visStyleControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.visStyle = i; });
  };
  visPositionControl.setSelectedIndex(quick.visPosition);
  visPositionControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.visPosition = i; });
  };
  visSwatches.setColour(quick.visColour);
  visSwatches.onChange = [this](juce::uint32 c) {
    editQuick([c](dawcast::QuickEdits &q) { q.visColour = c; });
  };
  punchControl.setSelectedIndex(quick.punchMode);
  punchControl.setTooltip("Quick zoom-in hits: on kick drums (from the audio), or on every "
                          "beat / bar from your DAW's tempo.");
  punchControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.punchMode = i; });
  };
  bpmTag.setToggleState(quick.bpmBadge, juce::dontSendNotification);
  bpmTag.setTooltip("Shows the DAW tempo as a badge.");
  bpmTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.bpmBadge = bpmTag.getToggleState(); });
  };
  setupField(badgeEditor, "Key or text badge (e.g. F# MIN)", quick.customBadge);
  badgeEditor.onTextChange = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.customBadge = badgeEditor.getText(); });
  };
  setupField(watermarkEditor, "@yourhandle", quick.watermarkText);
  watermarkEditor.onTextChange = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.watermarkText = watermarkEditor.getText(); });
  };
  logoButton.setTooltip("Pick a PNG/JPG logo (cancel the picker to remove it).");
  logoButton.onClick = [this] { chooseLogo(); };
  watermarkCornerControl.setSelectedIndex(quick.watermarkCorner);
  watermarkCornerControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.watermarkCorner = i; });
  };

  // ═══ TEXT page ═════════════════════════════════════════════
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
  fontSelector.setFont(processorRef.getTextStyle().font);
  fontSelector.onChange = [this](const juce::String &f) {
    auto st = processorRef.getTextStyle();
    st.font = f;
    processorRef.setTextStyle(st);
    refreshPreview();
  };
  styleButton.setTooltip("Size, colour, box, outline, shadow, spacing, alignment...");
  styleButton.onClick = [this] { openStylePanel(); };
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
  setupField(titleEditor, "Opening title card", quick.titleText);
  titleEditor.onTextChange = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.titleText = titleEditor.getText(); });
  };
  titleSecondsControl.setSelectedIndex(indexOf(kTitleOptions, quick.titleSeconds));
  titleSecondsControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.titleSeconds = kTitleOptions[i]; });
  };
  fadeControl.setSelectedIndex(indexOf(kFadeOptions, quick.fadeSeconds));
  fadeControl.setTooltip("Fade video + audio in at the start and out when you stop.");
  fadeControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.fadeSeconds = kFadeOptions[i]; });
  };

  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &captureControl, &sourceDetail, &followDawTag,
           &replayControl, &bestPartControl, &codecControl, &folderButton,
           &overlaySourceControl, &overlayLayoutControl, &overlayShapeControl,
           &overlayCornerControl, &overlaySizeControl, &overlayDetail, &visStyleControl,
           &visPositionControl, &visSwatches, &punchControl, &bpmTag, &badgeEditor,
           &watermarkEditor, &logoButton, &watermarkCornerControl, &overlayEditor,
           &fontSelector, &styleButton, &placeControl, &titleEditor, &titleSecondsControl,
           &fadeControl})
    addChildComponent(c);

  previewSamples.assign(dawcast::AudioVisualizer::kFft, 0.0f);
  logoPath = quick.watermarkLogo;
  if (logoPath.isNotEmpty())
    logoImage = juce::ImageFileFormat::loadFrom(juce::File(logoPath));
  if (logoImage.isValid())
    logoButton.setButtonText(juce::String::fromUTF8("LOGO ✓"));

  setPage(kRecordPage);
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

void DawCastEditor::setPage(int p) {
  page = p;
  pageTabs.setSelectedIndex(p);
  const bool rec = p == kRecordPage, lay = p == kLayersPage, txt = p == kTextPage;
  for (auto *t : formatTiles)
    t->setVisible(rec);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &captureControl, &sourceDetail, &followDawTag,
           &replayControl, &bestPartControl, &codecControl, &folderButton})
    c->setVisible(rec);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &overlaySourceControl, &overlayLayoutControl, &overlayShapeControl,
           &overlayCornerControl, &overlaySizeControl, &overlayDetail, &visStyleControl,
           &visPositionControl, &visSwatches, &punchControl, &bpmTag, &badgeEditor,
           &watermarkEditor, &logoButton, &watermarkCornerControl})
    c->setVisible(lay);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &overlayEditor, &fontSelector, &styleButton, &placeControl, &titleEditor,
           &titleSecondsControl, &fadeControl})
    c->setVisible(txt);
  resized();
  repaint();
}

void DawCastEditor::editQuick(const std::function<void(dawcast::QuickEdits &)> &change) {
  auto q = processorRef.getQuickEdits();
  change(q);
  processorRef.setQuickEdits(q);
  refreshPreview();
}

juce::StringArray DawCastEditor::currentBadges() const {
  const auto q = processorRef.getQuickEdits();
  juce::StringArray b;
  if (q.bpmBadge)
    b.add(processorRef.getHostBpm() > 0
              ? juce::String(juce::roundToInt(processorRef.getHostBpm())) + " BPM"
              : juce::String("120 BPM"));
  if (q.customBadge.trim().isNotEmpty())
    b.add(q.customBadge.trim().toUpperCase());
  return b;
}

void DawCastEditor::onRecordButton() {
  if (processorRef.isReplayBuffering()) {
    processorRef.saveReplay();
    return;
  }
  if (processorRef.isRecording()) {
    processorRef.stopRecording();
    return;
  }
  if (processorRef.getCaptureMode() == "window" && processorRef.getWindowId() == 0) {
    requestMenu(PendingMenu::Window);
    return;
  }
  processorRef.startRecordingFromSettings();
}

void DawCastEditor::chooseLogo() {
  fileChooser = std::make_unique<juce::FileChooser>(
      "Choose a logo image", juce::File(logoPath).getParentDirectory(), "*.png;*.jpg;*.jpeg");
  fileChooser->launchAsync(
      juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
      [safe = juce::Component::SafePointer<DawCastEditor>(this)](const juce::FileChooser &fc) {
        if (safe == nullptr)
          return;
        const auto f = fc.getResult();
        safe->logoPath = f.existsAsFile() ? f.getFullPathName() : juce::String();
        safe->logoImage = f.existsAsFile() ? juce::ImageFileFormat::loadFrom(f) : juce::Image();
        const auto path = safe->logoPath;
        safe->editQuick([path](dawcast::QuickEdits &q) { q.watermarkLogo = path; });
        safe->logoButton.setButtonText(path.isNotEmpty() ? juce::String::fromUTF8("LOGO ✓")
                                                         : juce::String("LOGO"));
      });
}

void DawCastEditor::applyCaptureIndex(int i) {
  if (i == 2) {
    requestMenu(PendingMenu::Window);
    return;
  }
  if (i == 3) {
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

void DawCastEditor::applyOverlayIndex(int i) {
  if (i == 1 && (processorRef.getCameraId().isEmpty() || lastOverlayIndex == 1)) {
    requestMenu(PendingMenu::OverlayCamera);
    if (processorRef.getCameraId().isEmpty())
      return;
  }
  if (i == 2) {
    requestMenu(PendingMenu::OverlayWindow);
    return;
  }
  lastOverlayIndex = i;
  processorRef.setOverlaySource(i == 1 ? "camera" : i == 3 ? "display" : "off");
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
  const bool wantWindows = which == PendingMenu::Window || which == PendingMenu::OverlayWindow;
  const juce::int64 currentWindow = which == PendingMenu::OverlayWindow
                                        ? processorRef.getOverlayWindowId()
                                        : processorRef.getWindowId();

  juce::PopupMenu menu;
  if (wantWindows) {
    menu.addSectionHeader(which == PendingMenu::OverlayWindow ? "OVERLAY WHICH WINDOW?"
                                                              : "RECORD WHICH WINDOW?");
    for (int i = 0; i < windows.size(); ++i) {
      const auto &w = windows.getReference(i);
      juce::String label = w["app"].toString();
      if (w["title"].toString().isNotEmpty())
        label << juce::String::fromUTF8(" — ") << w["title"].toString().substring(0, 60);
      menu.addItem(i + 1, label, true, (juce::int64)w["id"] == currentWindow);
    }
    if (windows.isEmpty())
      menu.addItem(-1, "No windows found (check Screen Recording permission)", false);
  } else {
    menu.addSectionHeader(which == PendingMenu::OverlayCamera ? "CAMERA FOR THE OVERLAY"
                                                              : "RECORD WHICH CAMERA?");
    for (int i = 0; i < cameras.size(); ++i) {
      const auto &c = cameras.getReference(i);
      menu.addItem(i + 1, c["name"].toString(), true, c["id"].toString() == processorRef.getCameraId());
    }
    if (cameras.isEmpty())
      menu.addItem(-1, "No cameras found", false);
  }

  const bool forOverlay = which == PendingMenu::OverlayWindow || which == PendingMenu::OverlayCamera;
  auto *target = forOverlay ? static_cast<juce::Component *>(&overlaySourceControl)
                            : static_cast<juce::Component *>(&captureControl);
  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(target),
      [safe = juce::Component::SafePointer<DawCastEditor>(this), which, windows, cameras,
       forOverlay](int id) {
        if (safe == nullptr)
          return;
        auto &self = *safe;
        if (id <= 0) { // cancelled: back to the previous choice
          self.captureControl.setSelectedIndex(self.lastCaptureIndex);
          self.overlaySourceControl.setSelectedIndex(self.lastOverlayIndex);
          self.refreshPreview();
          return;
        }
        if (which == PendingMenu::Window || which == PendingMenu::OverlayWindow) {
          const auto &w = windows.getReference(id - 1);
          juce::String label = w["app"].toString();
          if (w["title"].toString().isNotEmpty())
            label << juce::String::fromUTF8(" — ") << w["title"].toString();
          if (forOverlay) {
            self.processorRef.setOverlayWindow((juce::int64)w["id"], label);
            self.processorRef.setOverlaySource("window");
            self.lastOverlayIndex = 2;
            self.overlaySourceControl.setSelectedIndex(2);
          } else {
            self.processorRef.setWindow((juce::int64)w["id"], label);
            self.lastCaptureIndex = 2;
            self.processorRef.setCaptureMode("window");
            self.captureControl.setSelectedIndex(2);
          }
        } else {
          const auto &c = cameras.getReference(id - 1);
          self.processorRef.setCamera(c["id"].toString(), c["name"].toString());
          if (forOverlay) {
            self.processorRef.setOverlaySource("camera");
            self.lastOverlayIndex = 1;
            self.overlaySourceControl.setSelectedIndex(1);
          } else {
            self.lastCaptureIndex = 3;
            self.processorRef.setCaptureMode("camera");
            self.captureControl.setSelectedIndex(3);
          }
        }
        if (!forOverlay) {
          self.livePreview.setFrame({});
          self.lastPreviewSerial = -1;
        }
        self.processorRef.setPreviewWanted(true);
        self.updateSourceDetail();
        self.refreshPreview();
      });
}

void DawCastEditor::updateSourceDetail() {
  const auto arrow = juce::String::fromUTF8("  ›");
  const int i = captureControl.getSelectedIndex();
  juce::String text;
  if (i == 0)
    text = "MAIN DISPLAY";
  else if (i == 1)
    text = "THIS DAW'S WINDOWS";
  else if (i == 2)
    text = (processorRef.getWindowLabel().isNotEmpty() ? processorRef.getWindowLabel().toUpperCase()
                                                       : juce::String("CHOOSE A WINDOW")) + arrow;
  else
    text = (processorRef.getCameraLabel().isNotEmpty() ? processorRef.getCameraLabel().toUpperCase()
                                                       : juce::String("CHOOSE A CAMERA")) + arrow;
  sourceDetail.setButtonText(text);

  const int o = overlaySourceControl.getSelectedIndex();
  juce::String ov;
  if (o == 0)
    ov = "NO OVERLAY";
  else if (o == 1)
    ov = (processorRef.getCaptureMode() == "camera")
             ? juce::String("CAMERA IS ALREADY THE MAIN SOURCE")
             : "CAM: " + processorRef.getCameraLabel().toUpperCase() + arrow;
  else if (o == 2)
    ov = (processorRef.getOverlayWindowLabel().isNotEmpty()
              ? processorRef.getOverlayWindowLabel().toUpperCase()
              : juce::String("CHOOSE A WINDOW")) + arrow;
  else
    ov = "WHOLE SCREEN";
  overlayDetail.setButtonText(ov);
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
  const auto q = processorRef.getQuickEdits();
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
  pip.enabled = processorRef.getPipEnabled();
  pip.corner = processorRef.getPipCorner();
  pip.size = DawCastProcessor::pipSizeFraction(processorRef.getPipSize());
  pip.circle = processorRef.getPipCircle();
  pip.layout = q.overlayLayout;
  pip.aspect = processorRef.getOverlaySource() == "camera" ? 0.75 : 0.625;
  pip.fit = processorRef.getOverlaySource() != "camera" && !pip.circle;
  outputPreview.setPip(pip, processorRef.getPipPreviewFrame());

  dawcast::VisualizerSettings vs;
  vs.style = q.visStyle;
  vs.position = q.visPosition;
  vs.colour = q.visColour;
  const auto &cur = previewVis.getSettings();
  if (vs.style != cur.style || vs.position != cur.position || vs.colour != cur.colour ||
      previewSamples.empty())
    previewVis.configure(vs, processorRef.getCurrentSampleRate());
  outputPreview.setVisualizer(q.visStyle != 0 ? &previewVis : nullptr);
  outputPreview.setBadges(currentBadges());
  outputPreview.setWatermark(q.watermarkText, logoImage, q.watermarkCorner, q.watermarkOpacity);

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
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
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

  // Follow mouse: mirror the recorder's easing on the main display.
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

  // Live audio → visualizer + zoom punch preview.
  const auto q = processorRef.getQuickEdits();
  if (q.visStyle != 0 || q.punchMode == 1) {
    processorRef.copyPreviewAudio(previewSamples.data(), (int)previewSamples.size());
    previewVis.analyse(previewSamples.data(), (int)previewSamples.size(), 1.0 / 30.0);
    if (previewVis.kickDetected())
      lastKickTick = tick;
    if (q.visStyle != 0)
      outputPreview.repaint();
  }
  double since = 1.0;
  if (q.punchMode == 1) {
    since = (tick - lastKickTick) / 30.0;
  } else if (q.punchMode >= 2 && processorRef.isHostPlaying() && processorRef.getHostBpm() > 0) {
    const double unit = q.punchMode == 3 ? juce::jmax(1, processorRef.getHostBeatsPerBar()) : 1;
    const double beat = processorRef.getHostBeat() / unit;
    since = (beat - std::floor(beat)) * unit * 60.0 / processorRef.getHostBpm();
  }
  outputPreview.setPunchZoom(q.punchMode != 0 ? dawcast::punchZoom(since, 0.08f) : 1.0);

  if (processorRef.getPipEnabled() && tick % 3 == 0)
    refreshPreview(); // overlay thumbnail (~10 fps)

  if (pendingMenu != PendingMenu::None) {
    juce::Array<juce::var> w, c;
    int sourcesSerial = 0;
    processorRef.getSources(w, c, sourcesSerial);
    if (sourcesSerial != lastSourcesSerial) {
      lastSourcesSerial = sourcesSerial;
      const auto which = pendingMenu;
      pendingMenu = PendingMenu::None;
      showSourceMenu(which);
    } else if (tick - pendingSince > 90) {
      pendingMenu = PendingMenu::None;
      captureControl.setSelectedIndex(lastCaptureIndex);
      overlaySourceControl.setSelectedIndex(lastOverlayIndex);
    }
  }

  if (tick % 5 == 0)
    slowUpdate();
}

void DawCastEditor::slowUpdate() {
  const bool rec = processorRef.isRecording();
  const bool replay = processorRef.isReplayBuffering();
  const bool stopping = processorRef.isStopping();
  const bool ready = processorRef.isRecorderReady();
  const bool connected = processorRef.getIPCClient().isConnected();
  const auto q = processorRef.getQuickEdits();

  // Replay chosen but not buffering yet (just enabled, or restarting): arm it.
  if (q.replaySeconds > 0.0 && !rec && !stopping && ready)
    processorRef.setReplayArmed(true);

  recordButton.setReplayMode(replay);
  recordButton.setRecording(rec && !replay);
  recordButton.setEnabled((rec && !stopping) || (ready && !rec));

  const juce::String previewMsg = processorRef.getPreviewMessage();
  livePreview.setMessage(previewMsg.isNotEmpty() ? previewMsg
                         : connected ? juce::String("Starting the preview...")
                                     : juce::String("Starting the recorder..."));
  livePreview.setLocked(rec);
  outputPreview.setTitleCard(q.titleText, titleEditor.hasKeyboardFocus(true) && q.titleSeconds > 0);
  outputPreview.setBadges(currentBadges());

  const juce::int64 startMs = processorRef.getRecordingStartTime();
  const juce::String newTime =
      (rec && startMs > 0) ? formatElapsed(juce::Time::currentTimeMillis() - startMs) : "00:00:00";
  const juce::String newHint = stopping ? juce::String("FINISHING...")
                               : replay ? "SAVE LAST " + juce::String((int)q.replaySeconds) + "S"
                               : rec    ? juce::String("TAP TO STOP")
                               : ready  ? juce::String(q.followDaw ? "PRESS PLAY OR TAP" : "TAP TO RECORD")
                                        : juce::String("STARTING...");
  bool isErr = false;
  const juce::String newStatus = processorRef.getStatusMessage(isErr);
  if (newTime != timeText || newHint != hintText || newStatus != statusText || isErr != statusIsError) {
    timeText = newTime;
    hintText = newHint;
    statusText = newStatus;
    statusIsError = isErr;
    repaint();
  }
  showTakeLink.setVisible(!rec && !isErr && processorRef.getLastTake().existsAsFile());

  // Settings are locked during a take / while the replay buffer runs.
  const bool lock = rec;
  const bool cameraMain = processorRef.getCaptureMode() == "camera";
  for (auto *t : formatTiles)
    t->setEnabled(!lock);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &captureControl, &codecControl, &folderButton,
           &bestPartControl, &overlaySourceControl, &visStyleControl, &punchControl, &bpmTag,
           &badgeEditor, &watermarkEditor, &logoButton, &watermarkCornerControl, &fontSelector,
           &styleButton, &placeControl, &titleEditor, &titleSecondsControl, &fadeControl})
    c->setEnabled(!lock);
  replayControl.setEnabled(!rec || replay);
  followDawTag.setEnabled(!lock && q.replaySeconds <= 0.0);
  sourceDetail.setEnabled(!lock && captureControl.getSelectedIndex() >= 2);
  const bool overlayOn = processorRef.getPipEnabled();
  const bool bubble = overlayOn && q.overlayLayout == 0;
  overlayLayoutControl.setEnabled(!lock && overlayOn);
  overlayShapeControl.setEnabled(!lock && bubble);
  overlayCornerControl.setEnabled(!lock && bubble);
  overlaySizeControl.setEnabled(!lock && bubble);
  const int o = overlaySourceControl.getSelectedIndex();
  overlayDetail.setEnabled(!lock && (o == 2 || (o == 1 && !cameraMain)));
  visPositionControl.setEnabled(!lock && q.visStyle != 0 && q.visStyle != 3);
  visSwatches.setEnabled(!lock && q.visStyle != 0);
  overlayEditor.setReadOnly(lock);
  overlayEditor.setAlpha(lock ? 0.5f : 1.0f);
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

  g.setColour(colours::line);
  g.fillRect(leftPanel.getX(), outputHeaderArea.getY() - 10, leftPanel.getWidth(), 1);
  for (int y : rowRules)
    g.fillRect(rightPanel.getX(), y, rightPanel.getWidth(), 1);
  g.fillRect(rightPanel.getX(), tabsArea.getY() - 1, rightPanel.getWidth(), 1);

  // ── Left panel text
  g.setColour(colours::accent);
  g.setFont(fonts::label(22.0f));
  g.drawText("LIVE PREVIEW", previewHeaderArea, juce::Justification::centredLeft);
  g.setColour(colours::inkSoft);
  g.setFont(fonts::italic(12.0f));
  g.drawText(!processorRef.getFramingFill()
                 ? juce::String("Fit: the whole source is recorded, with bars.")
             : processorRef.getFollowMouse()
                 ? juce::String("Follow: the box glides after your mouse. Corner or scroll sets the zoom.")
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
    g.drawText(juce::String(w) + juce::String::fromUTF8(" × ") + juce::String(h), r.removeFromTop(40),
               juce::Justification::centredLeft);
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
    g.drawFittedText(statusText, statusArea, juce::Justification::topLeft, 6);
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
  g.drawFittedText(hintText, recHintArea, juce::Justification::centred, 2);
  g.setColour(juce::Colours::white.withAlpha(0.3f));
  g.fillRect(bandArea.getX() + 22, recHintArea.getBottom() + 10, bandArea.getWidth() - 44, 1);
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
    juce::String left = juce::String("DawCast  |  ") + kVersion + "  |  " +
                        juce::String(processorRef.getCurrentSampleRate() / 1000.0, 1) + " kHz";
    if (processorRef.getHostBpm() > 0)
      left << "  |  " << juce::roundToInt(processorRef.getHostBpm()) << " BPM";
    left << "  |  master bus, no virtual audio device";
    g.drawText(left, r, juce::Justification::centredLeft);

    const bool rec = processorRef.isRecording();
    const bool ready = processorRef.isRecorderReady();
    const juce::String state = processorRef.isStopping()          ? "FINISHING"
                               : processorRef.isReplayBuffering() ? "BUFFERING"
                               : rec                              ? "REC"
                               : ready                            ? "READY"
                                                                  : "STARTING";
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
    livePreview.setBounds(r.removeFromTop(250));
    r.removeFromTop(6);
    previewHintArea = r.removeFromTop(16);
    r.removeFromTop(20);
    outputHeaderArea = r.removeFromTop(28);
    r.removeFromTop(6);
    auto bottom = r.withTrimmedBottom(14);
    outputPreview.setBounds(bottom.removeFromLeft(136));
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
    recHintArea = r.removeFromTop(30);
    r.removeFromTop(26);
    meterLabelArea = r.removeFromBottom(20);
    r.removeFromBottom(6);
    levelMeter.setBounds(r.withSizeKeepingCentre(40, r.getHeight() - 8));
  }

  // ── Right panel: tabs at the bottom, rows of the current page above
  rowLabels.clear();
  rowRules.clear();
  auto right = rightPanel.reduced(kPad, 0);
  tabsArea = right.removeFromBottom(kTabsH);
  pageTabs.setBounds(tabsArea.withSizeKeepingCentre(tabsArea.getWidth(), 30));
  right.removeFromTop(4);

  auto row = [&](const juce::String &label, int height) {
    auto rr = right.removeFromTop(height);
    rowLabels.add({label, rr.removeFromLeft(kLabelW).withHeight(36)});
    rowRules.add(rr.getBottom());
    return rr;
  };
  auto centreRow = [](juce::Rectangle<int> rr, int h) { return rr.withSizeKeepingCentre(rr.getWidth(), h); };
  auto lines = [](juce::Rectangle<int> rr) { return rr.reduced(0, 8); };

  if (page == kRecordPage) {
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
      auto rr = lines(row("SOURCE", 68));
      captureControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(4);
      sourceDetail.setBounds(rr);
    }
    followDawTag.setBounds(centreRow(row("AUTO", 46), 28));
    replayControl.setBounds(centreRow(row("REPLAY", 46), 28));
    bestPartControl.setBounds(centreRow(row("BEST PART", 46), 28));
    {
      auto rr = centreRow(row("SAVE", 46), 30);
      codecControl.setBounds(rr.removeFromLeft(132));
      rr.removeFromLeft(8);
      folderButton.setBounds(rr);
    }
  } else if (page == kLayersPage) {
    {
      auto rr = lines(row("OVERLAY", 140));
      overlaySourceControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(6);
      auto l2 = rr.removeFromTop(28);
      overlayLayoutControl.setBounds(l2.removeFromLeft(l2.getWidth() / 2 - 4));
      l2.removeFromLeft(8);
      overlayShapeControl.setBounds(l2);
      rr.removeFromTop(6);
      auto l3 = rr.removeFromTop(28);
      overlaySizeControl.setBounds(l3.removeFromRight(96));
      l3.removeFromRight(8);
      overlayCornerControl.setBounds(l3);
      rr.removeFromTop(2);
      overlayDetail.setBounds(rr);
    }
    {
      auto rr = lines(row("VISUAL", 108));
      visStyleControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(6);
      visPositionControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(4);
      visSwatches.setBounds(rr);
    }
    punchControl.setBounds(centreRow(row("PUNCH", 46), 28));
    {
      auto rr = centreRow(row("BADGES", 46), 30);
      bpmTag.setBounds(rr.removeFromLeft(64));
      rr.removeFromLeft(8);
      badgeEditor.setBounds(rr);
    }
    {
      auto rr = lines(row("MARK", 82));
      auto l1 = rr.removeFromTop(30);
      logoButton.setBounds(l1.removeFromRight(80));
      l1.removeFromRight(8);
      watermarkEditor.setBounds(l1);
      rr.removeFromTop(6);
      watermarkCornerControl.setBounds(rr.removeFromTop(28));
    }
  } else {
    overlayEditor.setBounds(row("TEXT", 66).reduced(0, 7));
    {
      auto rr = centreRow(row("FONT", 46), 30);
      styleButton.setBounds(rr.removeFromRight(86));
      rr.removeFromRight(8);
      fontSelector.setBounds(rr);
    }
    placeControl.setBounds(centreRow(row("PLACE", 46), 28));
    {
      auto rr = lines(row("TITLE", 84));
      titleEditor.setBounds(rr.removeFromTop(30));
      rr.removeFromTop(6);
      titleSecondsControl.setBounds(rr.removeFromTop(28));
    }
    fadeControl.setBounds(centreRow(row("FADE", 46), 28));
  }
}
