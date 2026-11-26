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
    {DawCastProcessor::kLandscapeHD, 16, 9, "16:9", "HD"},
    {DawCastProcessor::kLandscape4K, 16, 9, "16:9", "4K"},
};

constexpr int kWidth = 380;
constexpr int kHeight = 766;
constexpr int kMargin = 20;
} // namespace

DawCastEditor::DawCastEditor(DawCastProcessor &p)
    : AudioProcessorEditor(&p), processorRef(p) {
  setLookAndFeel(&lookAndFeel);

  addAndMakeVisible(statusChip);
  addAndMakeVisible(framePreview);

  // ─── Record / stop ───────────────────────────────────────────
  recordButton.onClick = [this] { toggleRecording(); };
  addAndMakeVisible(recordButton);

  // ─── Format tiles ────────────────────────────────────────────
  addAndMakeVisible(formatLabel);
  for (const auto &f : kFormats) {
    auto *tile = formatTiles.add(
        new FormatTile(f.aspectW, f.aspectH, f.title, f.subtitle));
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

  framingControl.setSelectedIndex(processorRef.getFramingFill() ? 0 : 1);
  framingControl.onChange = [this](int i) {
    processorRef.setFramingFill(i == 0);
    refreshPreview();
  };
  addAndMakeVisible(framingControl);

  // ─── Capture mode ────────────────────────────────────────────
  addAndMakeVisible(captureLabel);
  {
    const juce::String mode = processorRef.getCaptureMode();
    captureControl.setSelectedIndex(mode == "application" ? 1
                                    : mode == "region"    ? 2
                                                          : 0);
  }
  captureControl.onChange = [this](int i) {
    processorRef.setCaptureMode(i == 1   ? "application"
                                : i == 2 ? "region"
                                         : "display");
  };
  addAndMakeVisible(captureControl);

  // ─── Text overlay ────────────────────────────────────────────
  addAndMakeVisible(textLabel);
  overlayEditor.setMultiLine(true, true);
  overlayEditor.setReturnKeyStartsNewLine(true);
  overlayEditor.setScrollbarsShown(false);
  overlayEditor.setFont(fonts::sans(14.0f));
  overlayEditor.setIndents(12, 10);
  overlayEditor.setTextToShowWhenEmpty("Add a title or caption", colours::textMuted);
  overlayEditor.setText(processorRef.getOverlayText(), juce::dontSendNotification);
  overlayEditor.onTextChange = [this] {
    processorRef.setOverlayText(overlayEditor.getText());
    refreshPreview();
  };
  addAndMakeVisible(overlayEditor);

  {
    const juce::String pos = processorRef.getOverlayPosition();
    overlayPositionControl.setSelectedIndex(pos == "center"   ? 1
                                            : pos == "bottom" ? 2
                                                              : 0);
  }
  overlayPositionControl.onChange = [this](int i) {
    processorRef.setOverlayPosition(i == 1   ? "center"
                                    : i == 2 ? "bottom"
                                             : "top");
    refreshPreview();
  };
  addAndMakeVisible(overlayPositionControl);

  overlaySizeControl.setSelectedIndex(processorRef.getOverlaySize() - 1);
  overlaySizeControl.onChange = [this](int i) {
    processorRef.setOverlaySize(i + 1);
    refreshPreview();
  };
  addAndMakeVisible(overlaySizeControl);

  // ─── Export ──────────────────────────────────────────────────
  addAndMakeVisible(exportLabel);
  codecControl.setSelectedIndex(processorRef.getUseProRes() ? 1 : 0);
  codecControl.onChange = [this](int i) {
    processorRef.setUseProRes(i == 1);
    refreshPreview();
  };
  addAndMakeVisible(codecControl);

  folderButton.setLeadingIcon(true);
  folderButton.onClick = [this] { showFolderMenu(); };
  updateFolderButton();
  addAndMakeVisible(folderButton);

  addAndMakeVisible(projectLabel);
  projectControl.setSelectedIndex(processorRef.getProjectExport());
  projectControl.onChange = [this](int i) { processorRef.setProjectExport(i); };
  projectControl.setTooltip(
      "After each take, save a timeline next to the video: "
      ".fcpxml for DaVinci Resolve (File > Import > Timeline), "
      "_Premiere.xml for Premiere Pro (File > Import).");
  addAndMakeVisible(projectControl);

  refreshPreview();
  timerCallback();
  startTimer(200);
  setSize(kWidth, kHeight);
}

DawCastEditor::~DawCastEditor() {
  stopTimer();
  setLookAndFeel(nullptr);
}

// ─── Behaviour ───────────────────────────────────────────────────

void DawCastEditor::toggleRecording() {
  if (processorRef.isRecording()) {
    processorRef.stopRecording();
    return;
  }
  IPCClient::StartParams params;
  params.sampleRate = processorRef.getCurrentSampleRate();
  params.captureMode = processorRef.getCaptureMode();
  if (params.captureMode == "application")
    params.applicationBundleId = DawCastProcessor::getHostBundleID();
  processorRef.startRecording(params);
}

void DawCastEditor::refreshPreview() {
  int w = 1920, h = 1080;
  DawCastProcessor::presetDimensions(processorRef.getFormatPreset(), w, h);
  framePreview.setFormat(w, h);
  framePreview.setFill(processorRef.getFramingFill());
  framePreview.setCaption(processorRef.getOverlayText(),
                          processorRef.getOverlayPosition(),
                          processorRef.getOverlaySize());
  repaint(metaArea);
}

void DawCastEditor::showFolderMenu() {
  const juce::String current = processorRef.getOutputPath();
  juce::PopupMenu menu;
  const char *names[] = {"Movies", "Desktop", "Downloads"};
  for (int i = 1; i <= 3; ++i)
    menu.addItem(i, names[i - 1], true,
                 current == pathForPreset(i).getFullPathName());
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
      juce::File::getSpecialLocation(juce::File::userHomeDirectory)
          .getFullPathName();
  folderButton.setButtonText(path.startsWith(home)
                                 ? "~" + path.substring(home.length())
                                 : path);
  folderButton.setTooltip(path);
}

void DawCastEditor::timerCallback() {
  const bool rec = processorRef.isRecording();
  const bool ready = processorRef.isRecorderReady();
  const bool connected = processorRef.getIPCClient().isConnected();

  using State = StatusChip::State;
  statusChip.setState(rec     ? State::Recording
                      : ready ? State::Ready
                      : connected ? State::Starting
                                  : State::Offline);
  recordButton.setRecording(rec);
  recordButton.setEnabled(rec || ready);

  const juce::int64 startMs = processorRef.getRecordingStartTime();
  const juce::String newTime =
      (rec && startMs > 0)
          ? formatElapsed(juce::Time::currentTimeMillis() - startMs)
          : "00:00:00";
  juce::String newHint = rec     ? "Recording. Tap to stop."
                         : ready ? "Tap to record"
                                 : "Waiting for recorder...";
  if (newTime != timeText || newHint != hintText) {
    timeText = newTime;
    hintText = newHint;
    repaint(timeArea.getUnion(hintArea));
  }

  // Settings are locked while a take is running.
  for (auto *t : formatTiles)
    t->setEnabled(!rec);
  framingControl.setEnabled(!rec);
  captureControl.setEnabled(!rec);
  overlayEditor.setReadOnly(rec);
  overlayEditor.setAlpha(rec ? 0.5f : 1.0f);
  overlayPositionControl.setEnabled(!rec);
  overlaySizeControl.setEnabled(!rec);
  codecControl.setEnabled(!rec);
  folderButton.setEnabled(!rec);
  projectControl.setEnabled(!rec);
}

juce::String DawCastEditor::formatElapsed(juce::int64 elapsedMs) noexcept {
  const auto totalSec = (int)(elapsedMs / 1000);
  return juce::String::formatted("%02d:%02d:%02d", totalSec / 3600,
                                 (totalSec % 3600) / 60, totalSec % 60);
}

juce::File DawCastEditor::pathForPreset(int id) noexcept {
  switch (id) {
  case 2:
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
        .getChildFile("DawCast");
  case 3:
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Downloads/DawCast");
  default:
    return juce::File::getSpecialLocation(juce::File::userMoviesDirectory)
        .getChildFile("DawCast");
  }
}

// ─── Painting + layout ───────────────────────────────────────────

void DawCastEditor::paint(juce::Graphics &g) {
  g.fillAll(colours::background);

  // Wordmark: gradient mark + mono name
  {
    auto r = wordmarkArea.toFloat();
    const auto mark = r.removeFromLeft(18.0f).withSizeKeepingCentre(16.0f, 16.0f);
    g.setGradientFill(brandGradient(mark));
    g.fillRoundedRectangle(mark, 4.5f);
    g.setColour(colours::background);
    g.fillEllipse(mark.withSizeKeepingCentre(6.0f, 6.0f));
    r.removeFromLeft(8.0f);
    g.setColour(colours::textPrimary);
    g.setFont(fonts::mono(17.0f, true));
    g.drawText("DawCast", r.toNearestInt(), juce::Justification::centredLeft);
  }

  // Timecode
  g.setColour(colours::textPrimary);
  g.setFont(fonts::mono(34.0f));
  g.drawText(timeText, timeArea, juce::Justification::centredLeft);

  // Output info
  {
    int w = 1920, h = 1080;
    DawCastProcessor::presetDimensions(processorRef.getFormatPreset(), w, h);
    const juce::String meta = juce::String(w) + juce::String::fromUTF8(" × ") +
                              juce::String(h) + juce::String::fromUTF8(" · 60 fps · ") +
                              (processorRef.getUseProRes() ? "ProRes" : "H.264");
    g.setColour(colours::textSecondary);
    g.setFont(fonts::sans(12.0f));
    g.drawText(meta, metaArea, juce::Justification::centredLeft);
  }

  // Hint next to the record button
  g.setColour(processorRef.isRecording() ? colours::textPrimary
                                         : colours::textSecondary);
  g.setFont(fonts::sans(12.5f, processorRef.isRecording()));
  g.drawFittedText(hintText, hintArea, juce::Justification::centredLeft, 2);

  // Footer
  g.setColour(colours::textMuted);
  g.setFont(fonts::sans(11.0f));
  g.drawText(juce::String(processorRef.getCurrentSampleRate() / 1000.0, 1) +
                 juce::String::fromUTF8(" kHz · master bus · no virtual audio device"),
             footerArea, juce::Justification::centred);
}

void DawCastEditor::resized() {
  auto area = getLocalBounds().reduced(kMargin);

  // Header
  auto header = area.removeFromTop(28);
  statusChip.setBounds(header.removeFromRight(82).withSizeKeepingCentre(82, 26));
  wordmarkArea = header;
  area.removeFromTop(16);

  // Hero: preview | timecode + record
  auto hero = area.removeFromTop(152);
  framePreview.setBounds(hero.removeFromLeft(100));
  hero.removeFromLeft(18);
  timeArea = hero.removeFromTop(42);
  metaArea = hero.removeFromTop(18);
  hero.removeFromTop(14);
  auto recRow = hero.removeFromTop(76);
  recordButton.setBounds(recRow.removeFromLeft(76));
  recRow.removeFromLeft(12);
  hintArea = recRow;
  area.removeFromTop(18);

  // Format
  formatLabel.setBounds(area.removeFromTop(14));
  area.removeFromTop(8);
  {
    auto row = area.removeFromTop(66);
    const int gap = 6;
    const int n = formatTiles.size();
    const int tileW = (row.getWidth() - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
      formatTiles[i]->setBounds(row.removeFromLeft(tileW));
      row.removeFromLeft(gap);
    }
  }
  area.removeFromTop(10);
  framingControl.setBounds(area.removeFromTop(32));
  area.removeFromTop(18);

  // Capture
  captureLabel.setBounds(area.removeFromTop(14));
  area.removeFromTop(8);
  captureControl.setBounds(area.removeFromTop(32));
  area.removeFromTop(18);

  // Text overlay
  textLabel.setBounds(area.removeFromTop(14));
  area.removeFromTop(8);
  overlayEditor.setBounds(area.removeFromTop(56));
  area.removeFromTop(8);
  {
    auto row = area.removeFromTop(32);
    overlaySizeControl.setBounds(row.removeFromRight(110));
    row.removeFromRight(8);
    overlayPositionControl.setBounds(row);
  }
  area.removeFromTop(18);

  // Export
  exportLabel.setBounds(area.removeFromTop(14));
  area.removeFromTop(8);
  {
    auto row = area.removeFromTop(32);
    codecControl.setBounds(row.removeFromLeft(130));
    row.removeFromLeft(8);
    folderButton.setBounds(row);
  }
  area.removeFromTop(18);

  // Editor project
  projectLabel.setBounds(area.removeFromTop(14));
  area.removeFromTop(8);
  projectControl.setBounds(area.removeFromTop(32));

  area.removeFromTop(14);
  footerArea = area.removeFromTop(16);
}
