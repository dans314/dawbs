#pragma once
#include "PluginProcessor.h"
#include "UI/TextStylePanel.h"
#include "UI/Widgets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * DawCastEditor — Goodhertz-style panel layout in haint blue.
 *
 *  ┌──────── LEFT ────────┬ BAND ┬──────── RIGHT (paged) ──┐
 *  │ LIVE PREVIEW + box   │ DAW  │ RECORD: format, quality, │
 *  │                      │ CAST │   framing, source, DAW,  │
 *  │──────────────────────│ time │   replay, best part, save│
 *  │ OUTPUT preview +     │  ●   │ LAYERS: overlay, visual, │
 *  │ size, status, link   │ L R  │   punch, badges, mark    │
 *  │                      │meter │ TEXT: caption, font,     │
 *  │                      │      │   place, title, fades    │
 *  │                      │      │ [RECORD][LAYERS][TEXT]   │
 *  ├──────────────────────┴──────┴──────────────────────────┤
 *  │ footer: version · sample rate · output · status        │
 *  └─────────────────────────────────────────────────────────┘
 */
class DawCastEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
  explicit DawCastEditor(DawCastProcessor &);
  ~DawCastEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

private:
  enum Page { kRecordPage = 0, kLayersPage = 1, kTextPage = 2 };

  void timerCallback() override;
  void slowUpdate();
  void onRecordButton();
  void refreshPreview();
  void showFolderMenu();
  void updateFolderButton();
  void updateSourceDetail();
  void applyCaptureIndex(int index);
  void applyOverlayIndex(int index);
  void openStylePanel();
  void chooseLogo();
  void setPage(int page);
  void editQuick(const std::function<void(dawcast::QuickEdits &)> &change);
  juce::StringArray currentBadges() const;

  enum class PendingMenu { None, Window, Camera, OverlayWindow, OverlayCamera };
  void requestMenu(PendingMenu which);
  void showSourceMenu(PendingMenu which);

  static juce::String formatElapsed(juce::int64 elapsedMs) noexcept;
  static juce::File pathForPreset(int presetId) noexcept;

  DawCastProcessor &processorRef;
  dawcast::ui::PanelLookAndFeel lookAndFeel; // must outlive the children

  // Left panel
  dawcast::ui::LivePreview livePreview;
  dawcast::ui::FramePreview outputPreview;
  dawcast::ui::TextLink showTakeLink{"SHOW IN FINDER"};

  // Centre band
  dawcast::ui::RecordButton recordButton;
  dawcast::ui::LevelMeter levelMeter;

  // Page tabs
  dawcast::ui::SegmentedControl pageTabs{{"Record", "Layers", "Text"}};
  int page = kRecordPage;

  // ── RECORD page
  juce::OwnedArray<dawcast::ui::FormatTile> formatTiles;
  dawcast::ui::SegmentedControl qualityControl{{"720p", "1080p", "2K", "4K"}};
  dawcast::ui::SegmentedControl framingControl{{"Focus", "Follow", "Fit"}};
  dawcast::ui::SegmentedControl captureControl{{"Screen", "DAW", "Window", "Camera"}};
  dawcast::ui::TextLink sourceDetail{""};
  dawcast::ui::ToggleTag followDawTag{"START + STOP WITH THE DAW"};
  dawcast::ui::SegmentedControl replayControl{{"Off", "30s", "60s"}};
  dawcast::ui::SegmentedControl bestPartControl{{"Off", "15s", "30s", "60s"}};
  dawcast::ui::SegmentedControl codecControl{{"MP4", "ProRes"}};
  dawcast::ui::OutlineButton folderButton{"", true};

  // ── LAYERS page
  dawcast::ui::SegmentedControl overlaySourceControl{{"Off", "Camera", "Window", "Screen"}};
  dawcast::ui::SegmentedControl overlayLayoutControl{{"Bubble", "Split"}};
  dawcast::ui::SegmentedControl overlayShapeControl{{"Circle", "Box"}};
  dawcast::ui::SegmentedControl overlayCornerControl{{"TL", "TR", "BL", "BR"}};
  dawcast::ui::SegmentedControl overlaySizeControl{{"S", "M", "L"}};
  dawcast::ui::TextLink overlayDetail{""};
  dawcast::ui::SegmentedControl visStyleControl{{"Off", "Bars", "Wave", "Pulse"}};
  dawcast::ui::SegmentedControl visPositionControl{{"Bottom", "Middle", "Top"}};
  dawcast::ui::SwatchRow visSwatches;
  dawcast::ui::SegmentedControl punchControl{{"Off", "Kicks", "Beats", "Bars"}};
  dawcast::ui::ToggleTag bpmTag{"BPM"};
  juce::TextEditor badgeEditor;
  juce::TextEditor watermarkEditor;
  dawcast::ui::OutlineButton logoButton{"LOGO", false};
  dawcast::ui::SegmentedControl watermarkCornerControl{{"TL", "TR", "BL", "BR"}};

  // ── TEXT page
  juce::TextEditor overlayEditor;
  dawcast::ui::FontSelector fontSelector;
  dawcast::ui::OutlineButton styleButton{"STYLE", true};
  dawcast::ui::SegmentedControl placeControl{{"Top", "Center", "Bottom"}};
  juce::TextEditor titleEditor;
  dawcast::ui::SegmentedControl titleSecondsControl{{"Off", "1s", "2s", "3s"}};
  dawcast::ui::SegmentedControl fadeControl{{"Off", "0.5s", "1s", "2s"}};

  std::unique_ptr<juce::FileChooser> fileChooser;
  dawcast::AudioVisualizer previewVis;
  std::vector<float> previewSamples;
  juce::Image logoImage;
  juce::String logoPath;
  int lastKickTick = -1000;

  // Layout / painted state
  juce::Rectangle<int> leftPanel, bandArea, rightPanel, footerArea, tabsArea,
      previewHeaderArea, previewHintArea, outputHeaderArea, outputInfoArea,
      statusArea, wordmarkArea, timeArea, recHintArea, meterLabelArea;
  juce::Array<std::pair<juce::String, juce::Rectangle<int>>> rowLabels;
  juce::Array<int> rowRules;
  juce::String timeText{"00:00:00"}, hintText, statusText;
  bool statusIsError = false;
  int lastPreviewSerial = -1;
  int lastSourcesSerial = 0;
  PendingMenu pendingMenu = PendingMenu::None;
  int pendingSince = 0;
  int tick = 0;
  int lastCaptureIndex = 0, lastOverlayIndex = 0;
  dawcast::CropBox followCrop;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastEditor)
};
