#pragma once
#include "PluginProcessor.h"
#include "UI/TextStylePanel.h"
#include "UI/Widgets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * DawBS editor — Goodhertz-style panel layout in haint blue.
 *
 *  ┌──────── LEFT ────────┬ BAND ┬──────── RIGHT (paged) ──┐
 *  │ LIVE PREVIEW + box ⤢ │ DAW  │ RECORD: format, quality, │
 *  │                      │  BS  │   framing, crop, source, │
 *  │──────────────────────│ time │   countdown, auto        │
 *  │ OUTPUT preview +     │  ●   │ LAYERS: overlay, visual, │
 *  │ size, status, link   │ ❚❚   │   watermark              │
 *  │                      │ L R  │ TEXT: caption…  EXPORT:  │
 *  │                      │meter │   apps, name, save, wav, │
 *  │                      │      │   trim                   │
 *  │                      │      │ [REC][LAYERS][TEXT][EXP] │
 *  ├──────────────────────┴──────┴──────────────────────────┤
 *  │ footer: version · sample rate · bpm · status           │
 *  └─────────────────────────────────────────────────────────┘
 * Everything lives in a fixed 960 x 640 "content" component that is scaled
 * to the window, so the whole UI resizes from the corner.
 */
class DawCastEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
  explicit DawCastEditor(DawCastProcessor &);
  ~DawCastEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

  static constexpr int kBaseW = 960, kBaseH = 640;

private:
  enum Page { kRecordPage = 0, kLayersPage = 1, kTextPage = 2, kExportPage = 3, kExtraPage = 4 };

  /** Unscaled panel; the editor scales it to fit the window. */
  struct Content : juce::Component {
    explicit Content(DawCastEditor &e) : owner(e) {}
    void paint(juce::Graphics &g) override { owner.paintContent(g); }
    DawCastEditor &owner;
  };
  struct PreviewWindow;

  void paintContent(juce::Graphics &);
  void layoutContent();
  void timerCallback() override;
  void slowUpdate();
  void onRecordButton();
  void refreshPreview();
  void applyPreviewState(dawcast::ui::LivePreview &live, dawcast::ui::FramePreview &out);
  void showFolderMenu();
  void updateFolderButton();
  void updateSourceDetail();
  void applyCaptureIndex(int index);
  void applyOverlayIndex(int index);
  void chooseOverlayFile(bool video);
  void openStylePanel();
  void chooseLogo();
  void showMarkMenu();
  bool keyPressed(const juce::KeyPress &) override;
  /** Every control from the processor's settings (after an undo / redo). */
  void syncAllFromProcessor();
  void syncMarkControls(); ///< mark text / logo / corner from the processor
  void setPage(int page);
  void editQuick(const std::function<void(dawcast::QuickEdits &)> &change);
  void setCropFromUi(const dawcast::CropBox &b);
  void wireDrag(dawcast::ui::FramePreview &out);
  void togglePopout();

  enum class PendingMenu { None, Window, Camera, OverlayCamera, Display, Mic };
  void requestMenu(PendingMenu which);
  void showSourceMenu(PendingMenu which);

  static juce::String formatElapsed(juce::int64 elapsedMs) noexcept;
  static juce::File pathForPreset(int presetId) noexcept;

  DawCastProcessor &processorRef;
  dawcast::ui::PanelLookAndFeel lookAndFeel; // must outlive the children
  Content content{*this};
  juce::TooltipWindow tooltipWindow{&content, 500};

  // Left panel
  dawcast::ui::LivePreview livePreview;
  dawcast::ui::FramePreview outputPreview;
  dawcast::ui::TextLink showTakeLink{"SHOW IN FINDER"};
  dawcast::ui::TextLink popoutLink{juce::String::fromUTF8("\xe2\xa4\xa2 BIGGER PREVIEW")};

  // Centre band
  dawcast::ui::RecordButton recordButton;
  dawcast::ui::TextLink pauseLink{juce::String::fromUTF8("\xe2\x9d\x9a\xe2\x9d\x9a PAUSE"), true};
  dawcast::ui::LevelMeter levelMeter;
  dawcast::ui::TextLink sizeLink{"", true}; ///< footer: GUI size presets
  dawcast::ui::TextLink skinLink{"", true}; ///< footer: skin + light / dark
  void showSkinMenu();
  void applyTheme(); ///< re-colour everything after a skin change
  void showSizeMenu();
  void updateSizeLink();

  // Page tabs
  dawcast::ui::SegmentedControl pageTabs{{"Record", "Layers", "Export", "Extra"}}; ///< Text lives on Layers now
  int page = kRecordPage;
  bool previewPausedForTake = false; ///< Freeze / Off while recording: skip preview work
  int laidOutW = 0, laidOutH = 0; ///< output size the left column was laid out for

  // ── RECORD page
  juce::OwnedArray<dawcast::ui::FormatTile> formatTiles;
  dawcast::ui::ToggleTag freeTag{"FREE"};
  juce::TextEditor freeWEditor, freeHEditor;
  dawcast::ui::TextLink drawLink{juce::String::fromUTF8("DRAW \xe2\x80\xba")};
  void applyFreeSize(int w, int h);
  void syncFormatButtons();
  dawcast::ui::SegmentedControl qualityControl{{"720p", "1080p", "2K", "4K"}};
  dawcast::ui::SegmentedControl framingControl{{"Focus", "Follow", "Fit"}};
  juce::Slider cropXSlider{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
  /** Real crop: trim the capture's left / right / top / bottom edges. */
  std::array<juce::Slider, 4> edgeSliders;
  juce::Image previewFrame(int &serial) const; ///< the capture with the real crop applied
  juce::Slider cropYSlider{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox};
  dawcast::ui::ToggleTag snapTag{"SNAP"};
  dawcast::ui::SegmentedControl captureControl{{"Screen", "DAW", "Window", "Camera"}};
  dawcast::ui::TextLink sourceDetail{""};
  dawcast::ui::SegmentedControl countdownControl{{"Now", "3s", "5s", "10s"}};
  dawcast::ui::ToggleTag followDawTag{"DAW SYNC"};
  dawcast::ui::SegmentedControl keysControl{{"Off", "Ctrl+Opt", "Cmd+Opt", "F13/F14"}};
  dawcast::ui::SegmentedControl followSpeedControl{{"Slow", "Medium", "Fast"}};
  juce::Slider gainSlider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
  juce::Slider micGainSlider{juce::Slider::LinearHorizontal, juce::Slider::NoTextBox}; ///< RECORD > MIC > GAIN
  juce::Rectangle<int> micGainValueArea;
  dawcast::ui::ToggleTag limitTag{"LIMIT"};
  void updatePipThumbnail();

  // ── LAYERS page
  dawcast::ui::SegmentedControl overlaySourceControl{{"Off", "Camera", "Image", "Video"}};
  dawcast::ui::SegmentedControl overlayShapeControl{{"Circle", "Box", "Cutout"}};
  dawcast::ui::SegmentedControl overlayCornerControl{{"TL", "TR", "BL", "BR"}};
  dawcast::ui::SegmentedControl overlaySizeControl{{"S", "M", "L"}};
  dawcast::ui::TextLink overlayDetail{""};
  dawcast::ui::OutlineButton visStyleControl{"", true}; ///< visualizer style menu
  void showVisStyleMenu();
  static juce::String visStyleName(int style);
  dawcast::ui::SegmentedControl visPositionControl{{"Bottom", "Middle", "Top"}};
  dawcast::ui::SwatchRow visSwatches;
  juce::TextEditor watermarkEditor;
  dawcast::ui::OutlineButton logoButton{"LOGO", false};
  dawcast::ui::OutlineButton markSavedButton{juce::String::fromUTF8("SAVED \xe2\x96\xbe"), false};
  dawcast::ui::SegmentedControl watermarkCornerControl{{"TL", "TR", "BL", "BR"}};

  // ── TEXT page
  juce::TextEditor overlayEditor;
  dawcast::ui::FontSelector fontSelector;
  dawcast::ui::OutlineButton styleButton{"STYLE", true};
  dawcast::ui::SegmentedControl placeControl{{"Top", "Center", "Bottom"}};
  dawcast::ui::SegmentedControl fadeControl{{"Off", "0.5s", "1s", "2s"}};

  // ── EXPORT page
  dawcast::ui::OutlineButton appsControl{"", true}; ///< POST TO: where the clip is going
  void showPlatformMenu();
  void choosePlatform(int platform);
  static juce::String platformName(int platform);
  /** Everything a preset sets, one line each (the PRESETS hover panel). */
  static juce::String presetDetails(int index);
  /** The PRESETS picker (hover = which row starts highlighted, -1 none). */
  static std::unique_ptr<juce::Component> makePresetPicker(std::function<void(int)> onPick, int hover = -1);
  juce::TextEditor nameEditor;
  dawcast::ui::SegmentedControl codecControl{{"H.265", "H.264", "ProRes"}}; ///< smallest -> largest;
  dawcast::ui::SegmentedControl fpsControl{{"60 fps", "30 fps"}};
  dawcast::ui::SegmentedControl sizeModeControl{{"Small", "Medium", "High", "Max"}};
  dawcast::ui::OutlineButton folderButton{"", true};
  dawcast::ui::ToggleTag wavTag{"AUDIO WAV"};
  dawcast::ui::ToggleTag fullFileTag{"FULL SCREEN FILE"};
  dawcast::ui::ToggleTag groupTag{"ONE FOLDER PER TAKE"};
  dawcast::ui::ToggleTag highlightTag{"HIGHLIGHT MOUSE"};
  dawcast::ui::ToggleTag layerSnapTag{"SNAP LAYERS TO GRID"};
  dawcast::ui::SegmentedControl containerControl{{"MP4", "MKV", "MKV + MP4"}};
  dawcast::ui::SegmentedControl audioFormatControl{{"Off", "WAV", "FLAC", "MP3 320"}};
  dawcast::ui::OutlineButton micButton{"MIC OFF", true};
  dawcast::ui::SegmentedControl duckControl{{"Off", "Light", "Medium", "Heavy"}};
  void updateMicButton();
  // ── EXTRA tab ──
  dawcast::ui::SegmentedControl clicksControl{{"Off", "Ripples"}};
  dawcast::ui::SegmentedControl camBgControl{{"Off", "Blur", "Remove", "Replace"}};
  dawcast::ui::SwatchRow camBgSwatches;
  dawcast::ui::OutlineButton camBgImageButton{"IMAGE", false};
  dawcast::ui::OutlineButton kitButton{"NO KIT", true};
  dawcast::ui::ToggleTag lowerThirdTag{"LOWER THIRD"}, introTag{"INTRO"}, outroTag{"END CARD"};
  dawcast::ui::TextLink kitPreviewLink{"", false};
  dawcast::ui::SegmentedControl masterControl{{"Off", "On"}};
  dawcast::ui::SegmentedControl safeZoneControl{{"Off", "On"}}; ///< EXTRA > SAFE ZONES
  void showKitMenu();
  void editKit(const juce::String &name); ///< "" = new kit
  void updateExtraControls();
  static std::unique_ptr<juce::Component> makeKitEditor(const dawcast::BrandKit &kit, const juce::String &markLogo,
                                                        std::function<void(const dawcast::BrandKit &)> onSave);
  juce::Image kitLogoImage;
  juce::String kitLogoPath;
  double kitPreviewStartMs = 0.0; ///< > 0 while the intro / end card preview plays
  juce::uint32 lastClickMs = 0;   ///< live preview of the click ripple
  bool mouseWasDown = false;
  void showMicMenu();
  dawcast::ui::TextLink presetLink{"", true}; ///< footer: presets
  dawcast::ui::TextLink undoLink{"", true}, redoLink{"", true}; ///< footer: undo / redo
  int lastRestoreSerial = 0;
  double lastFollowMs = 0.0; ///< follow preview: time of the last easing step
  void showPresetMenu();
  void applyPreset(int index);
  void syncControlsFromProcessor(); ///< after a preset: every control shows the new settings
  dawcast::ui::TextLink recPreviewLink{""}; ///< live preview while recording: live / freeze / off
  void showRecPreviewMenu();
  dawcast::ui::ToggleTag cameraFileTag{"CAMERA FILE"};
  dawcast::ui::SegmentedControl trimControl{{"Off", "2s", "5s", "10s"}};

  std::unique_ptr<juce::FileChooser> fileChooser;
  std::unique_ptr<PreviewWindow> popout;
  dawcast::AudioVisualizer previewVis;
  std::vector<float> previewSide; // (L-R)/2 for the vectorscope
  std::vector<float> previewSamples;
  juce::Image logoImage;
  juce::String logoPath, autoNameShown;

  // Layout / painted state (content coordinates)
  juce::Rectangle<int> leftPanel, bandArea, rightPanel, footerArea, tabsArea,
      previewHeaderArea, previewHintArea, outputHeaderArea, outputInfoArea,
      statusArea, wordmarkArea, timeArea, recHintArea, meterLabelArea, gainLabelArea, gainTitleArea, logoArea;
  juce::Array<std::pair<juce::String, juce::Rectangle<int>>> rowLabels, rowHints, smallLabels;
  juce::Array<int> rowRules;
  juce::Array<juce::Rectangle<int>> subRules; ///< dashed splits inside a row
  juce::String timeText{"00:00:00"}, hintText, statusText;
  bool statusIsError = false;
  int lastPreviewSerial = -1;
  int lastSourcesSerial = 0;
  PendingMenu pendingMenu = PendingMenu::None;
  int pendingSince = 0;
  int tick = 0;
  int lastCaptureIndex = 0, lastOverlayIndex = 0;
  dawcast::CropBox followCrop;
  dawcast::FollowState followState; ///< follow preview: the frame's velocity (spring)

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastEditor)
};
