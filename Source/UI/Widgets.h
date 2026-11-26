#pragma once
// Widgets.h — custom controls for the Edits-style plugin UI.

#include "Theme.h"
#include <functional>

namespace dawcast::ui {

/** Dark rounded text fields + dark popup menus. */
class EditsLookAndFeel : public juce::LookAndFeel_V4 {
public:
  EditsLookAndFeel();

  void fillTextEditorBackground(juce::Graphics &, int width, int height,
                                juce::TextEditor &) override;
  void drawTextEditorOutline(juce::Graphics &, int width, int height,
                             juce::TextEditor &) override;
  juce::Font getPopupMenuFont() override { return fonts::sans(14.0f); }
};

/** Pill-shaped segmented control; the selected segment is a white pill with
 *  black text (like the zoom selector in Edits). */
class SegmentedControl : public juce::Component,
                         public juce::SettableTooltipClient {
public:
  explicit SegmentedControl(juce::StringArray items);

  void setSelectedIndex(int index, bool notify = false);
  int getSelectedIndex() const noexcept { return selected; }
  std::function<void(int)> onChange;

  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  void enablementChanged() override { repaint(); }

private:
  juce::StringArray items;
  int selected = 0;
  juce::Rectangle<float> segmentBounds(int index) const;
};

/** Output-format tile: a small rectangle drawn at the preset's aspect ratio,
 *  a ratio label and a platform hint. Selected = gradient outline. */
class FormatTile : public juce::Button {
public:
  FormatTile(int aspectW, int aspectH, juce::String title,
             juce::String subtitle);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;

private:
  int aspectW, aspectH;
  juce::String title, subtitle;
};

/** Big round record / stop control with a gradient ring. */
class RecordButton : public juce::Button, private juce::Timer {
public:
  RecordButton();
  void setRecording(bool shouldShowRecording);
  bool isShowingRecording() const noexcept { return recording; }
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;

private:
  void timerCallback() override;
  bool recording = false;
  float pulse = 0.0f;
};

/** Pill with a gradient hairline outline (like the store buttons on the
 *  Edits site). Optional trailing chevron for menus. */
class GradientPillButton : public juce::Button {
public:
  explicit GradientPillButton(const juce::String &text, bool chevron = false);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;
  void setLeadingIcon(bool folder) { showFolder = folder; repaint(); }

private:
  bool chevron;
  bool showFolder = false;
};

/** Live schematic of the output frame: aspect ratio, fill vs. fit, the
 *  platform UI zones and where the caption will land. */
class FramePreview : public juce::Component {
public:
  void setFormat(int width, int height);
  void setFill(bool shouldFill);
  void setCaption(const juce::String &text, const juce::String &position,
                  int size);
  void paint(juce::Graphics &) override;

private:
  int outW = 1080, outH = 1920;
  bool fill = true;
  juce::String caption, captionPos{"top"};
  int captionSize = 2;
  void drawDawMock(juce::Graphics &, juce::Rectangle<float> area) const;
};

/** Small status pill: Ready / Starting / ● REC / Offline. */
class StatusChip : public juce::Component, private juce::Timer {
public:
  enum class State { Starting, Ready, Recording, Offline };
  StatusChip();
  void setState(State s);
  void paint(juce::Graphics &) override;

private:
  void timerCallback() override;
  State state = State::Starting;
  float pulse = 0.0f;
};

/** Uppercase eyebrow label used above each section. */
class Eyebrow : public juce::Component {
public:
  explicit Eyebrow(juce::String t) : text(std::move(t)) {}
  void paint(juce::Graphics &g) override {
    g.setColour(colours::textSecondary);
    g.setFont(fonts::eyebrow());
    g.drawText(text, getLocalBounds(), juce::Justification::centredLeft);
  }

private:
  juce::String text;
};

} // namespace dawcast::ui
