#pragma once
#include "PluginProcessor.h"
#include "UI/TextStylePanel.h"
#include "UI/Widgets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * DawCastEditor — Goodhertz-style panel layout in haint blue.
 *
 *  ┌──────── LEFT ────────┬ BAND ┬──────── RIGHT ────────┐
 *  │ LIVE PREVIEW + box   │ DAW  │ FORMAT   tiles         │
 *  │                      │ CAST │ QUALITY  720p…4K       │
 *  │──────────────────────│ time │ FRAMING  fill / fit    │
 *  │ OUTPUT  preview +    │  ●   │ SOURCE   screen…camera │
 *  │ size, status, link   │ L R  │ BUBBLE   camera PiP    │
 *  │                      │meter │ TEXT / FONT / PLACE    │
 *  │                      │      │ SAVE     codec, folder │
 *  ├──────────────────────┴──────┴────────────────────────┤
 *  │ footer: version · sample rate · output · status      │
 *  └───────────────────────────────────────────────────────┘
 */
class DawCastEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
  explicit DawCastEditor(DawCastProcessor &);
  ~DawCastEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

private:
  void timerCallback() override;
  void slowUpdate();
  void toggleRecording();
  void refreshPreview();
  void showFolderMenu();
  void updateFolderButton();
  void updateSourceDetail();
  void applyCaptureIndex(int index);
  void openStylePanel();

  enum class PendingMenu { None, Window, Camera, BubbleCamera };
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

  // Right panel
  juce::OwnedArray<dawcast::ui::FormatTile> formatTiles;
  dawcast::ui::SegmentedControl qualityControl{{"720p", "1080p", "2K", "4K"}};
  dawcast::ui::SegmentedControl framingControl{{"Focus", "Follow", "Fit"}};
  dawcast::ui::SegmentedControl captureControl{{"Screen", "DAW", "Window", "Camera"}};
  dawcast::ui::TextLink sourceDetail{""};
  dawcast::ui::SegmentedControl bubbleControl{{"Off", "Circle", "Rounded"}};
  dawcast::ui::SegmentedControl bubbleCornerControl{{"TL", "TR", "BL", "BR"}};
  dawcast::ui::SegmentedControl bubbleSizeControl{{"S", "M", "L"}};
  dawcast::ui::TextLink bubbleCameraLink{""};
  juce::TextEditor overlayEditor;
  dawcast::ui::FontSelector fontSelector;
  dawcast::ui::OutlineButton styleButton{"STYLE", true};
  dawcast::ui::SegmentedControl placeControl{{"Top", "Center", "Bottom"}};
  dawcast::ui::SegmentedControl codecControl{{"MP4", "ProRes"}};
  dawcast::ui::OutlineButton folderButton{"", true};
  std::unique_ptr<juce::FileChooser> fileChooser;

  // Layout / painted state
  juce::Rectangle<int> leftPanel, bandArea, rightPanel, footerArea,
      previewHeaderArea, previewHintArea, outputHeaderArea, outputInfoArea,
      statusArea, wordmarkArea, timeArea, recHintArea, meterLabelArea,
      bandStatusArea;
  juce::Array<std::pair<juce::String, juce::Rectangle<int>>> rowLabels;
  juce::Array<int> rowRules;
  juce::String timeText{"00:00:00"}, hintText, statusText;
  bool statusIsError = false;
  int lastPreviewSerial = -1;
  int lastSourcesSerial = 0;
  PendingMenu pendingMenu = PendingMenu::None;
  int pendingSince = 0;
  int tick = 0;
  int lastCaptureIndex = 0;
  dawcast::CropBox followCrop; // animated box position in follow mode

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastEditor)
};
