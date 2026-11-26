#pragma once
#include "PluginProcessor.h"
#include "UI/Widgets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * DawCastEditor — two-column window (haint blue, Edits-inspired).
 *
 *  LEFT                                   RIGHT
 *  wordmark · status                      FORMAT tiles + Fill/Fit
 *  live screen preview + focus box        CAPTURE  Full screen / DAW window
 *  output preview | time, REC, meter      TEXT OVERLAY
 *  status line · Show in Finder           EXPORT codec + folder
 *                                         SAVE PROJECT FOR  Resolve / Premiere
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

  static juce::String formatElapsed(juce::int64 elapsedMs) noexcept;
  static juce::File pathForPreset(int presetId) noexcept;

  DawCastProcessor &processorRef;
  dawcast::ui::EditsLookAndFeel lookAndFeel; // must outlive the children

  // Left column
  dawcast::ui::StatusChip statusChip;
  dawcast::ui::LivePreview livePreview;
  dawcast::ui::FramePreview outputPreview;
  dawcast::ui::RecordButton recordButton;
  dawcast::ui::LevelMeter levelMeter;
  dawcast::ui::TextLink showTakeLink{"Show in Finder"};

  // Right column
  dawcast::ui::Eyebrow formatLabel{"FORMAT"};
  juce::OwnedArray<dawcast::ui::FormatTile> formatTiles;
  dawcast::ui::SegmentedControl framingControl{{"Fill + focus", "Fit whole"}};

  dawcast::ui::Eyebrow captureLabel{"CAPTURE"};
  dawcast::ui::SegmentedControl captureControl{{"Full screen", "DAW window"}};

  dawcast::ui::Eyebrow textLabel{"TEXT OVERLAY"};
  juce::TextEditor overlayEditor;
  dawcast::ui::SegmentedControl overlayPositionControl{
      {"Top", "Center", "Bottom"}};
  dawcast::ui::SegmentedControl overlaySizeControl{{"S", "M", "L"}};

  dawcast::ui::Eyebrow exportLabel{"EXPORT"};
  dawcast::ui::SegmentedControl codecControl{{"MP4", "ProRes"}};
  dawcast::ui::GradientPillButton folderButton{"", true};
  std::unique_ptr<juce::FileChooser> fileChooser;

  dawcast::ui::Eyebrow projectLabel{"ALSO SAVE PROJECT FOR"};
  dawcast::ui::ToggleChip resolveChip{"DaVinci Resolve"};
  dawcast::ui::ToggleChip premiereChip{"Premiere Pro"};

  // Painted areas / state
  juce::Rectangle<int> wordmarkArea, previewHintArea, timeArea, metaArea,
      hintArea, meterLabelArea, statusArea, footerArea;
  juce::String timeText{"00:00:00"}, hintText, statusText;
  bool statusIsError = false;
  int lastPreviewSerial = -1;
  int tick = 0;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastEditor)
};
