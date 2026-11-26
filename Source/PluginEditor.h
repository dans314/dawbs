#pragma once
#include "PluginProcessor.h"
#include "UI/Widgets.h"
#include <juce_audio_processors/juce_audio_processors.h>

/**
 * DawCastEditor — Edits-inspired plugin window.
 *
 *   header      wordmark · status chip
 *   hero        live frame preview | timecode, output info, record button
 *   FORMAT      aspect tiles (16:9 HD / 4K, 9:16, 1:1, 4:5) + Fill/Fit
 *   CAPTURE     Full screen / DAW window / Region
 *   TEXT        caption editor + position + size
 *   EXPORT      MP4 / ProRes + output folder menu
 *   EDITOR PROJECT  timeline file for Resolve (FCPXML) / Premiere (XML)
 */
class DawCastEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
  explicit DawCastEditor(DawCastProcessor &);
  ~DawCastEditor() override;

  void paint(juce::Graphics &) override;
  void resized() override;

private:
  void timerCallback() override;
  void toggleRecording();
  void refreshPreview();
  void showFolderMenu();
  void updateFolderButton();

  static juce::String formatElapsed(juce::int64 elapsedMs) noexcept;
  /** Preset ID (1=Movies, 2=Desktop, 3=Downloads) → folder. */
  static juce::File pathForPreset(int presetId) noexcept;

  DawCastProcessor &processorRef;
  dawcast::ui::EditsLookAndFeel lookAndFeel; // must outlive the children

  // Header + hero
  dawcast::ui::StatusChip statusChip;
  dawcast::ui::FramePreview framePreview;
  dawcast::ui::RecordButton recordButton;

  // Sections
  dawcast::ui::Eyebrow formatLabel{"FORMAT"};
  juce::OwnedArray<dawcast::ui::FormatTile> formatTiles;
  dawcast::ui::SegmentedControl framingControl{{"Fill frame", "Fit with bars"}};

  dawcast::ui::Eyebrow captureLabel{"CAPTURE"};
  dawcast::ui::SegmentedControl captureControl{
      {"Full screen", "DAW window", "Region"}};

  dawcast::ui::Eyebrow textLabel{"TEXT OVERLAY"};
  juce::TextEditor overlayEditor;
  dawcast::ui::SegmentedControl overlayPositionControl{
      {"Top", "Center", "Bottom"}};
  dawcast::ui::SegmentedControl overlaySizeControl{{"S", "M", "L"}};

  dawcast::ui::Eyebrow exportLabel{"EXPORT"};
  dawcast::ui::SegmentedControl codecControl{{"MP4", "ProRes"}};
  dawcast::ui::GradientPillButton folderButton{"", true};

  dawcast::ui::Eyebrow projectLabel{"EDITOR PROJECT"};
  dawcast::ui::SegmentedControl projectControl{
      {"Off", "Resolve", "Premiere", "Both"}};
  std::unique_ptr<juce::FileChooser> fileChooser;

  // Painted areas
  juce::Rectangle<int> wordmarkArea, timeArea, metaArea, hintArea, footerArea;
  juce::String timeText{"00:00:00"};
  juce::String hintText;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCastEditor)
};
