#pragma once
// TextStylePanel — pop-out caption styling (opened from "STYLE" next to the
// text box): font, size, bold / italic / caps, alignment, colour, letter and
// line spacing, background box, outline, drop shadow and position.

#include "Widgets.h"

namespace dawcast::ui {

/** Tag-style on/off button (B, I, CAPS, BOX ...). */
class ToggleTag : public juce::Button {
public:
  explicit ToggleTag(const juce::String &text, bool italicText = true);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;

private:
  bool italicText;
};

/** Row of colour swatches; the selected one gets a ring. */
class SwatchRow : public juce::Component {
public:
  SwatchRow();
  void setColour(juce::uint32 argb);
  std::function<void(juce::uint32)> onChange;
  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  static const std::array<juce::uint32, 8> &palette();

private:
  juce::uint32 current = 0xffffffff;
  juce::Rectangle<float> swatch(int i) const;
};

class TextStylePanel : public juce::Component {
public:
  /** sampleText / format are only for the panel's own little preview. */
  TextStylePanel(const dawcast::TextStyle &style, const juce::String &sampleText,
                 int outW, int outH);

  std::function<void(const dawcast::TextStyle &)> onChange;

  void paint(juce::Graphics &) override;
  void resized() override;

private:
  dawcast::TextStyle style;
  juce::String sample;
  int outW, outH;

  FontSelector fontSelector;
  juce::Slider sizeSlider, trackingSlider, lineSlider, boxOpacitySlider,
      boxRoundSlider, outlineSlider, shadowSlider, posSlider;
  ToggleTag boldTag{"B", false}, italicTag{"I"}, capsTag{"CAPS"}, boxTag{"BOX"};
  SegmentedControl alignControl{{"Left", "Center", "Right"}};
  SegmentedControl posPresets{{"Top", "Center", "Bottom"}};
  SwatchRow textSwatches, boxSwatches, outlineSwatches;

  juce::Rectangle<int> previewArea;
  juce::Array<std::pair<juce::String, juce::Rectangle<int>>> labels;

  void setupSlider(juce::Slider &s, double min, double max, double value,
                   std::function<void(float)> apply);
  void changed();
};

} // namespace dawcast::ui
