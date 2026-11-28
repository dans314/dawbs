#include "PluginEditor.h"
#include "ExportOptions.h"
#include "UI/LogoData.h"
#include "Presets.h"
#include "UserPrefs.h"
#include "Version.h"

using namespace dawcast::ui;

namespace {
struct FormatInfo {
  int presetId, aspectW, aspectH;
  const char *title, *subtitle;
};
constexpr FormatInfo kFormats[] = {
    {DawCastProcessor::kVertical, 9, 16, "9:16", "Vertical"},
    {DawCastProcessor::kPortrait, 4, 5, "4:5", "Feed"},
    {DawCastProcessor::kSquare, 1, 1, "1:1", "Square"},
    {DawCastProcessor::kLandscape, 16, 9, "16:9", "YouTube"},
};
constexpr int kQualities[] = {720, 1080, 1440, 2160};
constexpr double kTrimOptions[] = {0.0, 2.0, 5.0, 10.0};
constexpr double kFadeOptions[] = {0.0, 0.5, 1.0, 2.0};
constexpr int kCountdowns[] = {0, 3, 5, 10};

constexpr int kW = DawCastEditor::kBaseW;
constexpr int kH = DawCastEditor::kBaseH;
constexpr int kFooterH = 34;
constexpr int kLeftW = 432;
constexpr int kBandW = 138;
constexpr int kPad = 16;
constexpr int kLabelW = 92;
constexpr int kTabsH = 46;
const char *kVersion = DAWBS_VERSION; // Version.h

int captureIndexFor(const juce::String &mode) {
  // Screen first (it's the default), then DAW, Window, Camera.
  return mode == "application" ? 1 : mode == "window" ? 2 : mode == "camera" ? 3 : 0;
}
const char *captureModeFor(int index) {
  return index == 1 ? "application" : index == 2 ? "window" : index == 3 ? "camera" : "display";
}
int overlayIndexFor(const juce::String &src) {
  return src == "camera" ? 1 : src == "image" ? 2 : src == "video" ? 3 : 0;
}
template <size_t N> int indexOf(const double (&opts)[N], double v) {
  for (size_t i = 0; i < N; ++i)
    if (std::abs(opts[i] - v) < 1e-6)
      return (int)i;
  return 0;
}
juce::String bitrateText(const dawcast::QuickEdits &q, int w, int h) {
  const double mbps = dawcast::videoBitrate(q.codec, q.sizeMode, w, h, q.fps) / 1.0e6;
  return (mbps < 10.0 ? juce::String(mbps, 1) : juce::String(juce::roundToInt(mbps))) + " MBPS";
}
juce::String sizeText(const dawcast::QuickEdits &q, int w, int h) {
  const double mb = dawcast::megabytesPerMinute(q.codec, q.sizeMode, w, h, q.fps);
  return "about " + (mb >= 1000.0 ? juce::String(mb / 1000.0, 1) + " GB" : juce::String(juce::roundToInt(mb)) + " MB") +
         " per minute";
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

// ─── Pop-out preview window ──────────────────────────────────────
// Bigger copies of both previews for easier framing. The live view's box is
// fully editable; everything stays in sync with the plugin window.
struct DawCastEditor::PreviewWindow : public juce::DocumentWindow {
  struct Body : juce::Component {
    LivePreview live;
    FramePreview out;
    ToggleTag guides{"SHOW APP UI"};
    TextLink closeLink{juce::String::fromUTF8("\xc3\x97 CLOSE")};
    /** How much of the window the OUTPUT gets (remembered): a third, half, two thirds. */
    dawcast::ui::SegmentedControl outSize{{"S", "M", "L"}};
    Body() {
      addAndMakeVisible(live);
      addAndMakeVisible(out);
      addAndMakeVisible(guides);
      addAndMakeVisible(closeLink);
      addAndMakeVisible(outSize);
      guides.setToggleState(true, juce::dontSendNotification);
      guides.onClick = [this] { out.setShowGuides(guides.getToggleState()); };
      outSize.setSelectedIndex(juce::jlimit(0, 2, dawcast::userPrefs().getIntValue("popoutOutputSize", 1)));
      outSize.setTooltip("Output size in this window: S, M or L. L gives the output two thirds of the window.");
      outSize.onChange = [this](int i) {
        dawcast::userPrefs().setValue("popoutOutputSize", i);
        dawcast::userPrefs().saveIfNeeded();
        resized();
      };
    }
    void paint(juce::Graphics &g) override {
      g.fillAll(colours::paper);
      g.setColour(colours::accent);
      g.setFont(fonts::label(20.0f));
      g.drawText("LIVE PREVIEW", 16, 8, 300, 28, juce::Justification::centredLeft);
      g.drawText("OUTPUT", live.getRight() + 16, 8, 200, 28, juce::Justification::centredLeft);
      g.setColour(colours::inkMuted);
      g.setFont(fonts::label(15.0f));
      g.drawText("SIZE", outSize.getX() - 44, outSize.getY(), 40, outSize.getHeight(), juce::Justification::centredRight);
    }
    void resized() override {
      auto r = getLocalBounds().reduced(16);
      closeLink.setBounds(r.getRight() - 90, r.getY(), 90, 26);
      outSize.setBounds(closeLink.getX() - 16 - 120, r.getY(), 120, 26);
      r.removeFromTop(30);
      static const float share[] = {1.0f / 3.0f, 0.5f, 2.0f / 3.0f};
      const float f = share[juce::jlimit(0, 2, outSize.getSelectedIndex())];
      auto right = r.removeFromRight(juce::jmax(220, juce::roundToInt(r.getWidth() * f)));
      guides.setBounds(right.removeFromBottom(28).withSizeKeepingCentre(140, 28));
      out.setBounds(right.withTrimmedBottom(8));
      r.removeFromRight(16);
      live.setBounds(r);
      repaint();
    }
  };

  explicit PreviewWindow(std::function<void()> onClose)
      : juce::DocumentWindow("DawBS Preview", colours::paper, juce::DocumentWindow::allButtons),
        closed(std::move(onClose)) {
    setUsingNativeTitleBar(true); // standard macOS close / minimise / zoom buttons
    body.closeLink.onClick = [this] { closeButtonPressed(); };
    setContentNonOwned(&body, false);
    setResizable(true, true);
    setResizeLimits(700, 420, 3000, 2000);
    if (const auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
      // Tall outputs (9:16) need height more than width: open as tall as the screen allows.
      centreWithSize(juce::jmin(1280, d->userArea.getWidth() - 40), juce::jlimit(680, 1000, d->userArea.getHeight() - 60));
    else
      setSize(1180, 680); // no screen info (never on a Mac, but never crash on it)
    setVisible(true);
  }
  void closeButtonPressed() override {
    if (closed)
      closed();
  }
  Body body;
  std::function<void()> closed;
};

namespace {
using dawcast::userPrefs; // skin + saved marks follow you across projects
juce::String skinLabel() {
  return juce::String("SKIN: ") + juce::String(dawcast::ui::skins()[(size_t)dawcast::ui::currentSkin()].name)
                                       .upToFirstOccurrenceOf(" (", false, false)
                                       .toUpperCase() +
         (dawcast::ui::currentDark() ? " DARK" : "") + juce::String::fromUTF8(" \xe2\x96\xbe");
}
} // namespace

DawCastEditor::DawCastEditor(DawCastProcessor &p)
    : AudioProcessorEditor(&p), processorRef(p) {
  p.editorsOpen.fetch_add(1);
  // Skin: the user's last choice (DawBS.settings); if that file can't be read,
  // the one saved with this project; first install: Haint Blue, light.
  if (userPrefs().containsKey("skin"))
    dawcast::ui::applySkin(userPrefs().getIntValue("skin", 0), userPrefs().getBoolValue("dark", false));
  else
    dawcast::ui::applySkin(juce::jmax(0, p.getSkin()), p.getSkinDark());
  lookAndFeel.refreshColours();
  setLookAndFeel(&lookAndFeel);
  content.setLookAndFeel(&lookAndFeel);
  addAndMakeVisible(content);
  const auto quick = processorRef.getQuickEdits();

  // ─── Left: live preview + output ───────────────────────────
  livePreview.setCrop({processorRef.getCropCentreX(), processorRef.getCropCentreY(),
                       processorRef.getCropZoom()});
  livePreview.onCropChanged = [this](const dawcast::CropBox &b) { setCropFromUi(b); };
  content.addAndMakeVisible(livePreview);
  content.addAndMakeVisible(outputPreview);
  wireDrag(outputPreview);
  showTakeLink.onClick = [this] {
    const auto take = processorRef.getLastTake();
    if (take.existsAsFile())
      take.revealToUser();
  };
  content.addChildComponent(showTakeLink);
  popoutLink.setTooltip("Open both previews in a big window you can resize.");
  popoutLink.onClick = [this] { togglePopout(); };
  for (auto *l : {&popoutLink, &recPreviewLink, &showTakeLink})
    l->setFontSize(17.0f); // the preview column reads bigger (v0.6.1)
  content.addAndMakeVisible(popoutLink);

  // ─── Band ─────────────────────────────────────────────────
  recordButton.onClick = [this] { onRecordButton(); };
  content.addAndMakeVisible(recordButton);
  pauseLink.onClick = [this] {
    if (processorRef.isPaused())
      processorRef.resumeRecording();
    else
      processorRef.pauseRecording();
    slowUpdate();
  };
  content.addChildComponent(pauseLink);
  content.addAndMakeVisible(levelMeter);

  sizeLink.setTooltip("Window size");
  sizeLink.onClick = [this] { showSizeMenu(); };
  skinLink.setTooltip("Colour skin, light or dark");
  skinLink.setButtonText(skinLabel());
  skinLink.onClick = [this] { showSkinMenu(); };
  content.addAndMakeVisible(skinLink);
  content.addAndMakeVisible(sizeLink);

  // ─── Tabs ─────────────────────────────────────────────────
  pageTabs.onChange = [this](int i) {
    setPage(i == 0 ? kRecordPage : i == 1 ? kLayersPage : i == 2 ? kExportPage : kExtraPage);
  };
  content.addAndMakeVisible(pageTabs);

  // ═══ RECORD page ═══════════════════════════════════════════
  for (const auto &f : kFormats) {
    auto *tile = formatTiles.add(new FormatTile(f.aspectW, f.aspectH, f.title, f.subtitle));
    tile->setRadioGroupId(1001);
    tile->setToggleState(processorRef.getFormatPreset() == f.presetId, juce::dontSendNotification);
    const int id = f.presetId;
    tile->onClick = [this, id] {
      processorRef.setFormatPreset(id);
      // Keep POST TO matching the shape (e.g. 16:9 -> YouTube, 4:5 -> IG post).
      const int shape = id == DawCastProcessor::kPortrait || id == DawCastProcessor::kSquare ? 1
                        : id == DawCastProcessor::kLandscape                                  ? 2
                                                                                              : 0;
      const int cur = processorRef.getQuickEdits().platform;
      if (dawcast::platformShape(cur) != shape)
        editQuick([shape](dawcast::QuickEdits &q) {
          q.platform = shape == 1 ? dawcast::kIgPost : shape == 2 ? dawcast::kYouTube : dawcast::kUniversal;
        });
      appsControl.setButtonText(platformName(processorRef.getQuickEdits().platform));
      syncFormatButtons();
      refreshPreview();
    };
    content.addChildComponent(tile);
  }
  // FREE: any size, typed in or drawn on the live preview.
  freeTag.setTooltip("Any shape: type the size, or draw the frame on the live preview.");
  freeTag.onClick = [this] {
    processorRef.setFormatPreset(freeTag.getToggleState() ? DawCastProcessor::kFree
                                                          : DawCastProcessor::kVertical);
    syncFormatButtons();
    refreshPreview();
  };
  for (auto *ed : {&freeWEditor, &freeHEditor}) {
    setupField(*ed, "", {});
    ed->setInputRestrictions(4, "0123456789");
    ed->setJustification(juce::Justification::centred);
    ed->onReturnKey = [this] { applyFreeSize(freeWEditor.getText().getIntValue(), freeHEditor.getText().getIntValue()); };
    ed->onFocusLost = ed->onReturnKey;
  }
  freeWEditor.setTooltip("Width in pixels");
  freeHEditor.setTooltip("Height in pixels");
  drawLink.setTooltip("Drag a box on the live preview: that becomes the frame and its shape.");
  drawLink.onClick = [this] {
    livePreview.setDrawMode(!livePreview.isDrawing());
    if (popout != nullptr)
      popout->body.live.setDrawMode(livePreview.isDrawing());
  };
  livePreview.onBoxDrawn = [this](juce::Rectangle<double> r) {
    const auto &f = livePreview.getFrame();
    if (!f.isValid() || r.isEmpty())
      return;
    const double aspect = (r.getWidth() * f.getWidth()) / (r.getHeight() * f.getHeight());
    const int q = processorRef.getQuality();
    int w = aspect >= 1.0 ? juce::roundToInt(q * aspect) : q;
    int h = aspect >= 1.0 ? q : juce::roundToInt(q / aspect);
    if (w > 4096) { h = juce::roundToInt(h * 4096.0 / w); w = 4096; }
    if (h > 4096) { w = juce::roundToInt(w * 4096.0 / h); h = 4096; }
    processorRef.setCustomSize(w, h);
    processorRef.setFormatPreset(DawCastProcessor::kFree);
    processorRef.setFramingFill(true);
    processorRef.setFollowMouse(false);
    framingControl.setSelectedIndex(0);
    // Crop exactly to what was drawn.
    int ow = 0, oh = 0;
    processorRef.getOutputSize(ow, oh);
    const auto full = dawcast::cropRectFor(f.getWidth(), f.getHeight(), ow, oh, {0.5, 0.5, 1.0});
    const double zoom = full.w > 0 ? (r.getWidth() * f.getWidth()) / full.w : 1.0;
    setCropFromUi({r.getCentreX(), r.getCentreY(), zoom});
    syncFormatButtons();
    refreshPreview();
  };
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
    // At full size a 9:16 box already fills the screen's height and can only
    // slide sideways: zoom in so Follow can move up and down too.
    if (i == 1 && processorRef.getCropZoom() > 0.75)
      processorRef.setCrop(processorRef.getCropCentreX(), processorRef.getCropCentreY(), 0.6);
    followSpeedControl.setVisible(page == kRecordPage && i == 1);
    fullFileTag.setVisible(page == kRecordPage && i == 1);
    highlightTag.setVisible(page == kRecordPage && i == 1);
    layoutContent();
    content.repaint();
    refreshPreview();
  };
  for (auto *s : {&cropXSlider, &cropYSlider}) {
    s->setRange(0.0, 1.0, 0.001);
    s->setDoubleClickReturnValue(true, 0.5);
    s->setColour(juce::Slider::trackColourId, colours::accent);
  }
  cropXSlider.setTooltip("Slide the crop left / right. Double-click to centre.");
  cropYSlider.setTooltip("Slide the crop up / down. Double-click to centre.");
  cropXSlider.setValue(processorRef.getCropCentreX(), juce::dontSendNotification);
  cropYSlider.setValue(processorRef.getCropCentreY(), juce::dontSendNotification);
  snapTag.setToggleState(processorRef.getSnapToGrid(), juce::dontSendNotification);
  snapTag.setTooltip("Snap the box to a grid (eighths + thirds of the screen) and zoom in 5% steps.");
  snapTag.onClick = [this] {
    processorRef.setSnapToGrid(snapTag.getToggleState());
    if (snapTag.getToggleState())
      setCropFromUi({processorRef.getCropCentreX(), processorRef.getCropCentreY(),
                     processorRef.getCropZoom()});
    refreshPreview();
  };
  { // real crop sliders: L, R, T, B
    const auto q0 = processorRef.getQuickEdits();
    const float vals[] = {q0.cropL, q0.cropR, q0.cropT, q0.cropB};
    static const char *tips[] = {"Cut away the left edge of the capture.", "Cut away the right edge.",
                                 "Cut away the top (e.g. the DAW's toolbar).", "Cut away the bottom."};
    for (int i = 0; i < 4; ++i) {
      auto &sl = edgeSliders[(size_t)i];
      sl.setSliderStyle(juce::Slider::LinearHorizontal);
      sl.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
      sl.setRange(0.0, 0.45, 0.005);
      sl.setDoubleClickReturnValue(true, 0.0);
      sl.setColour(juce::Slider::trackColourId, colours::accent);
      sl.setValue(vals[i], juce::dontSendNotification);
      sl.setTooltip(juce::String(tips[i]) + " Double-click to reset.");
      sl.onValueChange = [this, i] {
        const float v = (float)edgeSliders[(size_t)i].getValue();
        editQuick([i, v](dawcast::QuickEdits &q) {
          (i == 0 ? q.cropL : i == 1 ? q.cropR : i == 2 ? q.cropT : q.cropB) = v;
        });
        lastPreviewSerial = -1; // re-cut the current frame now
      };
      content.addChildComponent(sl);
    }
  }
  cropXSlider.onValueChange = [this] {
    setCropFromUi({cropXSlider.getValue(), processorRef.getCropCentreY(), processorRef.getCropZoom()});
  };
  cropYSlider.onValueChange = [this] {
    setCropFromUi({processorRef.getCropCentreX(), cropYSlider.getValue(), processorRef.getCropZoom()});
  };
  if (processorRef.getCaptureMode() == "region")
    processorRef.setCaptureMode("application");
  lastCaptureIndex = captureIndexFor(processorRef.getCaptureMode());
  captureControl.setSelectedIndex(lastCaptureIndex);
  captureControl.setTooltip("Screen: the whole display (default). DAW: just your DAW's windows. "
                            "Window: one window you pick. Camera: a webcam or capture card.");
  captureControl.onChange = [this](int i) { applyCaptureIndex(i); };
  sourceDetail.onClick = [this] {
    const int i = captureControl.getSelectedIndex();
    if (i == 0)
      requestMenu(PendingMenu::Display);
    else if (i == 2)
      requestMenu(PendingMenu::Window);
    else if (i == 3)
      requestMenu(PendingMenu::Camera);
  };
  {
    int ci = 0;
    for (int i = 0; i < 4; ++i)
      if (kCountdowns[i] == quick.countdown)
        ci = i;
    countdownControl.setSelectedIndex(ci);
  }
  countdownControl.setTooltip("Wait 3, 5 or 10 seconds after you press record, so you can get "
                              "your hands on the keys. Tap the button again to cancel.");
  countdownControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.countdown = kCountdowns[i]; });
  };
  keysControl.setSelectedIndex(juce::jlimit(0, 3, quick.hotkeys));
  keysControl.setTooltip("Shortcuts that work anywhere, even with this window minimised.");
  keysControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.hotkeys = i; });
    layoutContent(); // the line under it spells out the keys
    content.repaint();
  };
  followSpeedControl.setSelectedIndex(juce::jlimit(0, 2, quick.followSpeed));
  followSpeedControl.setTooltip("How fast Follow chases the mouse. Slow is calmer when the "
                                "mouse moves a lot.");
  followSpeedControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.followSpeed = i; });
  };
  gainSlider.setRange(-24.0, 12.0, 0.5);
  gainSlider.setDoubleClickReturnValue(true, 0.0);
  gainSlider.setValue(processorRef.getInputGainDb(), juce::dontSendNotification);
  gainSlider.setTooltip("Recording level (your DAW's output isn't changed). Turn it down if the "
                        "meter shows red. Double-click for 0 dB.");
  gainSlider.setColour(juce::Slider::rotarySliderFillColourId, juce::Colours::white);
  gainSlider.setColour(juce::Slider::rotarySliderOutlineColourId, colours::bandDeep);
  gainSlider.setColour(juce::Slider::thumbColourId, juce::Colours::white);
  gainSlider.setRotaryParameters(juce::MathConstants<float>::pi * 1.25f,
                                 juce::MathConstants<float>::pi * 2.75f, true);
  gainSlider.setMouseDragSensitivity(160);
  gainSlider.setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
  gainSlider.onValueChange = [this] {
    processorRef.setInputGainDb((float)gainSlider.getValue());
    content.repaint(bandArea);
  };
  content.addAndMakeVisible(gainSlider);
  limitTag.setToggleState(processorRef.getLimiter(), juce::dontSendNotification);
  limitTag.setTooltip("Safety limiter: keeps the recording under -0.5 dB so a hot master can't "
                      "distort. Only acts on peaks.");
  limitTag.onClick = [this] { processorRef.setLimiter(limitTag.getToggleState()); };
  content.addAndMakeVisible(limitTag);
  followDawTag.setToggleState(quick.followDaw, juce::dontSendNotification);
  followDawTag.setTooltip("Recording starts when you press play in your DAW and stops when you stop.");
  followDawTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.followDaw = followDawTag.getToggleState(); });
  };

  // ═══ LAYERS page ═══════════════════════════════════════════
  lastOverlayIndex = overlayIndexFor(processorRef.getOverlaySource());
  overlaySourceControl.setSelectedIndex(lastOverlayIndex);
  overlaySourceControl.setTooltip("A bubble on top of the recording: your camera, an image "
                                  "(logo, cover art) or a looping video file.");
  overlaySourceControl.onChange = [this](int i) { applyOverlayIndex(i); };
  overlayShapeControl.setSelectedIndex(quick.pipCutout ? 2 : processorRef.getPipCircle() ? 0 : 1);
  overlayShapeControl.setItemTooltips({"A round bubble.", "A rounded box.",
                                       "Just you, no shape: the camera's background is removed "
                                       "(sets EXTRA > CAMERA BG to Remove)."});
  overlayShapeControl.onChange = [this](int i) {
    if (i < 2)
      processorRef.setPipCircle(i == 0);
    editQuick([i](dawcast::QuickEdits &q) {
      q.pipCutout = i == 2;
      if (i == 2)
        q.camBg = 2; // a cutout needs the background removed
    });
    updateExtraControls();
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
    else if (i == 2 || i == 3)
      chooseOverlayFile(i == 3);
  };

  visStyleControl.setButtonText(visStyleName(quick.visStyle));
  visStyleControl.setTooltip("Audio-reactive layer burned into the video, in sync with your track. "
                             "Mirror: bars from the centre. Pulse: the frame edge glows with the level "
                             "and flares on hits. Ring: circular spectrum. Ferro: liquid ferrofluid "
                             "that spikes with the music.");
  visStyleControl.onClick = [this] { showVisStyleMenu(); };
  visPositionControl.setSelectedIndex(quick.visPosition);
  visPositionControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) {
      q.visPosition = i;
      q.visY = -1.0f; // a preset replaces a dragged position
    });
  };
  visSwatches.setColour(quick.visColour);
  visSwatches.onChange = [this](juce::uint32 c) {
    editQuick([c](dawcast::QuickEdits &q) { q.visColour = c; });
  };
  setupField(watermarkEditor, "@yourhandle", quick.watermarkText);
  watermarkEditor.onTextChange = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.watermarkText = watermarkEditor.getText(); });
  };
  logoButton.setTooltip("Pick a PNG/JPG logo (cancel the picker to remove it).");
  logoButton.onClick = [this] { chooseLogo(); };
  watermarkCornerControl.setSelectedIndex(quick.watermarkCorner);
  markSavedButton.setTooltip("Save this mark (text, logo, place) to reuse in any project, load a "
                             "saved one, or pick one that every new project starts with.");
  markSavedButton.onClick = [this] { showMarkMenu(); };
  watermarkCornerControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) {
      q.watermarkCorner = i;
      q.wmX = q.wmY = -1.0f; // a corner replaces a dragged position
    });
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
    const bool tall = dawcast::isTallFormat(w, h);
    const float y = processorRef.getTextStyle().posY;
    placeControl.setSelectedIndex(std::abs(y - dawcast::TextStyle::presetY(0, tall)) < 0.02f ? 0
                                  : std::abs(y - 0.5f) < 0.02f                               ? 1
                                                                                             : 2);
  }
  placeControl.setTooltip("On 9:16 the text always stays inside the app's safe area "
                          "(see Export > Apps).");
  placeControl.onChange = [this](int i) {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    auto st = processorRef.getTextStyle();
    st.posY = dawcast::TextStyle::presetY(i, dawcast::isTallFormat(w, h));
    processorRef.setTextStyle(st);
    refreshPreview();
  };
  fadeControl.setSelectedIndex(indexOf(kFadeOptions, quick.fadeSeconds));
  fadeControl.setTooltip("Fade video + audio in at the start and out when you stop.");
  fadeControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.fadeSeconds = kFadeOptions[i]; });
  };

  // ═══ EXPORT page ═══════════════════════════════════════════
  appsControl.setButtonText(platformName(quick.platform));
  appsControl.setTooltip("Where the clip is going: sets the right shape and keeps text, "
                         "watermark and bubble clear of that app's buttons, bars and grid crop.");
  appsControl.onClick = [this] { showPlatformMenu(); };
  setupField(nameEditor, "", quick.fileName);
  nameEditor.setTooltip("Leave empty to name files after your session and tempo. You can "
                        "rename the files in Finder afterwards too.");
  nameEditor.onTextChange = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.fileName = nameEditor.getText(); });
  };
  // Buttons run smallest -> largest: H.265 (HEVC), H.264, ProRes.
  static constexpr int kCodecOrder[] = {dawcast::kCodecHEVC, dawcast::kCodecH264, dawcast::kCodecProRes};
  {
    const int cur = processorRef.getUseProRes() ? (int)dawcast::kCodecProRes : juce::jlimit(0, 1, quick.codec);
    for (int k = 0; k < 3; ++k)
      if (kCodecOrder[k] == cur)
        codecControl.setSelectedIndex(k);
  }
  codecControl.setTooltip("Smallest to largest. H.265 (also called HEVC) looks the same as H.264 at "
                          "about a third smaller; TikTok, Instagram and YouTube all take it. H.264 plays "
                          "everywhere. ProRes MOV is huge, for editing afterwards.");
  codecControl.setItemTooltips(
      {"H.265 (also called HEVC): the smallest file. Same picture as H.264 at about a third "
       "less space. TikTok, Instagram, YouTube and iPhones all play it. Best everyday choice.",
       "H.264: the classic. A bit bigger than H.265 but plays absolutely everywhere, "
       "including old computers, browsers and editing apps.",
       "ProRes (always a .mov file): Apple's editing format. Near-lossless and huge (about 35x the size of H.264). "
       "For re-editing in Final Cut, Premiere or Resolve, not for uploading."});
  codecControl.onChange = [this](int k) {
    const int i = kCodecOrder[juce::jlimit(0, 2, k)];
    processorRef.setUseProRes(i == dawcast::kCodecProRes);
    editQuick([i](dawcast::QuickEdits &q) { q.codec = i; });
    sizeModeControl.setEnabled(i != dawcast::kCodecProRes);
    containerControl.setEnabled(i != dawcast::kCodecProRes); // ProRes is always MOV
    layoutContent();
    content.repaint();
  };
  fpsControl.setSelectedIndex(quick.fps == 30 ? 1 : 0);
  fpsControl.setTooltip("30 fps files are about half the size. 60 is smoother for fast scrolling.");
  fpsControl.setItemTooltips({"60 fps: smoothest motion (scrolling arrangements, Follow mode). Bigger files.",
                              "30 fps: about half the size. Fine for mostly still screens and talking."});
  fpsControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.fps = i == 1 ? 30 : 60; });
    layoutContent();
    content.repaint();
  };
  sizeModeControl.setSelectedIndex(juce::jlimit(0, 3, quick.sizeMode));
  sizeModeControl.setEnabled(!processorRef.getUseProRes());
  sizeModeControl.setTooltip("Small saves space (fine for phones), High keeps DAW text sharp, Max is "
                             "for re-editing. The apps re-compress uploads anyway.");
  sizeModeControl.setItemTooltips(
      {"Small: lowest bitrate, saves the most space. Fine on a phone; tiny DAW text may soften.",
       "Medium: a good balance for posting. The apps re-compress uploads anyway.",
       "High: keeps DAW text and meters crisp. The default.",
       "Max: highest bitrate, for re-editing or archiving. Largest files."});
  sizeModeControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.sizeMode = i; });
    layoutContent();
    content.repaint();
  };
  folderButton.setLeadingIcon(true);
  folderButton.onClick = [this] { showFolderMenu(); };
  updateFolderButton();
  wavTag.setToggleState(quick.exportWav, juce::dontSendNotification);
  wavTag.setTooltip("Saves the exact audio of each clip as a 24-bit WAV next to the video "
                    "(also for trimmed clips).");
  fullFileTag.setToggleState(quick.exportFullScreen, juce::dontSendNotification);
  fullFileTag.setTooltip("While Follow records the zoomed-in version, also save the whole screen "
                         "(Fit, no text) as its own file, for editing in post.");
  fullFileTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.exportFullScreen = fullFileTag.getToggleState(); });
  };
  content.addChildComponent(fullFileTag);
  groupTag.setToggleState(quick.groupFolder, juce::dontSendNotification);
  groupTag.setTooltip("When a take makes more than one file (WAV, camera, full screen, trimmed copy, "
                      "per-app versions), they all go into one folder named after the take.");
  groupTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.groupFolder = groupTag.getToggleState(); });
  };
  content.addChildComponent(groupTag);
  highlightTag.setToggleState(quick.cursorHighlight, juce::dontSendNotification);
  highlightTag.setTooltip("Draws a soft ring around your mouse in the video, so viewers can follow it.");
  highlightTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.cursorHighlight = highlightTag.getToggleState(); });
  };
  content.addChildComponent(highlightTag);
  layerSnapTag.setToggleState(quick.layerSnap, juce::dontSendNotification);
  layerSnapTag.setTooltip("Dragging the bubble, text, visual or watermark snaps it to a grid "
                          "(thirds, quarters and the centre lines).");
  layerSnapTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.layerSnap = layerSnapTag.getToggleState(); });
  };
  content.addChildComponent(layerSnapTag);
  containerControl.setSelectedIndex(juce::jlimit(0, 2, quick.container));
  containerControl.setTooltip("MP4 uploads everywhere. MKV survives a crash (OBS-style) but Instagram, "
                              "TikTok and QuickTime don't take it.");
  containerControl.setItemTooltips(
      {"MP4: uploads to every app, plays in QuickTime + on iPhone, imports into every editor.",
       "MKV: crash-safe recording (a crash only loses the last moment). Instagram, TikTok, QuickTime "
       "and Premiere don't open it; YouTube and DaVinci Resolve do.",
       "MKV + MP4: records the crash-safe MKV, then makes an upload-ready MP4 copy (no quality loss, "
       "takes seconds). Uses twice the disk."});
  containerControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.container = i; });
  };
  content.addChildComponent(containerControl);
  audioFormatControl.setSelectedIndex(quick.exportWav ? juce::jlimit(1, 3, quick.audioFormat) : 0);
  audioFormatControl.setTooltip("Also save the recorded audio as its own file.");
  audioFormatControl.setItemTooltips(
      {"No separate audio file.", "WAV: 24-bit, lossless, opens everywhere. Biggest.",
       "FLAC: 24-bit lossless at about half the size of WAV. Most DAWs and players open it.",
       "MP3 320 kbps: small and plays anywhere; lossy, so not for re-mixing."});
  audioFormatControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) {
      q.exportWav = i > 0;
      if (i > 0)
        q.audioFormat = i;
    });
  };
  content.addChildComponent(audioFormatControl);
  // ── MIC: your voice over the track, with the track ducked while you talk
  micButton.setTooltip("Your voice over the track. Pick a DAW track (route your vocal track into "
                       "DawBS's sidechain), or an audio input and the exact input your mic is on.");
  micButton.onClick = [this] { requestMenu(PendingMenu::Mic); };
  content.addChildComponent(micButton);
  duckControl.setSelectedIndex(juce::jlimit(0, 3, quick.micDuck));
  duckControl.setTooltip("Sidechain ducking: while you talk, the master drops so your voice is clear, "
                         "then comes back in about half a second when you stop.");
  duckControl.setItemTooltips({"No ducking: voice and track at full level.",
                               "Light: the track drops 6 dB while you talk.",
                               "Medium: the track drops 12 dB while you talk (the usual choice).",
                               "Heavy: the track drops 18 dB, for talking over loud mixes."});
  duckControl.onChange = [this](int i) { editQuick([i](dawcast::QuickEdits &q) { q.micDuck = i; }); };
  content.addChildComponent(duckControl);
  // MIC > GAIN: the voice's level in the recording (before ducking).
  micGainSlider.setRange(-24.0, 24.0, 0.5);
  micGainSlider.setDoubleClickReturnValue(true, 0.0);
  micGainSlider.setColour(juce::Slider::trackColourId, colours::accent);
  micGainSlider.setValue(quick.micGainDb, juce::dontSendNotification);
  micGainSlider.setTooltip("Voice level in the recording, from -24 to +24 dB. Double-click for 0 dB. "
                           "Turn it up for a quiet mic, down if your voice is too loud over the track.");
  micGainSlider.onValueChange = [this] {
    const float v = (float)micGainSlider.getValue();
    editQuick([v](dawcast::QuickEdits &q) { q.micGainDb = v; });
    content.repaint(micGainValueArea);
  };
  content.addChildComponent(micGainSlider);
  updateMicButton();

  // ── EXTRA tab ──
  clicksControl.setTooltip("A quick ring wherever you click, so viewers see what you pressed. "
                           "No extra macOS permission.");
  clicksControl.onChange = [this](int i) { editQuick([i](dawcast::QuickEdits &q) { q.clickRipples = i == 1; }); };
  camBgControl.setItemTooltips({"Your camera as it is.", "Blurs the room behind you.",
                                "Removes the background. Pair with Layers > SHAPE > CUTOUT for just you.",
                                "Puts a colour or an image behind you."});
  camBgControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) {
      q.camBg = i;
      if (i != 2)
        q.pipCutout = false; // the cutout only works with the background removed
    });
    updateExtraControls();
    setPage(page);
  };
  camBgSwatches.onChange = [this](juce::uint32 c) {
    const auto &pal = dawcast::ui::SwatchRow::palette();
    int idx = 0;
    for (int k = 0; k < (int)pal.size(); ++k)
      if (pal[(size_t)k] == c)
        idx = k;
    editQuick([idx](dawcast::QuickEdits &q) {
      q.camBgColour = idx;
      q.camBgImage = {};
    });
    updateExtraControls();
  };
  camBgImageButton.setTooltip("Pick a picture to put behind you (cancel to go back to a colour).");
  camBgImageButton.onClick = [this] {
    fileChooser = std::make_unique<juce::FileChooser>("Background image", juce::File(), "*.png;*.jpg;*.jpeg;*.heic");
    fileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [safe = juce::Component::SafePointer<DawCastEditor>(this)](const juce::FileChooser &fc) {
                           if (safe == nullptr)
                             return;
                           const auto f = fc.getResult();
                           safe->editQuick([&](dawcast::QuickEdits &q) { q.camBgImage = f.existsAsFile() ? f.getFullPathName() : juce::String(); });
                           safe->updateExtraControls();
                         });
  };
  kitButton.setTooltip("A brand kit: your name, tagline, @handle, socials, logo and colours, used for "
                       "the lower third, the intro and the end card.");
  kitButton.onClick = [this] { showKitMenu(); };
  lowerThirdTag.setTooltip("Your name + tagline slide in at the bottom for a few seconds at the start.");
  introTag.setTooltip("A 1.6 s logo sting before the take.");
  outroTag.setTooltip("A 4 s \"Follow @you\" card after the take.");
  lowerThirdTag.onClick = [this] { editQuick([this](dawcast::QuickEdits &q) { q.lowerThird = lowerThirdTag.getToggleState(); }); };
  introTag.onClick = [this] { editQuick([this](dawcast::QuickEdits &q) { q.brandIntro = introTag.getToggleState(); }); };
  outroTag.onClick = [this] { editQuick([this](dawcast::QuickEdits &q) { q.brandOutro = outroTag.getToggleState(); }); };
  kitPreviewLink.setButtonText(juce::String::fromUTF8("PREVIEW INTRO + END CARD \xe2\x80\xba"));
  kitPreviewLink.onClick = [this] { kitPreviewStartMs = juce::Time::getMillisecondCounterHiRes(); };
  masterControl.setItemTooltips({"Normal takes: just the files you set up.",
                                 "Collect all: also keeps the full screen, the camera, your voice and the mouse path, so you "
                                 "can reframe the take later in DawBSRecorder (about 20-55 MB a minute)."});
  masterControl.onChange = [this](int i) { editQuick([i](dawcast::QuickEdits &q) { q.keepMaster = i == 1; }); };
  safeZoneControl.setItemTooltips({"Off: text, the @handle and the bubble can go anywhere; no app guides in the preview.",
                                   "On: they stay clear of the app's buttons and captions (estimates), "
                                   "and the output preview shows where those are."});
  safeZoneControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.safeZones = i == 1; });
    layoutContent(); // the hint changes
    content.repaint();
  };
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &clicksControl, &camBgControl, &camBgSwatches, &camBgImageButton, &kitButton, &lowerThirdTag,
           &introTag, &outroTag, &kitPreviewLink, &masterControl, &safeZoneControl})
    content.addChildComponent(*c);
  updateExtraControls();
  presetLink.setButtonText(juce::String::fromUTF8("PRESETS \xe2\x96\xbe"));
  presetLink.setTooltip("Ready-made setups for common ways of recording your DAW.");
  presetLink.onClick = [this] { showPresetMenu(); };
  content.addAndMakeVisible(presetLink);
  undoLink.setButtonText(juce::String::fromUTF8("\xe2\x86\xb6 UNDO"));
  undoLink.setTooltip("Undo the last settings change (Cmd+Z here, or your DAW's own Undo).");
  undoLink.onClick = [this] { processorRef.undo(); };
  content.addAndMakeVisible(undoLink);
  redoLink.setButtonText(juce::String::fromUTF8("REDO \xe2\x86\xb7"));
  redoLink.setTooltip("Redo (Shift+Cmd+Z here, or your DAW's own Redo).");
  redoLink.onClick = [this] { processorRef.redo(); };
  content.addAndMakeVisible(redoLink);
  setWantsKeyboardFocus(true);
  recPreviewLink.setTooltip("What the live preview does while you record. Freeze or Off saves CPU "
                            "and memory: the preview capture stops until the take ends.");
  recPreviewLink.onClick = [this] { showRecPreviewMenu(); };
  content.addAndMakeVisible(recPreviewLink);
  wavTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.exportWav = wavTag.getToggleState(); });
  };
  cameraFileTag.setToggleState(quick.exportCamera, juce::dontSendNotification);
  cameraFileTag.setTooltip("When the camera bubble is on, also save the plain camera video (with "
                           "the audio, for syncing) as '<name> - CAMERA.mp4' for editing later.");
  cameraFileTag.onClick = [this] {
    editQuick([this](dawcast::QuickEdits &q) { q.exportCamera = cameraFileTag.getToggleState(); });
  };
  trimControl.setSelectedIndex(indexOf(kTrimOptions, quick.trimLeadSeconds));
  trimControl.onChange = [this](int i) {
    editQuick([i](dawcast::QuickEdits &q) { q.trimLeadSeconds = kTrimOptions[i]; });
  };

  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &cropXSlider, &cropYSlider, &snapTag, &captureControl,
           &sourceDetail, &countdownControl, &followDawTag, &keysControl, &followSpeedControl, &overlaySourceControl,
           &overlayShapeControl, &overlayCornerControl, &overlaySizeControl, &overlayDetail,
           &visStyleControl, &visPositionControl, &visSwatches, &watermarkEditor, &logoButton,
           &watermarkCornerControl, &markSavedButton, &overlayEditor, &fontSelector, &styleButton, &placeControl,
           &fadeControl, &appsControl, &nameEditor,
           &codecControl, &fpsControl, &sizeModeControl, &folderButton, &wavTag, &trimControl, &freeTag,
           &freeWEditor, &freeHEditor, &drawLink, &cameraFileTag})
    content.addChildComponent(c);
  syncFormatButtons();

  previewSamples.assign(dawcast::AudioVisualizer::kFft, 0.0f);
  logoPath = quick.watermarkLogo;
  if (logoPath.isNotEmpty())
    logoImage = juce::ImageFileFormat::loadFrom(juce::File(logoPath));
  if (logoImage.isValid())
    logoButton.setButtonText(juce::String::fromUTF8("LOGO \xe2\x9c\x93"));

  setPage(kRecordPage);
  updateSourceDetail();
  refreshPreview();
  slowUpdate();
  processorRef.setPreviewWanted(true);
  startTimerHz(30);

  // Scalable: drag the corner; the whole panel scales with the window.
  // First open: 125% (1200 x 800). After that, whatever size you left it at.
  // (Read it before setResizeLimits, which resizes to the minimum first.)
  const int savedW = processorRef.getEditorWidth();
  const int startW = juce::jlimit(kW / 2, kW * 2, savedW > 0 ? savedW : kW * 5 / 4);
  setResizable(true, true);
  setResizeLimits(kW / 2, kH / 2, kW * 2, kH * 2);
  if (auto *c = getConstrainer())
    c->setFixedAspectRatio((double)kW / kH);
  setSize(startW, juce::roundToInt(startW * (double)kH / kW));
  applyTheme(); // every control in the remembered skin from the first frame
  processorRef.setSkin(dawcast::ui::currentSkin(), dawcast::ui::currentDark());
}

DawCastEditor::~DawCastEditor() {
  processorRef.editorsOpen.fetch_sub(1);
  stopTimer();
  popout.reset();
  processorRef.setPreviewWanted(false);
  content.setLookAndFeel(nullptr);
  setLookAndFeel(nullptr);
}

// ─── Behaviour ───────────────────────────────────────────────────

void DawCastEditor::setPage(int p) {
  if (p == kTextPage)
    p = kLayersPage; // text is part of Layers now
  page = p;
  pageTabs.setSelectedIndex(p == kRecordPage ? 0 : p == kLayersPage ? 1 : p == kExportPage ? 2 : 3);
  const bool rec = p == kRecordPage, lay = p == kLayersPage, txt = lay, exp = p == kExportPage,
             ext = p == kExtraPage;
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &clicksControl, &camBgControl, &kitButton, &lowerThirdTag, &introTag, &outroTag,
           &kitPreviewLink, &masterControl, &safeZoneControl})
    c->setVisible(ext);
  const bool replaceBg = ext && processorRef.getQuickEdits().camBg == 3;
  camBgSwatches.setVisible(replaceBg);
  camBgImageButton.setVisible(replaceBg);
  for (auto *t : formatTiles)
    t->setVisible(rec);
  for (juce::Component *c : std::initializer_list<juce::Component *>{&freeTag, &freeWEditor, &freeHEditor, &drawLink})
    c->setVisible(rec);
  cameraFileTag.setVisible(exp);
  groupTag.setVisible(exp);
  containerControl.setVisible(exp);
  audioFormatControl.setVisible(exp);
  micButton.setVisible(rec);
  duckControl.setVisible(rec);
  micGainSlider.setVisible(rec);
  layerSnapTag.setVisible(lay);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &cropXSlider, &cropYSlider, &snapTag, &captureControl,
           &sourceDetail, &countdownControl, &followDawTag})
    c->setVisible(rec);
  keysControl.setVisible(page == kExtraPage); // SHORTCUTS lives on EXTRA (v0.6.1)
  // SPEED only matters while Follow is on.
  for (auto &sl : edgeSliders)
    sl.setVisible(rec);
  followSpeedControl.setVisible(rec && processorRef.getFollowMouse() && processorRef.getFramingFill());
  fullFileTag.setVisible(followSpeedControl.isVisible());
  highlightTag.setVisible(followSpeedControl.isVisible());
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &overlaySourceControl, &overlayShapeControl, &overlayCornerControl,
           &overlaySizeControl, &overlayDetail, &visStyleControl, &visPositionControl,
           &visSwatches, &watermarkEditor, &logoButton, &watermarkCornerControl, &markSavedButton})
    c->setVisible(lay);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &overlayEditor, &fontSelector, &styleButton, &placeControl})
    c->setVisible(txt);
  fadeControl.setVisible(false); // fade in / out removed
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &appsControl, &nameEditor, &codecControl, &fpsControl, &sizeModeControl, &folderButton,
           &trimControl})
    c->setVisible(exp);
  wavTag.setVisible(false); // replaced by the AUDIO format row
  layoutContent();
  content.repaint();
}

void DawCastEditor::editQuick(const std::function<void(dawcast::QuickEdits &)> &change) {
  auto q = processorRef.getQuickEdits();
  change(q);
  processorRef.setQuickEdits(q);
  refreshPreview();
}

juce::String DawCastEditor::visStyleName(int st) {
  switch (st) {
  case dawcast::kVisBars: return "Bars  (spectrum)";
  case dawcast::kVisMirror: return "Mirror  (bars from the centre)";
  case dawcast::kVisWave: return "Wave  (oscilloscope)";
  case dawcast::kVisPulse: return "Pulse  (edge glow on hits)";
  case dawcast::kVisRing: return "Ring  (circular spectrum)";
  case dawcast::kVisFerro: return "Ferrofluid  (liquid spikes)";
  case dawcast::kVisSpectro: return "Spectrogram  (waterfall)";
  case dawcast::kVisScope: return "Vectorscope  (stereo picture)";
  case dawcast::kVisTerrain: return "Terrain  (3D spectrum)";
  case dawcast::kVisVinyl: return "Vinyl  (circular waveform)";
  case dawcast::kVisGlow: return "Colour glow  (edge glow by sound)";
  default: return "Off";
  }
}

void DawCastEditor::showVisStyleMenu() {
  juce::PopupMenu menu;
  const int cur = processorRef.getQuickEdits().visStyle;
  for (int st : {dawcast::kVisOff, dawcast::kVisBars, dawcast::kVisMirror, dawcast::kVisWave,
                 dawcast::kVisPulse, dawcast::kVisGlow, dawcast::kVisRing, dawcast::kVisFerro, dawcast::kVisSpectro,
                 dawcast::kVisTerrain, dawcast::kVisScope, dawcast::kVisVinyl})
    menu.addItem(st + 1, visStyleName(st), true, st == cur);
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&visStyleControl),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this)](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       const int st = id - 1;
                       safe->editQuick([st](dawcast::QuickEdits &q) { q.visStyle = st; });
                       safe->visStyleControl.setButtonText(visStyleName(st));
                     });
}

juce::String DawCastEditor::platformName(int p) {
  switch (p) {
  case dawcast::kTikTok: return "TikTok  (9:16)";
  case dawcast::kReels: return "Instagram Reel  (9:16)";
  case dawcast::kShorts: return "YouTube Shorts  (9:16)";
  case dawcast::kAllApps: return "All 3: TikTok + Reels + Shorts";
  case dawcast::kIgPost: return "Instagram post  (4:5)";
  case dawcast::kIgStory: return "Instagram Story  (9:16)";
  case dawcast::kYouTube: return "YouTube video  (16:9)";
  default: return "Any vertical app  (9:16)";
  }
}

void DawCastEditor::showPlatformMenu() {
  juce::PopupMenu menu;
  const int cur = processorRef.getQuickEdits().platform;
  menu.addSectionHeader("VERTICAL VIDEO  9:16");
  for (int p : {dawcast::kUniversal, dawcast::kTikTok, dawcast::kReels, dawcast::kShorts,
                dawcast::kIgStory, dawcast::kAllApps})
    menu.addItem(p + 1, platformName(p), true, p == cur);
  menu.addSectionHeader("FEED + YOUTUBE");
  for (int p : {dawcast::kIgPost, dawcast::kYouTube})
    menu.addItem(p + 1, platformName(p), true, p == cur);
  menu.setLookAndFeel(&getLookAndFeel()); // light menu, not JUCE's dark default
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&appsControl),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this)](int id) {
                       if (safe != nullptr && id > 0)
                         safe->choosePlatform(id - 1);
                     });
}

void DawCastEditor::choosePlatform(int p) {
  editQuick([p](dawcast::QuickEdits &q) { q.platform = p; });
  // Each placement has its shape: set the matching format.
  const int shape = dawcast::platformShape(p);
  const int fmt = processorRef.getFormatPreset();
  if (shape == 0 && fmt != DawCastProcessor::kVertical)
    processorRef.setFormatPreset(DawCastProcessor::kVertical);
  else if (shape == 1 && fmt != DawCastProcessor::kPortrait && fmt != DawCastProcessor::kSquare)
    processorRef.setFormatPreset(DawCastProcessor::kPortrait);
  else if (shape == 2 && fmt != DawCastProcessor::kLandscape)
    processorRef.setFormatPreset(DawCastProcessor::kLandscape);
  appsControl.setButtonText(platformName(p));
  syncFormatButtons();
  refreshPreview();
}

void DawCastEditor::applyFreeSize(int w, int h) {
  if (w <= 0 || h <= 0)
    return;
  processorRef.setCustomSize(w, h);
  processorRef.setFormatPreset(DawCastProcessor::kFree);
  syncFormatButtons();
  refreshPreview();
}

namespace {
/** The PRESETS picker: a list on the left; hovering a name shows exactly what
 *  it sets on the right; a click applies it. */
class PresetPicker : public juce::Component {
public:
  struct Entry {
    juce::String name, about, goodFor, details;
  };
  PresetPicker(std::vector<Entry> e, std::function<void(int)> pick)
      : entries(std::move(e)), onPick(std::move(pick)) {
    layoutRows();
    setSize(kListW + kInfoW, juce::jmax(rowsBottom + 10, 420));
  }
  void paint(juce::Graphics &g) override {
    g.fillAll(colours::paper);
    g.setColour(colours::line);
    g.fillRect(kListW, 8, 1, getHeight() - 16);
    for (const auto &h : headers) {
      g.setColour(colours::inkMuted);
      g.setFont(fonts::label(12.5f));
      g.drawText(h.first, juce::Rectangle<int>(12, h.second, kListW - 20, kHeadH), juce::Justification::bottomLeft);
    }
    for (size_t i = 0; i < entries.size(); ++i) {
      const auto r = rows[i];
      if ((int)i == hover) {
        g.setColour(colours::accent.withAlpha(0.14f));
        g.fillRoundedRectangle(r.toFloat().reduced(4.0f, 1.0f), 4.0f);
      }
      g.setColour((int)i == hover ? colours::accent : colours::ink);
      g.setFont(fonts::sans(13.5f, (int)i == hover));
      g.drawText(entries[i].name, r.withTrimmedLeft(12), juce::Justification::centredLeft, true);
    }
    auto info = juce::Rectangle<int>(kListW + 16, 14, kInfoW - 30, getHeight() - 26);
    if (hover < 0) {
      g.setColour(colours::inkSoft);
      g.setFont(fonts::italic(13.0f));
      g.drawFittedText("Hover a preset to see exactly what it sets.\n\nClick to apply it. It changes "
                       "Record, Layers and Export together, and you can undo it.",
                       info, juce::Justification::topLeft, 8);
      return;
    }
    const auto &e = entries[(size_t)hover];
    juce::AttributedString a;
    a.setWordWrap(juce::AttributedString::byWord);
    a.append(e.name + "\n", fonts::label(17.0f), colours::accent);
    a.append("\n", fonts::sans(6.0f), colours::ink);
    if (e.goodFor.isNotEmpty()) {
      a.append("GOOD FOR\n", fonts::label(12.0f), colours::inkMuted);
      a.append(e.goodFor + "\n\n", fonts::italic(13.0f), colours::ink);
    }
    a.append("WHAT IT SETS\n", fonts::label(12.0f), colours::inkMuted);
    a.append(e.details, fonts::sans(12.5f), colours::ink);
    juce::TextLayout tl;
    tl.createLayout(a, (float)info.getWidth());
    tl.draw(g, info.toFloat());
  }
  void showHover(int i) { setHover(i); }
  void mouseMove(const juce::MouseEvent &m) override { setHover(rowAt(m.getPosition())); }
  void mouseExit(const juce::MouseEvent &) override {} // keep the last one showing
  void mouseUp(const juce::MouseEvent &m) override {
    const int i = rowAt(m.getPosition());
    if (i < 0)
      return;
    auto pick = onPick;
    if (auto *box = findParentComponentOfClass<juce::CallOutBox>())
      box->dismiss();
    if (pick)
      pick(i);
  }

private:
  static constexpr int kListW = 300, kInfoW = 330, kRowH = 21, kHeadH = 20;
  void layoutRows() {
    int y = 6;
    for (size_t i = 0; i < entries.size(); ++i) {
      const bool noCamStart = entries[i].name.startsWith("Tutorial / bug report");
      if (i == 0 || i == 1 || noCamStart) {
        headers.push_back({i == 0 ? "START HERE" : noCamStart ? "NO CAMERA" : "MORE SETUPS", y});
        y += kHeadH + 2;
      }
      rows.push_back({0, y, kListW, kRowH});
      y += kRowH;
    }
    rowsBottom = y;
  }
  int rowAt(juce::Point<int> p) const {
    for (size_t i = 0; i < rows.size(); ++i)
      if (rows[i].contains(p))
        return (int)i;
    return -1;
  }
  void setHover(int i) {
    if (i < 0 || i == hover)
      return;
    hover = i;
    repaint();
  }
  std::vector<Entry> entries;
  std::function<void(int)> onPick;
  std::vector<juce::Rectangle<int>> rows;
  std::vector<std::pair<juce::String, int>> headers;
  int hover = -1, rowsBottom = 0;
};
} // namespace

juce::String DawCastEditor::presetDetails(int index) {
  const auto &p = dawcast::presets()[(size_t)index];
  int w = 1920, h = 1080;
  DawCastProcessor::outputDimensions(p.format, p.quality, w, h);
  const char *shape = p.format == 1 ? "16:9" : p.format == 3 ? "9:16" : p.format == 4 ? "1:1" : "4:5";
  const char *speeds[] = {"slow", "medium", "fast"};
  const char *codecs[] = {"H.264", "H.265", "ProRes"};
  const char *sizes[] = {"Small", "Balanced", "High", "Max"};
  const char *audio[] = {"", "WAV", "FLAC", "MP3 320"};
  const char *containers[] = {"MP4", "MKV", "MKV + MP4"};
  juce::StringArray l;
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Shape: ") + shape + "  " + juce::String(w) +
        juce::String::fromUTF8("\xc3\x97") + juce::String(h) + ", " + juce::String(p.fps) + " fps");
  juce::String fr = p.framing == 2 ? juce::String("Fit (the whole screen)")
                    : p.framing == 1
                        ? "Follow your mouse, box " + juce::String(juce::roundToInt(p.zoom * 100)) + "% of the screen, " +
                              speeds[juce::jlimit(0, 2, p.followSpeed)] + " speed"
                        : "Focus: a fixed box (" + juce::String(juce::roundToInt(p.zoom * 100)) +
                              "%) you place on the live preview";
  if (p.highlight)
    fr << ", mouse highlight";
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Framing: ") + fr);
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Video: ") + codecs[juce::jlimit(0, 2, p.codec)] +
        (p.codec == dawcast::kCodecProRes ? juce::String() : juce::String(" ") + sizes[juce::jlimit(0, 3, p.sizeMode)]) +
        ", " + containers[juce::jlimit(0, 2, p.container)] + ", about " +
        juce::String(juce::roundToInt(dawcast::megabytesPerMinute(p.codec, p.sizeMode, w, h, p.fps))) + " MB a minute");
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Separate audio: ") +
        (p.audio > 0 ? juce::String(audio[juce::jlimit(1, 3, p.audio)]) : juce::String("none (sound is in the video)")));
  juce::StringArray extra;
  if (p.fullScreenFile)
    extra.add("the full screen as a second video");
  if (p.cameraFile)
    extra.add("the camera on its own (when the bubble is on)");
  if (p.trim > 0)
    extra.add("a copy with the first " + juce::String((int)p.trim) + " s of silence cut");
  if (p.container == 2)
    extra.add("an upload-ready MP4 next to the crash-safe MKV");
  if (p.platform == dawcast::kAllApps)
    extra.add("one file each for TikTok, Reels and Shorts");
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Extra files: ") + (extra.isEmpty() ? juce::String("none") : extra.joinIntoString("; ")));
  if (p.folder)
    l.add(juce::String::fromUTF8("\xe2\x80\xa2 Each take's files go in one folder"));
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Visual: ") + visStyleName(p.visStyle).upToFirstOccurrenceOf("  (", false, false));
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Post to: ") + platformName(p.platform));
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Camera bubble: ") +
        (p.cameraBubble ? "on (pick a camera on Layers)" : "off"));
  if (p.recPreview > 0)
    l.add(juce::String::fromUTF8("\xe2\x80\xa2 Live preview while recording: ") +
          (p.recPreview == 1 ? "frozen" : "off") + " (saves CPU)");
  if (p.keepMaster)
    l.add(juce::String::fromUTF8("\xe2\x80\xa2 Collect all: on (full screen, camera, voice and mouse path, to reframe later)"));
  l.add(juce::String::fromUTF8("\xe2\x80\xa2 Source: the whole screen"));
  return l.joinIntoString("\n");
}

std::unique_ptr<juce::Component> DawCastEditor::makePresetPicker(std::function<void(int)> onPick,
                                                                 int hover) {
  const auto &list = dawcast::presets();
  std::vector<PresetPicker::Entry> entries;
  for (int i = 0; i < (int)list.size(); ++i)
    entries.push_back({list[(size_t)i].name, list[(size_t)i].about, list[(size_t)i].goodFor, presetDetails(i)});
  auto picker = std::make_unique<PresetPicker>(std::move(entries), std::move(onPick));
  picker->showHover(hover);
  return picker;
}

void DawCastEditor::showPresetMenu() {
  auto picker = makePresetPicker([safe = juce::Component::SafePointer<DawCastEditor>(this)](int i) {
    if (safe != nullptr)
      safe->applyPreset(i);
  });
  picker->setLookAndFeel(&getLookAndFeel());
  juce::CallOutBox::launchAsynchronously(std::move(picker), presetLink.getScreenBounds(), nullptr);
}

void DawCastEditor::applyPreset(int index) {
  const auto &list = dawcast::presets();
  if (index < 0 || index >= (int)list.size() || processorRef.isRecording())
    return;
  const auto &p = list[(size_t)index];
  processorRef.setCaptureMode("display"); // presets record the screen
  processorRef.setFormatPreset(p.format);
  processorRef.setQuality(p.quality);
  processorRef.setFramingFill(p.framing < 2);
  processorRef.setFollowMouse(p.framing == 1);
  processorRef.setCrop(0.5, 0.5, p.zoom);
  processorRef.setUseProRes(p.codec == dawcast::kCodecProRes);
  if (p.cameraBubble && processorRef.getCameraId().isNotEmpty())
    processorRef.setOverlaySource("camera");
  else if (!p.cameraBubble && processorRef.getOverlaySource() == "camera")
    processorRef.setOverlaySource("off"); // no-camera presets take the bubble away
  editQuick([&p](dawcast::QuickEdits &q) {
    q.followSpeed = p.followSpeed;
    q.cursorHighlight = p.highlight;
    q.exportFullScreen = p.fullScreenFile;
    q.codec = p.codec;
    q.sizeMode = p.sizeMode;
    q.fps = p.fps;
    q.container = p.container;
    q.exportWav = p.audio > 0;
    if (p.audio > 0)
      q.audioFormat = p.audio;
    q.exportCamera = p.cameraFile;
    q.groupFolder = p.folder;
    q.trimLeadSeconds = p.trim;
    q.replaySeconds = 0.0;
    q.keepMaster = p.keepMaster; // presets made for reframing keep a master
    q.visStyle = p.visStyle;
    q.platform = p.platform;
    q.recPreview = p.recPreview;
  });
  syncControlsFromProcessor();
  processorRef.showStatus(juce::String("Preset: ") + p.name + ". " + p.about +
                          (p.cameraBubble && processorRef.getCameraId().isEmpty()
                               ? " (Pick a camera on Layers for the bubble.)"
                               : ""));
  slowUpdate();
}

void DawCastEditor::syncControlsFromProcessor() {
  const auto q = processorRef.getQuickEdits();
  syncFormatButtons();
  for (int i = 0; i < 4; ++i)
    if (kQualities[i] == processorRef.getQuality())
      qualityControl.setSelectedIndex(i);
  framingControl.setSelectedIndex(!processorRef.getFramingFill() ? 2 : processorRef.getFollowMouse() ? 1 : 0);
  followSpeedControl.setSelectedIndex(juce::jlimit(0, 2, q.followSpeed));
  fullFileTag.setToggleState(q.exportFullScreen, juce::dontSendNotification);
  highlightTag.setToggleState(q.cursorHighlight, juce::dontSendNotification);
  cropXSlider.setValue(processorRef.getCropCentreX(), juce::dontSendNotification);
  cropYSlider.setValue(processorRef.getCropCentreY(), juce::dontSendNotification);
  lastCaptureIndex = captureIndexFor(processorRef.getCaptureMode());
  captureControl.setSelectedIndex(lastCaptureIndex);
  for (int i = 0; i < 4; ++i)
    if (kCountdowns[i] == q.countdown)
      countdownControl.setSelectedIndex(i);
  lastOverlayIndex = overlayIndexFor(processorRef.getOverlaySource());
  overlaySourceControl.setSelectedIndex(lastOverlayIndex);
  visStyleControl.setButtonText(visStyleName(q.visStyle));
  visPositionControl.setSelectedIndex(q.visPosition);
  appsControl.setButtonText(platformName(q.platform));
  {
    static constexpr int kOrder[] = {dawcast::kCodecHEVC, dawcast::kCodecH264, dawcast::kCodecProRes};
    const int cur = processorRef.getUseProRes() ? (int)dawcast::kCodecProRes : juce::jlimit(0, 1, q.codec);
    for (int k = 0; k < 3; ++k)
      if (kOrder[k] == cur)
        codecControl.setSelectedIndex(k);
  }
  sizeModeControl.setSelectedIndex(juce::jlimit(0, 3, q.sizeMode));
  sizeModeControl.setEnabled(!processorRef.getUseProRes());
  fpsControl.setSelectedIndex(q.fps == 30 ? 1 : 0);
  containerControl.setSelectedIndex(juce::jlimit(0, 2, q.container));
  audioFormatControl.setSelectedIndex(q.exportWav ? juce::jlimit(1, 3, q.audioFormat) : 0);
  duckControl.setSelectedIndex(juce::jlimit(0, 3, q.micDuck));
  micGainSlider.setValue(q.micGainDb, juce::dontSendNotification);
  updateMicButton();
  updateExtraControls();
  cameraFileTag.setToggleState(q.exportCamera, juce::dontSendNotification);
  groupTag.setToggleState(q.groupFolder, juce::dontSendNotification);
  trimControl.setSelectedIndex(indexOf(kTrimOptions, q.trimLeadSeconds));
  layerSnapTag.setToggleState(q.layerSnap, juce::dontSendNotification);
  setPage(page); // shows / hides SPEED etc. and re-lays out
  refreshPreview();
  updatePipThumbnail();
}

void DawCastEditor::syncFormatButtons() {
  const bool free = processorRef.getFormatPreset() == DawCastProcessor::kFree;
  for (int i = 0; i < formatTiles.size(); ++i)
    formatTiles[i]->setToggleState(!free && processorRef.getFormatPreset() == kFormats[i].presetId,
                                   juce::dontSendNotification);
  freeTag.setToggleState(free, juce::dontSendNotification);
  if (!freeWEditor.hasKeyboardFocus(false))
    freeWEditor.setText(juce::String(processorRef.getCustomWidth()), juce::dontSendNotification);
  if (!freeHEditor.hasKeyboardFocus(false))
    freeHEditor.setText(juce::String(processorRef.getCustomHeight()), juce::dontSendNotification);
  freeWEditor.setAlpha(free ? 1.0f : 0.55f);
  freeHEditor.setAlpha(free ? 1.0f : 0.55f);
}

void DawCastEditor::wireDrag(FramePreview &out) {
  out.onPipMoved = [this](double x, double y) {
    processorRef.setPipPos(x, y);
    refreshPreview();
  };
  out.onVisMoved = [this](float y) {
    editQuick([y](dawcast::QuickEdits &q) { q.visY = y; });
  };
  out.onWatermarkMoved = [this](double x, double y) {
    editQuick([x, y](dawcast::QuickEdits &q) {
      q.wmX = (float)x;
      q.wmY = (float)y;
    });
  };
  out.onCaptionMoved = [this](float y) {
    auto st = processorRef.getTextStyle();
    st.posY = y;
    processorRef.setTextStyle(st);
    refreshPreview();
  };
}

void DawCastEditor::setCropFromUi(const dawcast::CropBox &in) {
  const auto b = processorRef.getSnapToGrid() ? LivePreview::snapped(in) : in;
  processorRef.setCrop(b.centreX, b.centreY, b.zoom);
  cropXSlider.setValue(processorRef.getCropCentreX(), juce::dontSendNotification);
  cropYSlider.setValue(processorRef.getCropCentreY(), juce::dontSendNotification);
  refreshPreview();
}

void DawCastEditor::showSizeMenu() {
  juce::PopupMenu menu;
  menu.addSectionHeader("WINDOW SIZE");
  const int current = juce::roundToInt(100.0 * getWidth() / kW);
  for (int pct = 50; pct <= 200; pct += 25)
    menu.addItem(pct, juce::String(pct) + "%", true, std::abs(pct - current) <= 2);
  menu.setLookAndFeel(&getLookAndFeel()); // light menu, not JUCE's dark default
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sizeLink),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this)](int pct) {
                       if (safe == nullptr || pct <= 0)
                         return;
                       safe->setSize(kW * pct / 100, kH * pct / 100);
                     });
}

void DawCastEditor::showRecPreviewMenu() {
  juce::PopupMenu menu;
  menu.addSectionHeader("LIVE PREVIEW WHILE RECORDING");
  const int cur = processorRef.getQuickEdits().recPreview;
  menu.addItem(1, "Live (default)", true, cur == 0);
  menu.addItem(2, "Freeze: keep the last picture (saves CPU)", true, cur == 1);
  menu.addItem(3, "Off: no preview (saves the most)", true, cur == 2);
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&recPreviewLink),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this)](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       safe->editQuick([id](dawcast::QuickEdits &q) { q.recPreview = id - 1; });
                       safe->processorRef.refreshPreviewStream();
                       safe->slowUpdate();
                     });
}

void DawCastEditor::showSkinMenu() {
  juce::PopupMenu menu;
  menu.addSectionHeader("SKIN");
  const auto &list = dawcast::ui::skins();
  for (int i = 0; i < (int)list.size(); ++i) {
    juce::PopupMenu::Item it(list[(size_t)i].name);
    it.itemID = i + 1;
    it.isTicked = i == dawcast::ui::currentSkin();
    // a colour chip: the skin's accent next to haint blue
    juce::Image chip(juce::Image::ARGB, 34, 16, true);
    {
      juce::Graphics cg(chip);
      cg.setColour(juce::Colour(list[(size_t)i].band));
      cg.fillRoundedRectangle(0, 1, 16, 14, 3);
      cg.setColour(dawcast::ui::colours::haint);
      cg.fillRoundedRectangle(18, 1, 16, 14, 3);
    }
    it.image = std::make_unique<juce::DrawableImage>(chip);
    menu.addItem(std::move(it));
  }
  menu.addSeparator();
  menu.addItem(100, "Light mode", true, !dawcast::ui::currentDark());
  menu.addItem(101, "Dark mode", true, dawcast::ui::currentDark());
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&skinLink),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this)](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       int skin = dawcast::ui::currentSkin();
                       bool dark = dawcast::ui::currentDark();
                       if (id >= 100)
                         dark = id == 101;
                       else
                         skin = id - 1;
                       dawcast::ui::applySkin(skin, dark);
                       userPrefs().setValue("skin", skin);
                       userPrefs().setValue("dark", dark);
                       if (!userPrefs().save())
                         juce::Logger::writeToLog("DawBS: couldn't save " + userPrefs().getFile().getFullPathName());
                       safe->processorRef.setSkin(skin, dark); // also kept with the project
                       safe->applyTheme();
                     });
}

void DawCastEditor::applyTheme() {
  lookAndFeel.refreshColours();
  std::function<void(juce::Component &)> recolour = [&](juce::Component &c) {
    if (auto *te = dynamic_cast<juce::TextEditor *>(&c)) {
      te->setColour(juce::TextEditor::textColourId, colours::ink);
      te->setColour(juce::TextEditor::backgroundColourId, colours::paperBright);
      te->setColour(juce::TextEditor::outlineColourId, colours::line);
      te->setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
      te->setTextToShowWhenEmpty(te->getTextToShowWhenEmpty(), colours::inkMuted);
      te->applyColourToAllText(colours::ink);
    } else if (auto *sl = dynamic_cast<juce::Slider *>(&c)) {
      if (sl != &gainSlider)
        sl->setColour(juce::Slider::trackColourId, colours::accent);
    }
    for (auto *ch : c.getChildren())
      recolour(*ch);
  };
  recolour(content);
  gainSlider.setColour(juce::Slider::rotarySliderOutlineColourId, colours::bandDeep);
  skinLink.setButtonText(skinLabel());
  content.sendLookAndFeelChange();
  if (popout != nullptr) {
    recolour(*popout);
    popout->sendLookAndFeelChange();
    popout->repaint();
  }
  repaint();
  content.repaint();
}

void DawCastEditor::updateSizeLink() {
  sizeLink.setButtonText("SIZE " + juce::String(juce::roundToInt(100.0 * getWidth() / kW)) +
                         juce::String::fromUTF8("% \xe2\x96\xbe"));
}

void DawCastEditor::togglePopout() {
  if (popout != nullptr) {
    popout.reset();
    return;
  }
  popout = std::make_unique<PreviewWindow>([safe = juce::Component::SafePointer<DawCastEditor>(this)] {
    if (safe != nullptr)
      juce::MessageManager::callAsync([safe] {
        if (safe != nullptr)
          safe->popout.reset();
      });
  });
  popout->body.live.onCropChanged = [this](const dawcast::CropBox &b) { setCropFromUi(b); };
  popout->body.live.onBoxDrawn = livePreview.onBoxDrawn;
  wireDrag(popout->body.out);
  popout->setLookAndFeel(&lookAndFeel);
  refreshPreview();
  lastPreviewSerial = -1; // push the current frame into the new window
}

void DawCastEditor::onRecordButton() {
  if (processorRef.getCountdownEndMs() > 0) { // tap during the countdown cancels it
    processorRef.startWithCountdown();         // (pressing again = cancel)
    slowUpdate();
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
  // The count-in runs in the processor, so the shortcut keys get it too.
  processorRef.startWithCountdown();
  slowUpdate();
}

void DawCastEditor::showMarkMenu() {
  const auto q = processorRef.getQuickEdits();
  const auto marks = dawcast::savedMarks();
  const auto def = dawcast::defaultMarkName();
  const bool hasMark = q.watermarkText.trim().isNotEmpty() || q.watermarkLogo.isNotEmpty();
  juce::PopupMenu menu, startWith, remove;
  menu.addItem(1, hasMark ? "Save this mark  (" + dawcast::SavedMark::fromQuick(q).name + ")"
                          : juce::String("Save this mark  (type text or pick a logo first)"),
               hasMark);
  if (!marks.isEmpty()) {
    menu.addSectionHeader("SAVED MARKS");
    for (int i = 0; i < marks.size(); ++i)
      menu.addItem(100 + i, marks[i].name, true, marks[i].sameAs(q));
    startWith.addItem(300, "None", true, def.isEmpty());
    for (int i = 0; i < marks.size(); ++i) {
      startWith.addItem(400 + i, marks[i].name, true, marks[i].name == def);
      remove.addItem(200 + i, marks[i].name);
    }
    menu.addSeparator();
    menu.addSubMenu("New projects start with", startWith);
    menu.addSubMenu("Remove", remove);
  }
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(&markSavedButton),
      [safe = juce::Component::SafePointer<DawCastEditor>(this), marks, def](int id) {
        if (safe == nullptr || id <= 0)
          return;
        auto &self = *safe;
        if (id == 1) {
          const auto name = dawcast::saveMark(self.processorRef.getQuickEdits());
          self.processorRef.showStatus("Saved mark \"" + name + "\". Load it from SAVED in any project.");
        } else if (id >= 100 && id < 200) {
          const auto m = marks[id - 100];
          self.editQuick([m](dawcast::QuickEdits &qq) { m.applyTo(qq); });
          self.syncMarkControls();
        } else if (id >= 200 && id < 300) {
          auto list = marks;
          const auto gone = list[id - 200].name;
          list.remove(id - 200);
          dawcast::storeSavedMarks(list);
          if (gone == def)
            dawcast::setDefaultMarkName({});
        } else if (id == 300) {
          dawcast::setDefaultMarkName({});
        } else if (id >= 400) {
          dawcast::setDefaultMarkName(marks[id - 400].name);
          self.processorRef.showStatus("New projects will start with the mark \"" + marks[id - 400].name + "\".");
        }
        self.slowUpdate();
      });
}

void DawCastEditor::syncMarkControls() {
  const auto q = processorRef.getQuickEdits();
  if (!watermarkEditor.hasKeyboardFocus(false) && watermarkEditor.getText() != q.watermarkText)
    watermarkEditor.setText(q.watermarkText, juce::dontSendNotification);
  watermarkCornerControl.setSelectedIndex(juce::jlimit(0, 3, q.watermarkCorner));
  if (logoPath != q.watermarkLogo) {
    logoPath = q.watermarkLogo;
    const juce::File f(logoPath);
    logoImage = f.existsAsFile() ? juce::ImageFileFormat::loadFrom(f) : juce::Image();
  }
  logoButton.setButtonText(logoPath.isNotEmpty() ? juce::String::fromUTF8("LOGO \xe2\x9c\x93")
                                                 : juce::String("LOGO"));
  refreshPreview();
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
        safe->logoButton.setButtonText(path.isNotEmpty() ? juce::String::fromUTF8("LOGO \xe2\x9c\x93")
                                                         : juce::String("LOGO"));
      });
}

void DawCastEditor::chooseOverlayFile(bool video) {
  const juce::File current(processorRef.getOverlayFile());
  fileChooser = std::make_unique<juce::FileChooser>(
      video ? "Choose a video for the bubble" : "Choose an image for the bubble",
      current.existsAsFile() ? current.getParentDirectory()
                             : juce::File::getSpecialLocation(juce::File::userHomeDirectory),
      video ? "*.mp4;*.mov;*.m4v" : "*.png;*.jpg;*.jpeg;*.gif;*.heic");
  fileChooser->launchAsync(
      juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
      [safe = juce::Component::SafePointer<DawCastEditor>(this), video](const juce::FileChooser &fc) {
        if (safe == nullptr)
          return;
        auto &self = *safe;
        const auto f = fc.getResult();
        if (!f.existsAsFile()) { // cancelled: back to what it was
          self.overlaySourceControl.setSelectedIndex(self.lastOverlayIndex);
          return;
        }
        self.processorRef.setOverlayFile(f.getFullPathName());
        self.processorRef.setOverlaySource(video ? "video" : "image");
        self.lastOverlayIndex = video ? 3 : 2;
        self.overlaySourceControl.setSelectedIndex(self.lastOverlayIndex);
        self.processorRef.setPreviewWanted(true);
        self.updateSourceDetail();
        self.refreshPreview();
      });
}

void DawCastEditor::applyCaptureIndex(int i) {
  if (i == 0 && lastCaptureIndex == 0) { // Screen again: pick which screen
    requestMenu(PendingMenu::Display);
    return;
  }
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
  if (i == 2 || i == 3) {
    const juce::File f(processorRef.getOverlayFile());
    const bool video = i == 3;
    const bool matches = f.existsAsFile() &&
                         f.hasFileExtension(video ? "mp4;mov;m4v" : "png;jpg;jpeg;gif;heic");
    if (!matches || lastOverlayIndex == i) {
      chooseOverlayFile(video);
      return;
    }
  }
  lastOverlayIndex = i;
  processorRef.setOverlaySource(i == 1 ? "camera" : i == 2 ? "image" : i == 3 ? "video" : "off");
  processorRef.setPreviewWanted(true);
  updateSourceDetail();
  refreshPreview();
}

void DawCastEditor::requestMenu(PendingMenu which) {
  pendingMenu = which;
  pendingSince = tick;
  processorRef.requestSources();
}

void DawCastEditor::updateMicButton() {
  const auto q = processorRef.getQuickEdits();
  const auto dot = juce::String::fromUTF8("  \xc2\xb7  ");
  juce::String t;
  if (q.micSource == 2) {
    t = "DAW TRACK (SIDECHAIN)" + dot;
    t << (!processorRef.isSidechainConnected() ? "NOT ROUTED"
          : processorRef.isVoiceSignal()        ? "SIGNAL"
                                                : "ROUTED");
  } else if (q.micSource == 1 && q.micDevice.isNotEmpty()) {
    t = q.micDevice.toUpperCase();
    if (q.micChannel >= 0) {
      juce::String in = "INPUT " + juce::String(q.micChannel + 1);
      for (const auto &m : processorRef.getMics())
        if (m["name"].toString() == q.micDevice)
          if (auto *ins = m["inputs"].getArray(); ins != nullptr && q.micChannel < ins->size())
            in = (*ins)[q.micChannel].toString().toUpperCase();
      t << dot << in;
    }
  } else {
    t = "MIC OFF";
  }
  if (t != micButton.getButtonText())
    micButton.setButtonText(t); // the button draws its own chevron
  duckControl.setAlpha(q.micSource == 0 ? 0.5f : 1.0f);
  micGainSlider.setAlpha(q.micSource == 0 ? 0.5f : 1.0f);
}

namespace {
/** Brand kit editor (CallOutBox): name, tagline, @handle, socials, accent, logo. */
class KitEditor : public juce::Component {
public:
  KitEditor(const dawcast::BrandKit &k, const juce::String &markLogo,
            std::function<void(const dawcast::BrandKit &)> onSave)
      : kit(k), save(std::move(onSave)) {
    auto field = [this](juce::TextEditor &e, const juce::String &text, const juce::String &hint) {
      e.setColour(juce::TextEditor::backgroundColourId, colours::paper);
      e.setColour(juce::TextEditor::textColourId, colours::ink);
      e.setColour(juce::TextEditor::outlineColourId, colours::line);
      e.setFont(fonts::sans(14.0f));
      e.setIndents(8, 6);
      e.setText(text, false); // after colour + font: TextEditor applies them to new text only
      e.setTextToShowWhenEmpty(hint, colours::inkSoft);
      addAndMakeVisible(e);
    };
    field(nameE, k.name, "Name, e.g. Otis Kanno");
    field(tagE, k.tagline, "Tagline");
    field(handleE, k.handle, "@handle");
    field(socialsE, k.socials, "Socials");
    tagE.setTextToShowWhenEmpty(juce::String::fromUTF8("Tagline, e.g. Producer \xc2\xb7 Bitwig"), colours::inkSoft);
    socialsE.setTextToShowWhenEmpty(juce::String::fromUTF8("Socials, e.g. YouTube \xc2\xb7 TikTok \xc2\xb7 IG"), colours::inkSoft);
    accent.setColour(k.accent);
    accent.onChange = [this](juce::uint32 c) { kit.accent = c; repaint(); };
    addAndMakeVisible(accent);
    mark = markLogo;
    if (kit.logo.isEmpty())
      kit.logo = markLogo; // start with the logo you already added under MARK
    loadLogo();
    // LOGO: use the one you already uploaded (MARK), add a new one, or none.
    logoB.onClick = [this] {
      juce::PopupMenu m;
      m.addItem(1, "Use my MARK logo", mark.isNotEmpty() && juce::File(mark).existsAsFile(), kit.logo.isNotEmpty() && kit.logo == mark);
      m.addItem(2, "Add a logo (PNG or JPG)...");
      m.addItem(3, "No logo", true, kit.logo.isEmpty());
      m.setLookAndFeel(&getLookAndFeel());
      m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&logoB),
                      [safe = juce::Component::SafePointer<KitEditor>(this)](int id) {
                        if (safe == nullptr || id <= 0)
                          return;
                        if (id == 1)
                          safe->kit.logo = safe->mark;
                        else if (id == 3)
                          safe->kit.logo = {};
                        else {
                          safe->chooser = std::make_unique<juce::FileChooser>("Kit logo (transparent PNG works best)",
                                                                             juce::File(), "*.png;*.jpg;*.jpeg");
                          safe->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                                     [safe](const juce::FileChooser &fc) {
                                                       if (safe == nullptr || !fc.getResult().existsAsFile())
                                                         return;
                                                       safe->kit.logo = fc.getResult().getFullPathName();
                                                       safe->loadLogo();
                                                     });
                          return;
                        }
                        safe->loadLogo();
                      });
    };
    addAndMakeVisible(logoB);
    saveB.onClick = [this] {
      kit.name = nameE.getText().trim();
      kit.tagline = tagE.getText().trim();
      kit.handle = handleE.getText().trim();
      kit.socials = socialsE.getText().trim();
      if (kit.name.isEmpty())
        kit.name = kit.handle.isNotEmpty() ? kit.handle : juce::String("My kit");
      auto cb = save;
      const auto k2 = kit;
      if (auto *box = findParentComponentOfClass<juce::CallOutBox>())
        box->dismiss();
      if (cb)
        cb(k2);
    };
    addAndMakeVisible(saveB);
    setSize(360, 300);
  }
  void loadLogo() {
    const juce::File f(kit.logo);
    logoImg = f.existsAsFile() ? juce::ImageFileFormat::loadFrom(f) : juce::Image();
    logoB.setButtonText(logoImg.isValid() ? juce::String("LOGO") : juce::String("ADD LOGO"));
    repaint();
  }
  void paint(juce::Graphics &g) override {
    g.fillAll(colours::paper);
    { // logo thumbnail on the card colour (checkered), the way it will sit on the intro / end card
      const juce::Rectangle<float> box(132.0f, 252.0f, 56.0f, 32.0f);
      g.saveState();
      g.reduceClipRegion(box.toNearestInt());
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 7; ++x) {
          const auto panel = juce::Colour(kit.panel);
          g.setColour(((x + y) & 1) ? panel.brighter(0.25f) : panel);
          g.fillRect(box.getX() + x * 8.0f, box.getY() + y * 8.0f, 8.0f, 8.0f);
        }
      if (logoImg.isValid())
        g.drawImage(logoImg, box.reduced(3.0f), juce::RectanglePlacement::centred);
      g.restoreState();
      g.setColour(colours::line);
      g.drawRect(box, 1.0f);
    }
    g.setColour(colours::accent);
    g.setFont(fonts::label(18.0f));
    g.drawText("BRAND KIT", 14, 8, 200, 24, juce::Justification::centredLeft);
    g.setColour(colours::inkMuted);
    g.setFont(fonts::label(12.5f));
    g.drawText("ACCENT", 14, 214, 80, 20, juce::Justification::centredLeft);
  }
  void resized() override {
    int y = 38;
    for (auto *e : {&nameE, &tagE, &handleE, &socialsE}) {
      e->setBounds(14, y, getWidth() - 28, 30);
      y += 36;
    }
    accent.setBounds(90, 212, getWidth() - 104, 24);
    logoB.setBounds(14, 252, 110, 32);
    saveB.setBounds(getWidth() - 134, 252, 120, 32);
  }

private:
  dawcast::BrandKit kit;
  std::function<void(const dawcast::BrandKit &)> save;
  juce::TextEditor nameE, tagE, handleE, socialsE;
  dawcast::ui::SwatchRow accent;
  dawcast::ui::OutlineButton logoB{"LOGO", false}, saveB{"SAVE KIT", false};
  std::unique_ptr<juce::FileChooser> chooser;
  juce::String mark;
  juce::Image logoImg;
};
} // namespace

std::unique_ptr<juce::Component> DawCastEditor::makeKitEditor(const dawcast::BrandKit &kit, const juce::String &markLogo,
                                                              std::function<void(const dawcast::BrandKit &)> onSave) {
  return std::make_unique<KitEditor>(kit, markLogo, std::move(onSave));
}

void DawCastEditor::updateExtraControls() {
  const auto q = processorRef.getQuickEdits();
  clicksControl.setSelectedIndex(q.clickRipples ? 1 : 0);
  camBgControl.setSelectedIndex(juce::jlimit(0, 3, q.camBg));
  camBgSwatches.setColour(dawcast::ui::SwatchRow::palette()[(size_t)juce::jlimit(0, 7, q.camBgColour)]);
  camBgImageButton.setButtonText(q.camBgImage.isNotEmpty() ? juce::String::fromUTF8("IMAGE \xe2\x9c\x93")
                                                           : juce::String("IMAGE"));
  const auto kit = dawcast::brandKitNamed(q.brandKit);
  kitButton.setButtonText(q.brandKit.isEmpty() ? juce::String("NO KIT") : ("KIT: " + q.brandKit).toUpperCase());
  lowerThirdTag.setToggleState(q.lowerThird, juce::dontSendNotification);
  introTag.setToggleState(q.brandIntro, juce::dontSendNotification);
  outroTag.setToggleState(q.brandOutro, juce::dontSendNotification);
  for (auto *c : std::initializer_list<juce::Component *>{&lowerThirdTag, &introTag, &outroTag, &kitPreviewLink})
    c->setAlpha(q.brandKit.isEmpty() ? 0.45f : 1.0f);
  kitPreviewLink.setEnabled(q.brandKit.isNotEmpty());
  if (kit.logo != kitLogoPath) {
    kitLogoPath = kit.logo;
    const juce::File f(kitLogoPath);
    kitLogoImage = f.existsAsFile() ? juce::ImageFileFormat::loadFrom(f) : juce::Image();
  }
  masterControl.setSelectedIndex(q.keepMaster ? 1 : 0);
  safeZoneControl.setSelectedIndex(q.safeZones ? 1 : 0);
}

void DawCastEditor::showKitMenu() {
  const auto kits = dawcast::brandKits();
  const auto q = processorRef.getQuickEdits();
  juce::PopupMenu menu, del;
  menu.addItem(1, "No kit", true, q.brandKit.isEmpty());
  for (int i = 0; i < kits.size(); ++i) {
    menu.addItem(100 + i, kits[i].name, true, kits[i].name == q.brandKit);
    del.addItem(300 + i, kits[i].name);
  }
  menu.addSeparator();
  menu.addItem(2, "New kit...");
  if (q.brandKit.isNotEmpty())
    menu.addItem(3, "Edit \"" + q.brandKit + "\"...");
  if (!kits.isEmpty())
    menu.addSubMenu("Delete", del);
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&kitButton),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this), kits](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       if (id == 1)
                         safe->editQuick([](dawcast::QuickEdits &qq) { qq.brandKit = {}; });
                       else if (id >= 100 && id < 300) {
                         const auto n = kits[id - 100].name;
                         safe->editQuick([n](dawcast::QuickEdits &qq) { qq.brandKit = n; });
                       } else if (id == 2)
                         safe->editKit({});
                       else if (id == 3)
                         safe->editKit(safe->processorRef.getQuickEdits().brandKit);
                       else if (id >= 300) {
                         auto list = kits;
                         const auto gone = list[id - 300].name;
                         list.remove(id - 300);
                         dawcast::storeBrandKits(list);
                         if (safe->processorRef.getQuickEdits().brandKit == gone)
                           safe->editQuick([](dawcast::QuickEdits &qq) { qq.brandKit = {}; });
                       }
                       safe->updateExtraControls();
                       safe->refreshPreview();
                     });
}

void DawCastEditor::editKit(const juce::String &name) {
  auto kit = name.isEmpty() ? dawcast::BrandKit{} : dawcast::brandKitNamed(name);
  if (name.isEmpty()) { // a new kit starts from your mark
    const auto q = processorRef.getQuickEdits();
    kit.handle = q.watermarkText.trim().startsWith("@") ? q.watermarkText.trim() : juce::String();
  }
  auto ed = makeKitEditor(kit, processorRef.getQuickEdits().watermarkLogo,
                                        [safe = juce::Component::SafePointer<DawCastEditor>(this), name](const dawcast::BrandKit &k) {
                                          if (safe == nullptr)
                                            return;
                                          dawcast::saveBrandKit(k, name);
                                          safe->editQuick([k](dawcast::QuickEdits &qq) { qq.brandKit = k.name; });
                                          safe->updateExtraControls();
                                          safe->refreshPreview();
                                        });
  ed->setLookAndFeel(&getLookAndFeel());
  juce::CallOutBox::launchAsynchronously(std::move(ed), kitButton.getScreenBounds(), nullptr);
}

void DawCastEditor::showMicMenu() {
  const auto mics = processorRef.getMics();
  const auto q = processorRef.getQuickEdits();
  juce::PopupMenu menu;
  menu.addSectionHeader("YOUR VOICE IN THE TAKE");
  menu.addItem(1, "Off", true, q.micSource == 0);
  menu.addItem(2, "From a DAW track (sidechain)", true, q.micSource == 2);
  menu.addSectionHeader("OR AN AUDIO INPUT");
  // id = 1000 + device * 100 + (channel + 1); channel -1 = default inputs mixed
  for (int d = 0; d < juce::jmin(80, mics.size()); ++d) {
    const auto &m = mics.getReference(d);
    const juce::String name = m.isObject() ? m["name"].toString() : m.toString();
    const auto *ins = m["inputs"].getArray();
    const bool isCur = q.micSource == 1 && name == q.micDevice;
    if (ins == nullptr || ins->size() <= 1) {
      menu.addItem(1000 + d * 100, name, true, isCur);
      continue;
    }
    juce::PopupMenu sub;
    for (int c = 0; c < juce::jmin(98, ins->size()); ++c) {
      juce::String label = (*ins)[c].toString();
      if (label.isEmpty())
        label = "Input " + juce::String(c + 1);
      sub.addItem(1000 + d * 100 + c + 1, label, true, isCur && q.micChannel == c);
    }
    sub.addSeparator();
    sub.addItem(1000 + d * 100, "Inputs 1 + 2 mixed", true, isCur && q.micChannel < 0);
    menu.addSubMenu(name, sub, true, nullptr, isCur);
  }
  if (q.micSource == 1 && q.micDevice.isNotEmpty() &&
      std::none_of(mics.begin(), mics.end(), [&](const juce::var &m) {
        return (m.isObject() ? m["name"].toString() : m.toString()) == q.micDevice;
      }))
    menu.addItem(-1, q.micDevice + "  (not connected)", false, true);
  if (mics.isEmpty())
    menu.addItem(-1, "No audio inputs found", false);
  menu.setLookAndFeel(&getLookAndFeel());
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&micButton),
                     [safe = juce::Component::SafePointer<DawCastEditor>(this), mics](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       safe->editQuick([&](dawcast::QuickEdits &qq) {
                         if (id == 1) {
                           qq.micSource = 0;
                         } else if (id == 2) {
                           qq.micSource = 2;
                         } else if (id >= 1000) {
                           const int d = (id - 1000) / 100, c = (id - 1000) % 100 - 1;
                           const auto &m = mics.getReference(d);
                           qq.micSource = 1;
                           qq.micDevice = m.isObject() ? m["name"].toString() : m.toString();
                           qq.micChannel = c;
                         }
                       });
                       safe->updateMicButton();
                       if (id == 2 && !safe->processorRef.isSidechainConnected())
                         safe->processorRef.showStatus(
                             "Now route your vocal track into DawBS's sidechain. In Bitwig: open DawBS on the "
                             "master, click the sidechain selector in its device header and pick the vocal track.");
                     });
}

void DawCastEditor::showSourceMenu(PendingMenu which) {
  if (which == PendingMenu::Mic) {
    showMicMenu();
    return;
  }
  juce::Array<juce::var> windows, cameras;
  int serial = 0;
  processorRef.getSources(windows, cameras, serial);
  const bool wantWindows = which == PendingMenu::Window;

  juce::PopupMenu menu;
  const auto displays = processorRef.getDisplays();
  if (which == PendingMenu::Display) {
    menu.addSectionHeader("RECORD WHICH SCREEN?");
    menu.addItem(1000, "The screen your DAW is on (automatic)", true, processorRef.getDisplayId() == 0);
    for (int i = 0; i < displays.size(); ++i) {
      const auto &d = displays.getReference(i);
      const juce::String label = d["name"].toString() + "  (" + d["w"].toString() +
                                 juce::String::fromUTF8(" \xc3\x97 ") + d["h"].toString() + ")" +
                                 ((bool)d["main"] ? "  menu bar" : "");
      menu.addItem(1001 + i, label, true, (juce::int64)d["id"] == processorRef.getDisplayId());
    }
  } else if (wantWindows) {
    menu.addSectionHeader("RECORD WHICH WINDOW?");
    for (int i = 0; i < windows.size(); ++i) {
      const auto &w = windows.getReference(i);
      juce::String label = w["app"].toString();
      if (w["title"].toString().isNotEmpty())
        label << juce::String::fromUTF8(" \xe2\x80\x94 ") << w["title"].toString().substring(0, 60);
      menu.addItem(i + 1, label, true, (juce::int64)w["id"] == processorRef.getWindowId());
    }
    if (windows.isEmpty())
      menu.addItem(-1, "No windows found (check Screen Recording permission)", false);
  } else {
    menu.addSectionHeader(which == PendingMenu::OverlayCamera ? "CAMERA FOR THE BUBBLE"
                                                              : "RECORD WHICH CAMERA?");
    for (int i = 0; i < cameras.size(); ++i) {
      const auto &c = cameras.getReference(i);
      menu.addItem(i + 1, c["name"].toString(), true, c["id"].toString() == processorRef.getCameraId());
    }
    if (cameras.isEmpty())
      menu.addItem(-1, "No cameras found", false);
  }

  const bool forOverlay = which == PendingMenu::OverlayCamera;
  auto *target = forOverlay ? static_cast<juce::Component *>(&overlaySourceControl)
                            : static_cast<juce::Component *>(&captureControl);
  menu.setLookAndFeel(&getLookAndFeel()); // light menu, not JUCE's dark default
  menu.showMenuAsync(
      juce::PopupMenu::Options().withTargetComponent(target),
      [safe = juce::Component::SafePointer<DawCastEditor>(this), which, windows, cameras,
       displays, forOverlay](int id) {
        if (safe == nullptr)
          return;
        auto &self = *safe;
        if (which == PendingMenu::Display) {
          if (id >= 1000) {
            if (id == 1000) {
              self.processorRef.setDisplay(0, {});
            } else {
              const auto &d = displays.getReference(id - 1001);
              self.processorRef.setDisplay((juce::int64)d["id"], d["name"].toString());
            }
            self.livePreview.setFrame({});
            self.lastPreviewSerial = -1;
            self.processorRef.setPreviewWanted(true);
          }
          self.updateSourceDetail();
          self.refreshPreview();
          return;
        }
        if (id <= 0) { // cancelled: back to the previous choice
          self.captureControl.setSelectedIndex(self.lastCaptureIndex);
          self.overlaySourceControl.setSelectedIndex(self.lastOverlayIndex);
          self.refreshPreview();
          return;
        }
        if (which == PendingMenu::Window) {
          const auto &w = windows.getReference(id - 1);
          juce::String label = w["app"].toString();
          if (w["title"].toString().isNotEmpty())
            label << juce::String::fromUTF8(" \xe2\x80\x94 ") << w["title"].toString();
          self.processorRef.setWindow((juce::int64)w["id"], label);
          self.lastCaptureIndex = 2;
          self.processorRef.setCaptureMode("window");
          self.captureControl.setSelectedIndex(2);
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
  const auto arrow = juce::String::fromUTF8("  \xe2\x80\xba");
  const int i = captureControl.getSelectedIndex();
  juce::String text;
  if (i == 1)
    text = "THIS DAW'S WINDOWS";
  else if (i == 0)
    text = (processorRef.getDisplayId() != 0 ? processorRef.getDisplayLabel().toUpperCase()
                                             : juce::String("THE SCREEN YOUR DAW IS ON")) + arrow;
  else if (i == 2)
    text = (processorRef.getWindowLabel().isNotEmpty() ? processorRef.getWindowLabel().toUpperCase()
                                                       : juce::String("CHOOSE A WINDOW")) + arrow;
  else
    text = (processorRef.getCameraLabel().isNotEmpty() ? processorRef.getCameraLabel().toUpperCase()
                                                       : juce::String("CHOOSE A CAMERA")) + arrow;
  sourceDetail.setButtonText(text);

  const int o = overlaySourceControl.getSelectedIndex();
  const juce::File f(processorRef.getOverlayFile());
  juce::String ov;
  if (o == 0)
    ov = "NO OVERLAY";
  else if (o == 1)
    ov = (processorRef.getCaptureMode() == "camera")
             ? juce::String("CAMERA IS ALREADY THE MAIN SOURCE")
             : "CAM: " + processorRef.getCameraLabel().toUpperCase() + arrow;
  else
    ov = (f.existsAsFile() ? f.getFileName().toUpperCase() : juce::String("CHOOSE A FILE")) + arrow;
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

void DawCastEditor::applyPreviewState(LivePreview &live, FramePreview &out) {
  int w = 1920, h = 1080;
  processorRef.getOutputSize(w, h);
  const auto q = processorRef.getQuickEdits();
  const bool fill = processorRef.getFramingFill();
  const dawcast::CropBox box{processorRef.getCropCentreX(), processorRef.getCropCentreY(),
                             processorRef.getCropZoom()};
  live.setFormat(w, h);
  live.setFill(fill);
  live.setCrop(box);
  live.setFollow(fill && processorRef.getFollowMouse());
  live.setSnap(fill && processorRef.getSnapToGrid());
  out.setFormat(w, h);
  out.setFill(fill);
  out.setPlatform(q.platform);
  out.setSafeZones(q.safeZones);
  out.setCaption(processorRef.getOverlayText(), processorRef.getTextStyle());

  dawcast::PipSettings pip;
  pip.enabled = processorRef.getPipEnabled();
  pip.corner = processorRef.getPipCorner();
  pip.size = DawCastProcessor::pipSizeFraction(processorRef.getPipSize());
  pip.circle = processorRef.getPipCircle();
  pip.cutout = processorRef.getQuickEdits().pipCutout && processorRef.getOverlaySource() == "camera";
  pip.posX = processorRef.getPipPosX();
  pip.posY = processorRef.getPipPosY();
  const juce::String src = processorRef.getOverlaySource();
  const juce::Image still = processorRef.getOverlayImage();
  pip.aspect = src == "image" && still.isValid()
                   ? juce::jlimit(0.3, 1.8, (double)still.getHeight() / juce::jmax(1, still.getWidth()))
               : src == "video" ? 0.5625
                                : 0.75;
  pip.fit = src != "camera" && !pip.circle;
  out.setPip(pip, src == "image" ? still : processorRef.getPipPreviewFrame());

  out.setVisualizer(q.visStyle != 0 || q.reactiveFx().any() ? &previewVis : nullptr);
  out.setReactive(q.reactiveFx());
  out.setSnap(q.layerSnap);
  out.setWatermark(q.watermarkText, logoImage, q.watermarkCorner, q.watermarkOpacity, q.wmX, q.wmY);
  {
    const auto kit = dawcast::brandKitNamed(q.brandKit);
    out.setBrand(kit, kitLogoImage, q.brandKit.isNotEmpty() && q.lowerThird && !kit.isEmpty());
  }
  int serial = 0;
  out.setSource(previewFrame(serial), box);
}

void DawCastEditor::updatePipThumbnail() {
  // Only the bubble's picture: a full refreshPreview() also resets the crop,
  // which made the follow-mouse preview jump back and forth.
  dawcast::PipSettings pip;
  pip.enabled = processorRef.getPipEnabled();
  pip.corner = processorRef.getPipCorner();
  pip.size = DawCastProcessor::pipSizeFraction(processorRef.getPipSize());
  pip.circle = processorRef.getPipCircle();
  pip.cutout = processorRef.getQuickEdits().pipCutout && processorRef.getOverlaySource() == "camera";
  pip.posX = processorRef.getPipPosX();
  pip.posY = processorRef.getPipPosY();
  const juce::String src = processorRef.getOverlaySource();
  pip.aspect = src == "video" ? 0.5625 : 0.75;
  pip.fit = src != "camera" && !pip.circle;
  const auto thumb = processorRef.getPipPreviewFrame();
  outputPreview.setPip(pip, thumb);
  if (popout != nullptr)
    popout->body.out.setPip(pip, thumb);
}

void DawCastEditor::refreshPreview() {
  const auto q = processorRef.getQuickEdits();
  dawcast::VisualizerSettings vs;
  vs.style = q.visStyle;
  vs.position = q.visPosition;
  vs.colour = q.visColour;
  vs.customY = q.visY;
  const auto &cur = previewVis.getSettings();
  if (vs.style != cur.style || vs.position != cur.position || vs.colour != cur.colour ||
      vs.customY != cur.customY)
    previewVis.configure(vs, processorRef.getCurrentSampleRate());
  applyPreviewState(livePreview, outputPreview);
  if (!(processorRef.getFramingFill() && processorRef.getFollowMouse()))
    followCrop = livePreview.getCrop();
  else { // keep the follow animation where it is (no jump back to the box)
    followCrop.zoom = processorRef.getCropZoom();
    livePreview.showCropPosition(followCrop);
    int serial = 0;
    outputPreview.setSource(previewFrame(serial), followCrop);
  }
  if (popout != nullptr)
    applyPreviewState(popout->body.live, popout->body.out);
  { // the output preview's width follows the format's shape
    int w = 0, h = 0;
    processorRef.getOutputSize(w, h);
    if (w != laidOutW || h != laidOutH) {
      laidOutW = w;
      laidOutH = h;
      layoutContent();
      content.repaint();
    }
  }
  content.repaint(footerArea);
  content.repaint(outputInfoArea);
}

void DawCastEditor::showFolderMenu() {
  const juce::String current = processorRef.getOutputPath();
  juce::PopupMenu menu;
  const char *names[] = {"Movies", "Desktop", "Downloads"};
  for (int i = 1; i <= 3; ++i)
    menu.addItem(i, names[i - 1], true, current == pathForPreset(i).getFullPathName());
  menu.addSeparator();
  menu.addItem(4, "Choose folder...");
  menu.setLookAndFeel(&getLookAndFeel()); // light menu, not JUCE's dark default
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

juce::Image DawCastEditor::previewFrame(int &serial) const {
  const juce::Image f = processorRef.getPreviewFrame(serial);
  const auto q = processorRef.getQuickEdits();
  const dawcast::SourceCrop sc{q.cropL, q.cropT, q.cropR, q.cropB};
  if (!f.isValid() || !sc.active())
    return f;
  const auto r = sc.apply(f.getWidth(), f.getHeight());
  return f.getClippedImage({r.x, r.y, r.w, r.h}); // shares the pixels, no copy
}

void DawCastEditor::updateFolderButton() {
  const juce::String path = processorRef.getOutputPath();
  const juce::String home =
      juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
  folderButton.setButtonText(path.startsWith(home) ? "~" + path.substring(home.length()) : path);
  folderButton.setTooltip(path);
}

bool DawCastEditor::keyPressed(const juce::KeyPress &key) {
  // (A text box being edited keeps Cmd+Z for its own typing.)
  if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z') {
    if (key.getModifiers().isShiftDown())
      processorRef.redo();
    else
      processorRef.undo();
    return true;
  }
  return false;
}

void DawCastEditor::syncAllFromProcessor() {
  const auto q = processorRef.getQuickEdits();
  overlayShapeControl.setSelectedIndex(q.pipCutout ? 2 : processorRef.getPipCircle() ? 0 : 1);
  updateExtraControls();
  overlayCornerControl.setSelectedIndex(processorRef.getPipCorner());
  overlaySizeControl.setSelectedIndex(processorRef.getPipSize() - 1);
  gainSlider.setValue(processorRef.getInputGainDb(), juce::dontSendNotification);
  limitTag.setToggleState(processorRef.getLimiter(), juce::dontSendNotification);
  const float edges[] = {q.cropL, q.cropR, q.cropT, q.cropB};
  for (int i = 0; i < 4; ++i)
    edgeSliders[(size_t)i].setValue(edges[i], juce::dontSendNotification);
  snapTag.setToggleState(processorRef.getSnapToGrid(), juce::dontSendNotification);
  keysControl.setSelectedIndex(juce::jlimit(0, 3, q.hotkeys));
  followDawTag.setToggleState(q.followDaw, juce::dontSendNotification);
  visSwatches.setColour(q.visColour);
  fontSelector.setFont(processorRef.getTextStyle().font);
  {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    const bool tall = dawcast::isTallFormat(w, h);
    const float y = processorRef.getTextStyle().posY;
    placeControl.setSelectedIndex(std::abs(y - dawcast::TextStyle::presetY(0, tall)) < 0.02f ? 0
                                  : std::abs(y - 0.5f) < 0.02f                               ? 1
                                                                                             : 2);
  }
  if (overlayEditor.getText() != processorRef.getOverlayText())
    overlayEditor.setText(processorRef.getOverlayText(), juce::dontSendNotification);
  if (nameEditor.getText() != q.fileName)
    nameEditor.setText(q.fileName, juce::dontSendNotification);
  syncMarkControls();
  syncControlsFromProcessor();
  lastPreviewSerial = -1;
  processorRef.setPreviewWanted(true); // the source may have changed
  updateSourceDetail();
  slowUpdate();
}

void DawCastEditor::timerCallback() {
  ++tick;
  if (tick % 3 == 0) { // ~10x a second: keep the undo history (and the DAW) up to date
    processorRef.pollEditHistory();
    if (processorRef.getRestoreSerial() != lastRestoreSerial) {
      lastRestoreSerial = processorRef.getRestoreSerial();
      syncAllFromProcessor();
    }
    undoLink.setEnabled(processorRef.canUndo());
    redoLink.setEnabled(processorRef.canRedo());
  }
  levelMeter.pushLevels(processorRef.takePeakLevel(0), processorRef.takePeakLevel(1));

  // Count-in display (the processor runs the countdown itself).
  if (processorRef.getCountdownEndMs() > 0 && tick % 3 == 0)
    slowUpdate();

  int serial = 0;
  const juce::Image frame = previewPausedForTake ? juce::Image() : previewFrame(serial);
  if (!previewPausedForTake && serial != lastPreviewSerial) {
    lastPreviewSerial = serial;
    livePreview.setFrame(frame);
    const bool following = processorRef.getFramingFill() && processorRef.getFollowMouse();
    outputPreview.setSource(frame, following ? followCrop : livePreview.getCrop());
    if (popout != nullptr) {
      popout->body.live.setFrame(frame);
      popout->body.out.setSource(frame, livePreview.getCrop());
    }
  }

  // Follow mouse: mirror the recorder's easing on the main display.
  if (!previewPausedForTake && processorRef.getFramingFill() && processorRef.getFollowMouse() &&
      livePreview.getFrame().isValid()) {
    const juce::String mode = processorRef.getCaptureMode();
    if (mode != "camera") {
      // The desktop area the preview shows (from the recorder: the right
      // screen, or the window); the mouse on another screen holds the frame.
      auto area = processorRef.getCaptureBounds().toFloat();
      if (area.isEmpty())
        if (auto *display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
          area = display->logicalBounds.toFloat();
      const auto m = juce::Desktop::getInstance().getMainMouseSource().getScreenPosition();
      if (!area.isEmpty() && area.contains(m)) {
        int w = 1080, h = 1920;
        processorRef.getOutputSize(w, h);
        const auto &f = livePreview.getFrame();
        followCrop.zoom = livePreview.getCrop().zoom;
        double omega = 8.5, dead = 0.09;
        dawcast::followParams(processorRef.getQuickEdits().followSpeed, omega, dead);
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const double dt = lastFollowMs > 0.0 ? (nowMs - lastFollowMs) / 1000.0 : 1.0 / 30.0;
        lastFollowMs = nowMs; // by real time, like the recorder
        const auto qc = processorRef.getQuickEdits();
        const dawcast::SourceCrop sc{qc.cropL, qc.cropT, qc.cropR, qc.cropB};
        followCrop = dawcast::followSpring(followCrop, followState, sc.mapX((m.x - area.getX()) / area.getWidth()),
                                           sc.mapY((m.y - area.getY()) / area.getHeight()), f.getWidth(),
                                           f.getHeight(), w, h, omega, dead, dt);
        livePreview.showCropPosition(followCrop);
        outputPreview.setSource(frame, followCrop);
        outputPreview.setCursor(qc.cursorHighlight, sc.mapX((m.x - area.getX()) / area.getWidth()),
                                sc.mapY((m.y - area.getY()) / area.getHeight()),
                                f.getWidth() / juce::jmax(1.0f, area.getWidth()), qc.clickRipples);
        if (popout != nullptr) {
          popout->body.live.showCropPosition(followCrop);
          popout->body.out.setSource(frame, followCrop);
        }
      }
    }
  }

  // Live audio → visualizer preview.
  const auto q = processorRef.getQuickEdits();
  if (!((q.cursorHighlight || q.clickRipples) && processorRef.getFollowMouse() && processorRef.getFramingFill()))
    outputPreview.setCursor(false, 0.5, 0.5);
  // EXTRA > CLICKS: a ripple in the preview when you click (mouse state, no permission).
  {
    const bool down = juce::ModifierKeys::getCurrentModifiersRealtime().isLeftButtonDown();
    if (down && !mouseWasDown)
      lastClickMs = juce::Time::getMillisecondCounter();
    mouseWasDown = down;
    const double age = (juce::Time::getMillisecondCounter() - lastClickMs) / 1000.0;
    outputPreview.setRipple(q.clickRipples && lastClickMs != 0 && age < 0.45 ? age : -1.0);
  }
  // EXTRA > BRAND KIT: play the intro, then the end card, in the output preview.
  if (kitPreviewStartMs > 0.0) {
    const double t = (juce::Time::getMillisecondCounterHiRes() - kitPreviewStartMs) / 1000.0;
    const auto kit = dawcast::brandKitNamed(q.brandKit);
    if (t < dawcast::brand::kIntroSeconds)
      outputPreview.setBrand(kit, kitLogoImage, false, 1, t);
    else if (t < dawcast::brand::kIntroSeconds + dawcast::brand::kEndSeconds)
      outputPreview.setBrand(kit, kitLogoImage, false, 2, t - dawcast::brand::kIntroSeconds);
    else {
      kitPreviewStartMs = 0.0;
      refreshPreview();
    }
  }
  if (!previewPausedForTake && (q.visStyle != 0 || q.reactiveFx().any())) {
    previewSide.resize(previewSamples.size());
    processorRef.copyPreviewAudio(previewSamples.data(), (int)previewSamples.size(), previewSide.data());
    previewVis.analyse(previewSamples.data(), (int)previewSamples.size(), 1.0 / 30.0, previewSide.data());
    outputPreview.repaint();
    if (popout != nullptr)
      popout->body.out.repaint();
  }

  if (!previewPausedForTake && processorRef.getPipEnabled() && processorRef.getOverlaySource() != "image" &&
      tick % 3 == 0)
    updatePipThumbnail(); // live overlay thumbnail (~10 fps); leaves the crop alone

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

  if (tick % 120 == 1) // DAW project name for file names (every ~4 s)
    processorRef.requestSessionInfo();
  if (tick % 5 == 0)
    slowUpdate();
}

void DawCastEditor::slowUpdate() {
  if (page == kRecordPage)
    updateMicButton(); // sidechain: not routed / routed / signal
  const bool rec = processorRef.isRecording();
  const bool stopping = processorRef.isStopping();
  const bool ready = processorRef.isRecorderReady();
  const bool pausedNow = processorRef.isPaused();
  const bool counting = processorRef.getCountdownEndMs() > 0;
  const bool connected = processorRef.getIPCClient().isConnected();
  const auto q = processorRef.getQuickEdits();


  recordButton.setRecording(rec || counting);
  recordButton.setLiveState(rec && !stopping && !pausedNow && !counting, rec && pausedNow && !stopping);
  recordButton.setEnabled((rec && !stopping) || (ready && !rec));
  pauseLink.setVisible(rec && !stopping);
  pauseLink.setButtonText(pausedNow ? juce::String::fromUTF8("\xe2\x96\xb6 RESUME")
                                      : juce::String::fromUTF8("\xe2\x9d\x9a\xe2\x9d\x9a PAUSE"));

  // Live preview while recording: Live / Freeze / Off (Freeze + Off stop the
  // recorder's preview capture for the take, saving CPU + memory).
  processorRef.refreshPreviewStream();
  previewPausedForTake = rec && q.recPreview != 0;
  {
    static const char *modes[] = {"LIVE", "FREEZE", "OFF"};
    recPreviewLink.setButtonText(juce::String("REC: ") + modes[juce::jlimit(0, 2, q.recPreview)] +
                                 juce::String::fromUTF8(" \xe2\x96\xbe"));
  }
  if (previewPausedForTake && q.recPreview == 2 && livePreview.getFrame().isValid()) {
    livePreview.setFrame({}); // Off: drop the picture (and its memory) for the take
    if (popout != nullptr)
      popout->body.live.setFrame({});
  }
  const juce::String previewMsg = processorRef.getPreviewMessage();
  livePreview.setMessage(previewPausedForTake && q.recPreview == 2
                             ? juce::String("Preview off while recording (saves CPU). It comes back when you stop.")
                         : previewMsg.isNotEmpty() ? previewMsg
                         : connected ? juce::String("Starting the preview...")
                                     : juce::String("Starting the recorder..."));
  livePreview.setLocked(rec);

  // File name placeholder follows the session + tempo.
  const juce::String autoName = processorRef.autoFileBase();
  if (autoName != autoNameShown) {
    autoNameShown = autoName;
    nameEditor.setTextToShowWhenEmpty(autoName, colours::inkMuted);
    nameEditor.repaint();
  }

  juce::String newTime;
  if (counting) {
    const auto left = (processorRef.getCountdownEndMs() - juce::Time::currentTimeMillis() + 999) / 1000;
    newTime = juce::String(juce::jmax<juce::int64>(1, left));
  } else {
    newTime = rec ? formatElapsed(processorRef.getElapsedMs()) : juce::String("00:00:00");
  }
  const juce::String newHint = counting   ? juce::String("GET READY / TAP TO CANCEL")
                               : stopping ? juce::String("FINISHING...")
                               : pausedNow ? juce::String("PAUSED")
                               : rec       ? juce::String("TAP TO STOP")
                               : ready     ? juce::String(q.followDaw ? "PRESS PLAY OR TAP" : "TAP TO RECORD")
                                           : juce::String("STARTING...");
  bool isErr = false;
  const juce::String newStatus = processorRef.getStatusMessage(isErr);
  if (newTime != timeText || newHint != hintText || newStatus != statusText || isErr != statusIsError) {
    const bool statusChanged = newStatus != statusText || isErr != statusIsError;
    timeText = newTime;
    hintText = newHint;
    statusText = newStatus;
    statusIsError = isErr;
    // The clock ticks every second while recording: repaint just the band and
    // footer (and the status text when it changed), not the whole window.
    content.repaint(bandArea);
    content.repaint(footerArea);
    if (statusChanged)
      content.repaint(statusArea.getUnion(outputInfoArea));
  }
  showTakeLink.setVisible(!rec && !isErr && processorRef.getLastTake().existsAsFile());

  // Settings are locked during a take.
  const bool lock = rec || counting;
  const bool cameraMain = processorRef.getCaptureMode() == "camera";
  int w = 1080, h = 1920;
  processorRef.getOutputSize(w, h);
  const bool tall = dawcast::isTallFormat(w, h);
  for (auto *t : formatTiles)
    t->setEnabled(!lock);
  for (juce::Component *c : std::initializer_list<juce::Component *>{&freeTag, &freeWEditor, &freeHEditor, &drawLink, &cameraFileTag})
    c->setEnabled(!lock);
  for (juce::Component *c : std::initializer_list<juce::Component *>{
           &qualityControl, &framingControl, &captureControl, &codecControl, &fpsControl, &sizeModeControl, &folderButton,
           &trimControl, &overlaySourceControl, &visStyleControl, &watermarkEditor,
           &logoButton, &markSavedButton, &watermarkCornerControl, &fontSelector, &styleButton, &placeControl,
           &fadeControl, &countdownControl, &nameEditor,
           &wavTag, &fullFileTag, &groupTag, &highlightTag, &layerSnapTag, &audioFormatControl, &presetLink, &micButton, &duckControl, &micGainSlider})
    c->setEnabled(!lock);
  const bool cropEditable = processorRef.getFramingFill() && !processorRef.getFollowMouse();
  cropXSlider.setEnabled(!lock && cropEditable);
  containerControl.setEnabled(!lock && !processorRef.getUseProRes());
  for (auto &sl : edgeSliders)
    sl.setEnabled(!lock);
  cropYSlider.setEnabled(!lock && cropEditable);
  snapTag.setEnabled(!lock && processorRef.getFramingFill());
  appsControl.setEnabled(!lock);
  followDawTag.setEnabled(!lock);
  sourceDetail.setEnabled(!lock && captureControl.getSelectedIndex() != 1); // DAW has no menu
  const bool overlayOn = processorRef.getPipEnabled();
  overlayShapeControl.setEnabled(!lock && overlayOn);
  overlayCornerControl.setEnabled(!lock && overlayOn);
  overlaySizeControl.setEnabled(!lock && overlayOn);
  const int o = overlaySourceControl.getSelectedIndex();
  overlayDetail.setEnabled(!lock && (o >= 2 || (o == 1 && !cameraMain)));
  visPositionControl.setEnabled(!lock && dawcast::visHasArea(q.visStyle));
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
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory).getChildFile("DawBS");
  case 3:
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory)
        .getChildFile("Downloads/DawBS");
  default:
    return juce::File::getSpecialLocation(juce::File::userMoviesDirectory).getChildFile("DawBS");
  }
}

// ─── Painting ────────────────────────────────────────────────────

void DawCastEditor::paint(juce::Graphics &g) { g.fillAll(colours::paper); }

void DawCastEditor::paintContent(juce::Graphics &g) {
  g.fillAll(colours::paper);

  g.setColour(colours::line);
  g.fillRect(leftPanel.getX(), outputHeaderArea.getY() - 10, leftPanel.getWidth(), 1);
  for (int y : rowRules)
    g.fillRect(rightPanel.getX(), y, rightPanel.getWidth(), 1);
  g.setColour(colours::line.withMultipliedAlpha(0.7f));
  for (const auto &r : subRules) // dashed: a split inside a row, lighter than the row rules
    for (int x = r.getX(); x < r.getRight(); x += 6)
      g.fillRect(x, r.getY(), juce::jmin(3, r.getRight() - x), 1);
  g.setColour(colours::line);
  g.fillRect(rightPanel.getX(), tabsArea.getY() - 1, rightPanel.getWidth(), 1);

  // ── Left panel text
  g.setColour(colours::accent);
  g.setFont(fonts::label(21.0f));
  g.drawText("LIVE PREVIEW", previewHeaderArea, juce::Justification::centredLeft);
  g.setColour(colours::inkSoft);
  g.setFont(fonts::italic(15.5f));
  g.drawText(previewPausedForTake ? juce::String(processorRef.getQuickEdits().recPreview == 1
                                                     ? "Frozen while recording (saves CPU). Live again when you stop."
                                                     : "Off while recording (saves CPU).")
             : !processorRef.getFramingFill() ? juce::String("Fit: whole source, with bars.")
             : processorRef.getFollowMouse() ? juce::String("Follow: glides after your mouse. Scroll = zoom.")
                                             : juce::String("Drag the box. Scroll = zoom."),
             previewHintArea, juce::Justification::centredLeft, true);

  g.setColour(colours::accent);
  g.setFont(fonts::label(21.0f));
  g.drawText("OUTPUT", outputHeaderArea, juce::Justification::centredLeft);
  {
    int w = 1080, h = 1920;
    processorRef.getOutputSize(w, h);
    auto r = outputInfoArea;
    g.setColour(colours::ink);
    g.setFont(fonts::label(22.0f));
    g.drawText(juce::String(w) + juce::String::fromUTF8(" \xc3\x97 ") + juce::String(h), r.removeFromTop(28),
               juce::Justification::centredLeft);
    g.setColour(colours::inkSoft);
    g.setFont(fonts::label(15.5f));
    const auto q = processorRef.getQuickEdits();
    const bool perApp = q.platform == dawcast::kAllApps && dawcast::isTallFormat(w, h);
    g.drawFittedText(juce::String(q.fps) + juce::String::fromUTF8(" FPS \xc2\xb7 ") +
                   (processorRef.getUseProRes() && !perApp
                        ? juce::String("PRORES 422 HQ")
                        : juce::String(q.codec == dawcast::kCodecHEVC ? "H.265" : "H.264") +
                              juce::String::fromUTF8(" \xc2\xb7 ") + bitrateText(q, w, h)),
               r.removeFromTop(42), juce::Justification::topLeft, 2);
    {
      static const char *names[] = {"FOR ANY VERTICAL APP", "FOR TIKTOK", "FOR INSTAGRAM REELS",
                                    "FOR YOUTUBE SHORTS", "TIKTOK + REELS + SHORTS FILES",
                                    "FOR AN INSTAGRAM POST", "FOR AN INSTAGRAM STORY",
                                    "FOR YOUTUBE"};
      g.setColour(colours::accent);
      g.setFont(fonts::label(15.5f));
      g.drawFittedText(names[juce::jlimit(0, dawcast::kNumPlatforms - 1, q.platform)],
                       r.removeFromTop(40), juce::Justification::topLeft, 2);
    }
  }
  if (statusText.isNotEmpty()) {
    g.setColour(statusIsError ? colours::warn : colours::inkSoft);
    g.setFont(statusIsError ? fonts::sans(14.0f, true) : fonts::italic(14.0f));
    g.drawFittedText(statusText, statusArea, juce::Justification::topLeft, 9);
  }

  // ── Centre band
  g.setColour(colours::band);
  g.fillRect(bandArea);
  g.setColour(juce::Colours::white);
  g.setFont(fonts::label(40.0f));
  {
    auto r = wordmarkArea;
    g.drawText("DAW", r.removeFromTop(r.getHeight() / 2), juce::Justification::centred);
    g.drawText("BS", r, juce::Justification::centred);
  }
  { // camera logo under the wordmark (white mark, tinted with the band's text colour)
    static const juce::Image logo =
        juce::ImageCache::getFromMemory(dawcast::ui::logo::cameraPng, (int)dawcast::ui::logo::cameraPngSize);
    if (logo.isValid() && !logoArea.isEmpty()) {
      const auto box = logoArea.toFloat().withSizeKeepingCentre(
          juce::jmin((float)logoArea.getWidth() - 24.0f, logoArea.getHeight() * logo.getWidth() / (float)logo.getHeight()),
          (float)logoArea.getHeight());
      g.setOpacity(1.0f);
      g.drawImage(logo, box, juce::RectanglePlacement::centred);
    }
  }
  const bool counting = processorRef.getCountdownEndMs() > 0;
  g.setFont(counting ? fonts::label(30.0f) : fonts::label(25.0f, false));
  g.drawText(timeText, timeArea, juce::Justification::centred);
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.setFont(fonts::label(13.0f));
  g.drawFittedText(hintText, recHintArea, juce::Justification::centred, 2);
  g.setColour(juce::Colours::white.withAlpha(0.3f));
  g.fillRect(bandArea.getX() + 22, recHintArea.getBottom() + 34, bandArea.getWidth() - 44, 1);
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.setFont(fonts::label(13.0f));
  g.drawText("L   IN   R", meterLabelArea, juce::Justification::centred);
  {
    const float db = processorRef.getInputGainDb();
    const bool clip = processorRef.isClipping();
    g.setColour(clip ? juce::Colour(0xffff6b5a) : juce::Colours::white.withAlpha(0.85f));
    g.setFont(fonts::label(13.0f));
    g.drawText(clip ? juce::String("TOO HOT - LOWER GAIN")
                    : juce::String(db > 0 ? "+" : "") + juce::String(db, 1) + " dB",
               gainLabelArea, juce::Justification::centred);
    g.setColour(juce::Colours::white);
    g.setFont(fonts::label(15.0f));
    g.drawText("GAIN", gainTitleArea, juce::Justification::centred);
  }

  // ── Right panel row labels, small labels and explanations
  g.setColour(colours::accent);
  g.setFont(fonts::label(17.0f));
  for (const auto &l : rowLabels) // long ones ("ADDITIONAL EXPORTS") wrap onto two lines
    g.drawFittedText(l.first, l.second.withTrimmedRight(4), juce::Justification::centredLeft, 2, 0.7f);
  g.setFont(fonts::label(14.0f));
  for (const auto &l : smallLabels)
    g.drawText(l.first, l.second, juce::Justification::centredLeft);
  if (micGainSlider.isVisible() && !micGainValueArea.isEmpty()) {
    const double v = micGainSlider.getValue();
    g.drawText((v > 0.0 ? "+" : v < 0.0 ? juce::String::fromUTF8("\xe2\x88\x92") : juce::String()) +
                   juce::String(std::abs(v), 1) + " dB",
               micGainValueArea, juce::Justification::centredRight);
  }
  g.setColour(colours::inkSoft);
  g.setFont(fonts::italic(11.5f));
  for (const auto &h : rowHints)
    g.drawFittedText(h.first, h.second, juce::Justification::topLeft, 3);

  // ── Footer bar
  g.setColour(colours::footer);
  g.fillRect(footerArea);
  {
    auto r = footerArea.reduced(kPad, 0);
    g.setFont(fonts::label(16.0f, false));
    g.setColour(juce::Colours::white);
    juce::String left = juce::String(kVersion) + "  |  " +
                        juce::String(processorRef.getCurrentSampleRate() / 1000.0, 1) + " kHz";
    if (processorRef.getHostBpm() > 0)
      left << "  |  " << juce::roundToInt(processorRef.getHostBpm()) << " BPM";
    g.drawText(left, r, juce::Justification::centredLeft);

    const bool rec = processorRef.isRecording();
    const bool ready = processorRef.isRecorderReady();
    const juce::String state = processorRef.isStopping()          ? "FINISHING"
                               : processorRef.isPaused()          ? "PAUSED"
                               : counting                         ? "COUNTDOWN"
                               : rec                              ? "REC"
                               : ready                            ? "READY"
                                                                  : "STARTING";
    const auto stateFont = fonts::label(16.0f);
    const float sw = juce::GlyphArrangement::getStringWidth(stateFont, state);
    auto sr = r.removeFromRight((int)sw + 18);
    g.setColour(rec && !processorRef.isPaused() ? juce::Colour(0xffff6b5a)
                : ready                         ? colours::haint
                                                : colours::inkMuted);
    g.fillEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(
        {(float)sr.getX() + 4.0f, (float)sr.getCentreY()}));
    g.setColour(juce::Colours::white);
    g.setFont(stateFont);
    g.drawText(state, sr.withTrimmedLeft(14), juce::Justification::centredLeft);
  }
}

// ─── Layout ──────────────────────────────────────────────────────

void DawCastEditor::resized() {
  const float scale = (float)getWidth() / (float)kW;
  content.setBounds(0, 0, kW, kH);
  content.setTransform(juce::AffineTransform::scale(scale));
  if (getWidth() > 0)
    processorRef.setEditorWidth(getWidth());
  updateSizeLink();
  layoutContent();
}

void DawCastEditor::layoutContent() {
  auto all = juce::Rectangle<int>(0, 0, kW, kH);
  footerArea = all.removeFromBottom(kFooterH);
  sizeLink.setBounds(footerArea.getRight() - kPad - 130 - 120, footerArea.getY(), 120, kFooterH);
  skinLink.setBounds(sizeLink.getX() - 200, footerArea.getY(), 190, kFooterH);
  presetLink.setBounds(skinLink.getX() - 120, footerArea.getY(), 110, kFooterH);
  redoLink.setBounds(presetLink.getX() - 72, footerArea.getY(), 66, kFooterH);
  undoLink.setBounds(redoLink.getX() - 70, footerArea.getY(), 66, kFooterH);
  leftPanel = all.removeFromLeft(kLeftW);
  bandArea = all.removeFromLeft(kBandW);
  rightPanel = all;

  // ── Left panel
  {
    auto r = leftPanel.reduced(kPad, 0);
    r.removeFromTop(8);
    previewHeaderArea = r.removeFromTop(30);
    { // header: LIVE PREVIEW · REC: LIVE ▾ · ⤢ BIGGER PREVIEW, measured so they never overlap
      const auto w = [](const juce::String &t, float pt) {
        return juce::roundToInt(juce::GlyphArrangement::getStringWidth(fonts::label(pt), t)) + 6;
      };
      const int titleW = w("LIVE PREVIEW", 21.0f);
      const int popW = w(popoutLink.getButtonText(), 17.0f);
      const int recW = w(juce::String::fromUTF8("REC: FREEZE \xe2\x96\xbe"), 17.0f); // widest choice
      popoutLink.setBounds(previewHeaderArea.withTrimmedLeft(previewHeaderArea.getWidth() - popW));
      const int recX = juce::jmax(titleW, previewHeaderArea.getWidth() - popW - recW - 2); // next to BIGGER PREVIEW
      recPreviewLink.setBounds(previewHeaderArea.withTrimmedLeft(recX).withWidth(recW));
    }
    livePreview.setBounds(r.removeFromTop(164));
    r.removeFromTop(3);
    previewHintArea = r.removeFromTop(20);
    r.removeFromTop(8);
    // Output: the preview takes the section's full height (as big as the
    // live preview); a slim column beside it carries the details.
    auto bottom = r.withTrimmedBottom(8);
    int ow = 1080, oh = 1920;
    processorRef.getOutputSize(ow, oh);
    const int maxW = bottom.getWidth() - 150;
    const int pw = juce::jlimit(150, maxW, juce::roundToInt(bottom.getHeight() * (double)ow / juce::jmax(1, oh)));
    const int ph = juce::jmin(bottom.getHeight(), juce::roundToInt(pw * (double)oh / juce::jmax(1, ow)));
    outputPreview.setBounds(bottom.removeFromLeft(pw).withHeight(ph));
    bottom.removeFromLeft(12);
    outputHeaderArea = bottom.removeFromTop(30);
    outputInfoArea = bottom.removeFromTop(112);
    bottom.removeFromTop(4);
    showTakeLink.setBounds(bottom.removeFromBottom(24).withWidth(juce::jmin(150, bottom.getWidth())));
    statusArea = bottom;
  }

  // ── Band
  {
    auto r = bandArea.reduced(10, 0);
    r.removeFromTop(16);
    wordmarkArea = r.removeFromTop(82);
    r.removeFromTop(2);
    logoArea = r.removeFromTop(38);
    r.removeFromTop(6);
    timeArea = r.removeFromTop(30);
    r.removeFromTop(10);
    recordButton.setBounds(r.removeFromTop(92).withSizeKeepingCentre(92, 92));
    r.removeFromTop(6);
    recHintArea = r.removeFromTop(30);
    pauseLink.setBounds(r.removeFromTop(26).withSizeKeepingCentre(104, 24));
    r.removeFromTop(24);
    gainLabelArea = r.removeFromBottom(18);
    auto gainRow = r.removeFromBottom(54);
    gainSlider.setBounds(gainRow.removeFromLeft(58));
    gainRow.removeFromLeft(4);
    gainTitleArea = gainRow.removeFromTop(gainRow.getHeight() / 2);
    limitTag.setBounds(gainRow.withSizeKeepingCentre(juce::jmin(52, gainRow.getWidth()), 22));
    r.removeFromBottom(4);
    r.removeFromBottom(4);
    meterLabelArea = r.removeFromBottom(20);
    r.removeFromBottom(6);
    levelMeter.setBounds(r.withSizeKeepingCentre(40, r.getHeight() - 8));
  }

  // ── Right panel: tabs at the bottom, rows of the current page above
  rowLabels.clear();
  rowHints.clear();
  smallLabels.clear();
  rowRules.clear();
  subRules.clear();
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
  // control on top, explanation underneath
  auto withHint = [&](juce::Rectangle<int> rr, juce::Component &c, const juce::String &hint) {
    rr = lines(rr);
    c.setBounds(rr.removeFromTop(28));
    rr.removeFromTop(5);
    rowHints.add({hint, rr});
  };

  if (page == kRecordPage) {
    {
      auto rr = row("FORMAT", 104).reduced(0, 4);
      auto tiles = rr.removeFromTop(62);
      const int gap = 6, n = formatTiles.size();
      const int tileW = (tiles.getWidth() - gap * (n - 1)) / n;
      for (int i = 0; i < n; ++i) {
        formatTiles[i]->setBounds(tiles.removeFromLeft(tileW));
        tiles.removeFromLeft(gap);
      }
      rr.removeFromTop(6);
      auto fl = rr.removeFromTop(28);
      freeTag.setBounds(fl.removeFromLeft(58));
      fl.removeFromLeft(6);
      freeWEditor.setBounds(fl.removeFromLeft(54));
      smallLabels.add({juce::String::fromUTF8("\xc3\x97"), fl.removeFromLeft(16).withTrimmedLeft(4)});
      freeHEditor.setBounds(fl.removeFromLeft(54));
      fl.removeFromLeft(6);
      drawLink.setBounds(fl);
    }
    qualityControl.setBounds(centreRow(row("QUALITY", 40), 28));
    if (processorRef.getFollowMouse() && processorRef.getFramingFill()) {
      auto rr = lines(row("FRAMING", 98));
      framingControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(5);
      auto sp = rr.removeFromTop(24);
      smallLabels.add({"SPEED", sp.removeFromLeft(56)});
      followSpeedControl.setBounds(sp);
      rr.removeFromTop(5);
      auto l3 = rr.removeFromTop(24);
      const int half = (l3.getWidth() - 6) / 2;
      fullFileTag.setBounds(l3.removeFromLeft(half));
      l3.removeFromLeft(6);
      highlightTag.setBounds(l3);
    } else {
      framingControl.setBounds(centreRow(row("FRAMING", 42), 28));
    }
    {
      auto l1 = centreRow(row("POSITION", 40), 26);
      snapTag.setBounds(l1.removeFromRight(62).withSizeKeepingCentre(62, 24));
      l1.removeFromRight(8);
      const int half = (l1.getWidth() - 8) / 2;
      auto lx = l1.removeFromLeft(half);
      smallLabels.add({"X", lx.removeFromLeft(18)});
      cropXSlider.setBounds(lx);
      l1.removeFromLeft(8);
      smallLabels.add({"Y", l1.removeFromLeft(18)});
      cropYSlider.setBounds(l1);
    }
    {
      auto rr = row("CROP", 60).reduced(0, 3);
      static const char *names[] = {"L", "R", "T", "B"};
      for (int line = 0; line < 2; ++line) {
        auto l = rr.removeFromTop(26);
        const int half = (l.getWidth() - 10) / 2;
        for (int k = 0; k < 2; ++k) {
          const int i = line * 2 + k;
          auto cell = l.removeFromLeft(half);
          smallLabels.add({names[i], cell.removeFromLeft(20)});
          edgeSliders[(size_t)i].setBounds(cell);
          l.removeFromLeft(10);
        }
        rr.removeFromTop(4);
      }
    }
    {
      auto rr = row("SOURCE", 62).reduced(0, 5);
      captureControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(4);
      sourceDetail.setBounds(rr);
    }
    {
      auto rr = centreRow(row("START", 42), 28);
      followDawTag.setBounds(rr.removeFromRight(juce::jmin(120, rr.getWidth() * 36 / 100)));
      rr.removeFromRight(8);
      countdownControl.setBounds(rr);
    }
    {
      auto rr = row("MIC", 86).reduced(0, 3);
      micButton.setBounds(rr.removeFromTop(25));
      rr.removeFromTop(2);
      auto l2 = rr.removeFromTop(25);
      smallLabels.add({"DUCK", l2.removeFromLeft(52)});
      duckControl.setBounds(l2);
      rr.removeFromTop(3);
      auto l3 = rr.removeFromTop(24);
      smallLabels.add({"GAIN", l3.removeFromLeft(52)});
      micGainValueArea = l3.removeFromRight(62);
      micGainSlider.setBounds(l3);
    }
  } else if (page == kLayersPage) { // layers + text on one page
    auto tight = [](juce::Rectangle<int> rr) { return rr.reduced(0, 7); };
    {
      // Two groups: WHAT goes in the bubble (source + its device / file),
      // then HOW the bubble looks (shape, size, corner), split by a rule.
      auto rr = tight(row("OVERLAY", 158));
      constexpr int subW = 58;
      auto l1 = rr.removeFromTop(26);
      smallLabels.add({"SOURCE", l1.removeFromLeft(subW)});
      overlaySourceControl.setBounds(l1);
      overlayDetail.setBounds(rr.removeFromTop(20).withTrimmedLeft(subW));
      rr.removeFromTop(4);
      subRules.add(rr.removeFromTop(1));
      rr.removeFromTop(5);
      auto l2 = rr.removeFromTop(26);
      smallLabels.add({"SHAPE", l2.removeFromLeft(subW)});
      overlayShapeControl.setBounds(l2);
      rr.removeFromTop(5);
      auto l3 = rr.removeFromTop(26);
      smallLabels.add({"SIZE", l3.removeFromLeft(subW)});
      overlaySizeControl.setBounds(l3);
      rr.removeFromTop(5);
      auto l4 = rr.removeFromTop(26);
      smallLabels.add({"CORNER", l4.removeFromLeft(subW)});
      overlayCornerControl.setBounds(l4);
    }
    {
      auto rr = tight(row("VISUAL", 104));
      visStyleControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(5);
      visPositionControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(3);
      visSwatches.setBounds(rr);
    }
    {
      auto rr = tight(row("MARK", 74));
      auto l1 = rr.removeFromTop(28);
      logoButton.setBounds(l1.removeFromRight(70));
      l1.removeFromRight(6);
      watermarkEditor.setBounds(l1);
      rr.removeFromTop(4);
      auto l2 = rr.removeFromTop(26);
      markSavedButton.setBounds(l2.removeFromRight(70));
      l2.removeFromRight(6);
      watermarkCornerControl.setBounds(l2);
    }
    overlayEditor.setBounds(row("TEXT", 60).reduced(0, 6));
    {
      auto rr = centreRow(row("FONT", 42), 28);
      styleButton.setBounds(rr.removeFromRight(80));
      rr.removeFromRight(6);
      fontSelector.setBounds(rr);
    }
    placeControl.setBounds(centreRow(row("PLACE", 42), 26));
    layerSnapTag.setBounds(centreRow(row("GRID", 40), 26));
  } else if (page == kExportPage) {
    withHint(row("POST TO", 66), appsControl, "Sets the shape + keeps text clear of the app's buttons.");
    {
      auto rr = lines(row("NAME", 56));
      nameEditor.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(2);
      rowHints.add({"Empty = session name + BPM.", rr});
    }
    folderButton.setBounds(centreRow(row("SAVE TO", 40), 28));
    codecControl.setBounds(centreRow(row("VIDEO", 40), 26));
    containerControl.setBounds(centreRow(row("FILE TYPE", 40), 26));
    {
      int w = 1080, h = 1920;
      processorRef.getOutputSize(w, h);
      const auto q = processorRef.getQuickEdits();
      auto rr = row("SIZE", 56).reduced(0, 6);
      sizeModeControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(3);
      rowHints.add({processorRef.getUseProRes() ? juce::String("ProRes: ") + sizeText(q, w, h)
                                                : sizeText(q, w, h).replaceSection(0, 1, "A"),
                    rr});
    }
    fpsControl.setBounds(centreRow(row("FPS", 40), 26));
    audioFormatControl.setBounds(centreRow(row("AUDIO", 40), 26));
    {
      auto rr = centreRow(row("ADDITIONAL EXPORTS", 46), 26);
      const int half = (rr.getWidth() - 6) / 2;
      cameraFileTag.setBounds(rr.removeFromLeft(half));
      rr.removeFromLeft(6);
      groupTag.setBounds(rr);
    }
    {
      auto rr = row("TRIM", 54).reduced(0, 6);
      trimControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(2);
      rowHints.add({"Also saves a copy with silence cut.", rr});
    }
  } else { // EXTRA
    {
      auto rr = row("CLICKS", 80).reduced(0, 4);
      clicksControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(3);
      rowHints.add({"A ring wherever you click.", rr.removeFromTop(18)}); // the rest is space before CAMERA BG
    }
    {
      auto rr = row("CAMERA BG", 98).reduced(0, 4);
      camBgControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(5);
      auto l2 = rr.removeFromTop(26);
      if (camBgSwatches.isVisible()) {
        camBgImageButton.setBounds(l2.removeFromRight(76));
        l2.removeFromRight(6);
        camBgSwatches.setBounds(l2);
      }
      rr.removeFromTop(3);
      rowHints.add({processorRef.getQuickEdits().camBg == 2 ? "Tip: Layers > SHAPE > CUTOUT for just you."
                    : processorRef.getQuickEdits().camBg == 3 ? "Behind you: a colour or an image."
                                                               : "Needs the camera bubble (Layers > OVERLAY).",
                    camBgSwatches.isVisible() ? rr : l2});
    }
    {
      // roomier than the other rows: the EXTRA page has space to spare
      auto rr = row("BRAND KIT", 138).reduced(0, 4);
      kitButton.setBounds(rr.removeFromTop(30));
      rr.removeFromTop(14);
      auto l2 = rr.removeFromTop(30);
      const int third = (l2.getWidth() - 20) / 3;
      lowerThirdTag.setBounds(l2.removeFromLeft(third + 16));
      l2.removeFromLeft(10);
      introTag.setBounds(l2.removeFromLeft(third - 16));
      l2.removeFromLeft(10);
      outroTag.setBounds(l2);
      rr.removeFromTop(16);
      kitPreviewLink.setBounds(rr.removeFromTop(24).withWidth(juce::jmin(rr.getWidth(), 240)));
    }
    {
      auto rr = row("COLLECT ALL", 76).reduced(0, 4);
      masterControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(3);
      rowHints.add({"On: also collects the full screen, camera, voice and mouse path, so you can reframe the take later. "
                    "Presets for long takes and tutorials turn it on.",
                    rr});
    }
    {
      static const char *keyHints[] = {
          "No global shortcuts.",
          "Control + Option + R = record / stop.  Control + Option + P = pause.",
          "Command + Option + R = record / stop.  Command + Option + P = pause.",
          "F13 = record / stop.  F14 = pause.  (Work when minimised.)"};
      auto rr = row("SHORTCUTS", 52).reduced(0, 4);
      keysControl.setBounds(rr.removeFromTop(28));
      rr.removeFromTop(3);
      rowHints.add({keyHints[juce::jlimit(0, 3, processorRef.getQuickEdits().hotkeys)], rr});
    }
    {
      auto rr = row("SAFE ZONES", 86).reduced(0, 4);
      safeZoneControl.setBounds(rr.removeFromTop(26));
      rr.removeFromTop(3);
      rowHints.add({processorRef.getQuickEdits().safeZones
                        ? "Text, @handle and bubble stay clear of the app's buttons and captions (POST TO picks the app). "
                          "The areas are estimates: apps move their buttons, so check in the app before you post."
                        : "Off: no safe areas. Layers can sit under the app's buttons. "
                          "(The areas are estimates when on.)",
                    rr});
    }
  }
}
