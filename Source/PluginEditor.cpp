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

constexpr int kWidth = 780;
constexpr int kHeight = 576;
constexpr int kMargin = 20;
constexpr int kLeftWidth = 400;
constexpr int kGutter = 24;
const juce::Colour kErrorColour{0xfff2c94c};
} // namespace

DawCastEditor::DawCastEditor(DawCastProcessor &p)
    : AudioProcessorEditor(&p), processorRef(p) {
  setLookAndFeel(&lookAndFeel);

  // ─── Left: status, live preview, output, record, meter ─────
  addAndMakeVisible(statusChip);

  livePreview.setCrop({processorRef.getCropCentreX(),
                       processorRef.getCropCentreY(),
                       processorRef.getCropZoom()});
  livePreview.onCropChanged = [this](const dawcast::CropBox &b) {
    processorRef.setCrop(b.centreX, b.centreY, b.zoom);
    refreshPreview();
  };
  addAndMakeVisible(livePreview);
  addAndMakeVisible(outputPreview);

  recordButton.onClick = [this] { toggleRecording(); };
  addAndMakeVisible(recordButton);
  addAndMakeVisible(levelMeter);

  showTakeLink.onClick = [this] {
    const auto take = processorRef.getLastTake();
    if (take.existsAsFile())
      take.revealToUser();
  };
  addChildComponent(showTakeLink);

  // ─── Right: format ───────────────────────────────────────────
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

  // ─── Capture ─────────────────────────────────────────────────
  addAndMakeVisible(captureLabel);
  if (processorRef.getCaptureMode() == "region") // older sessions
    processorRef.setCaptureMode("display");
  captureControl.setSelectedIndex(
      processorRef.getCaptureMode() == "application" ? 1 : 0);
  captureControl.onChange = [this](int i) {
    processorRef.setCaptureMode(i == 1 ? "application" : "display");
    lastPreviewSerial = -1;
    livePreview.setFrame({});
    processorRef.setPreviewWanted(true); // restart preview for the new source
  };
  addAndMakeVisible(captureControl);

  // ─── Text overlay ────────────────────────────────────────────
  addAndMakeVisible(textLabel);
  overlayEditor.setMultiLine(true, true);
  overlayEditor.setReturnKeyStartsNewLine(true);
  overlayEditor.setScrollbarsShown(false);
  overlayEditor.setFont(fonts::sans(14.0f));
  overlayEditor.setIndents(12, 9);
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
    repaint(metaArea);
  };
  addAndMakeVisible(codecControl);

  folderButton.setLeadingIcon(true);
  folderButton.onClick = [this] { showFolderMenu(); };
  updateFolderButton();
  addAndMakeVisible(folderButton);

  addAndMakeVisible(projectLabel);
  resolveChip.setToggleState(processorRef.getExportResolve(), juce::dontSendNotification);
  resolveChip.onClick = [this] {
    processorRef.setExportResolve(resolveChip.getToggleState());
  };
  resolveChip.setTooltip("After each take, also save a .fcpxml timeline. In "
                         "Resolve: File > Import > Timeline.");
  addAndMakeVisible(resolveChip);
  premiereChip.setToggleState(processorRef.getExportPremiere(), juce::dontSendNotification);
  premiereChip.onClick = [this] {
    processorRef.setExportPremiere(premiereChip.getToggleState());
  };
  premiereChip.setTooltip("After each take, also save a _Premiere.xml "
                          "sequence. In Premiere: File > Import.");
  addAndMakeVisible(premiereChip);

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
  const bool fill = processorRef.getFramingFill();
  const dawcast::CropBox box{processorRef.getCropCentreX(),
                             processorRef.getCropCentreY(),
                             processorRef.getCropZoom()};
  livePreview.setFormat(w, h);
  livePreview.setFill(fill);
  livePreview.setCrop(box);
  outputPreview.setFormat(w, h);
  outputPreview.setFill(fill);
  outputPreview.setCaption(processorRef.getOverlayText(),
                           processorRef.getOverlayPosition(),
                           processorRef.getOverlaySize());
  int serial = 0;
  outputPreview.setSource(processorRef.getPreviewFrame(serial), box);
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
  // 30 Hz: meter + preview frames. Everything else ~6 Hz.
  levelMeter.pushLevels(processorRef.takePeakLevel(0),
                        processorRef.takePeakLevel(1));

  int serial = 0;
  const juce::Image frame = processorRef.getPreviewFrame(serial);
  if (serial != lastPreviewSerial) {
    lastPreviewSerial = serial;
    livePreview.setFrame(frame);
    outputPreview.setSource(frame, livePreview.getCrop());
  }

  if (++tick % 5 == 0)
    slowUpdate();
}

void DawCastEditor::slowUpdate() {
  const bool rec = processorRef.isRecording();
  const bool ready = processorRef.isRecorderReady();
  const bool connected = processorRef.getIPCClient().isConnected();

  using State = StatusChip::State;
  statusChip.setState(rec         ? State::Recording
                      : ready     ? State::Ready
                      : connected ? State::Starting
                                  : State::Offline);
  recordButton.setRecording(rec);
  recordButton.setEnabled(rec || ready);

  const juce::String previewMsg = processorRef.getPreviewMessage();
  livePreview.setMessage(previewMsg.isNotEmpty() ? previewMsg
                         : connected ? juce::String("Starting the screen preview...")
                                     : juce::String("Starting the recorder..."));
  livePreview.setLocked(rec);

  const juce::int64 startMs = processorRef.getRecordingStartTime();
  const juce::String newTime =
      (rec && startMs > 0)
          ? formatElapsed(juce::Time::currentTimeMillis() - startMs)
          : "00:00:00";
  const juce::String newHint = rec     ? "Recording. Tap to stop."
                               : ready ? "Tap to record"
                                       : "Waiting for recorder...";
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
  resolveChip.setEnabled(!rec);
  premiereChip.setEnabled(!rec);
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

  // Column divider
  g.setColour(colours::border.withAlpha(0.6f));
  g.fillRect(kMargin + kLeftWidth + kGutter / 2, kMargin, 1,
             getHeight() - 2 * kMargin);

  // Wordmark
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

  g.setColour(colours::textMuted);
  g.setFont(fonts::sans(11.0f));
  g.drawText(processorRef.getFramingFill()
                 ? juce::String("Drag the box to frame. Drag a corner or scroll to resize. Double-click to reset.")
                 : juce::String("Fit: the whole capture is recorded, with bars."),
             previewHintArea, juce::Justification::centredLeft, true);

  // Timecode
  g.setColour(colours::textPrimary);
  g.setFont(fonts::mono(30.0f));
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

  g.setColour(processorRef.isRecording() ? colours::textPrimary
                                         : colours::textSecondary);
  g.setFont(fonts::sans(12.5f, processorRef.isRecording()));
  g.drawFittedText(hintText, hintArea, juce::Justification::centredLeft, 2);

  g.setColour(colours::textSecondary);
  g.setFont(fonts::eyebrow());
  g.drawText(juce::String::fromUTF8("MASTER IN · ") +
                 juce::String(processorRef.getCurrentSampleRate() / 1000.0, 1) + " kHz",
             meterLabelArea, juce::Justification::centredLeft);

  // Status line (errors / saved take)
  if (statusText.isNotEmpty()) {
    g.setColour(statusIsError ? kErrorColour : colours::textSecondary);
    g.setFont(fonts::sans(12.0f, statusIsError));
    auto r = statusArea;
    if (showTakeLink.isVisible())
      r.removeFromRight(showTakeLink.getWidth() + 8);
    g.drawFittedText(statusText, r, juce::Justification::centredLeft, 3);
  }

  g.setColour(colours::textMuted);
  g.setFont(fonts::sans(11.0f));
  g.drawText("Audio comes straight from this track. No virtual audio device needed.",
             footerArea, juce::Justification::centredLeft, true);
}

void DawCastEditor::resized() {
  auto all = getLocalBounds().reduced(kMargin);
  auto left = all.removeFromLeft(kLeftWidth);
  all.removeFromLeft(kGutter);
  auto right = all;

  // ── Left column ──────────────────────────────────────────────
  {
    auto header = left.removeFromTop(28);
    statusChip.setBounds(header.removeFromRight(82).withSizeKeepingCentre(82, 26));
    wordmarkArea = header;
  }
  left.removeFromTop(12);
  livePreview.setBounds(left.removeFromTop(226));
  left.removeFromTop(4);
  previewHintArea = left.removeFromTop(16);
  left.removeFromTop(12);

  {
    auto row = left.removeFromTop(184);
    outputPreview.setBounds(row.removeFromLeft(104));
    row.removeFromLeft(18);
    timeArea = row.removeFromTop(38);
    metaArea = row.removeFromTop(18);
    row.removeFromTop(12);
    auto recRow = row.removeFromTop(68);
    recordButton.setBounds(recRow.removeFromLeft(68));
    recRow.removeFromLeft(12);
    hintArea = recRow;
    row.removeFromTop(14);
    meterLabelArea = row.removeFromTop(14);
    row.removeFromTop(6);
    levelMeter.setBounds(row.removeFromTop(13));
  }
  left.removeFromTop(10);
  statusArea = left.removeFromTop(40);
  showTakeLink.setBounds(statusArea.withLeft(statusArea.getRight() - 104)
                             .withSizeKeepingCentre(104, 20)
                             .withX(statusArea.getRight() - 104));

  // ── Right column ─────────────────────────────────────────────
  formatLabel.setBounds(right.removeFromTop(14));
  right.removeFromTop(8);
  {
    auto row = right.removeFromTop(66);
    const int gap = 6;
    const int n = formatTiles.size();
    const int tileW = (row.getWidth() - gap * (n - 1)) / n;
    for (int i = 0; i < n; ++i) {
      formatTiles[i]->setBounds(row.removeFromLeft(tileW));
      row.removeFromLeft(gap);
    }
  }
  right.removeFromTop(10);
  framingControl.setBounds(right.removeFromTop(32));
  right.removeFromTop(18);

  captureLabel.setBounds(right.removeFromTop(14));
  right.removeFromTop(8);
  captureControl.setBounds(right.removeFromTop(32));
  right.removeFromTop(18);

  textLabel.setBounds(right.removeFromTop(14));
  right.removeFromTop(8);
  overlayEditor.setBounds(right.removeFromTop(52));
  right.removeFromTop(8);
  {
    auto row = right.removeFromTop(32);
    overlaySizeControl.setBounds(row.removeFromRight(104));
    row.removeFromRight(8);
    overlayPositionControl.setBounds(row);
  }
  right.removeFromTop(18);

  exportLabel.setBounds(right.removeFromTop(14));
  right.removeFromTop(8);
  {
    auto row = right.removeFromTop(32);
    codecControl.setBounds(row.removeFromLeft(124));
    row.removeFromLeft(8);
    folderButton.setBounds(row);
  }
  right.removeFromTop(18);

  projectLabel.setBounds(right.removeFromTop(14));
  right.removeFromTop(8);
  {
    auto row = right.removeFromTop(32);
    const int half = (row.getWidth() - 8) / 2;
    resolveChip.setBounds(row.removeFromLeft(half));
    row.removeFromLeft(8);
    premiereChip.setBounds(row);
  }
  right.removeFromTop(14);
  footerArea = right.removeFromTop(16);
}
