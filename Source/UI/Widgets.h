#pragma once
// Widgets.h — custom controls for the Edits-style plugin UI.

#include "Theme.h"
#include "../Recorder/Compositor.h"
#include <array>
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
  /** Real capture frame + focus box; without a frame a mock DAW is drawn. */
  void setSource(const juce::Image &frame, const dawcast::CropBox &box);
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
  juce::Image source;
  dawcast::CropBox crop;
  void drawDawMock(juce::Graphics &, juce::Rectangle<float> area) const;
};

/** Live view of the capture source with an aspect-locked focus box the user
 *  drags (move), drags by a corner or scrolls (resize), double-clicks (reset).
 *  In Fit mode the whole source is outlined instead. */
class LivePreview : public juce::Component {
public:
  void setFrame(const juce::Image &frame);
  void setFormat(int width, int height);
  void setFill(bool shouldFill);
  void setCrop(const dawcast::CropBox &box);
  const dawcast::CropBox &getCrop() const noexcept { return crop; }
  void setMessage(const juce::String &text); ///< shown when there's no frame
  void setLocked(bool isLocked);             ///< no editing while recording
  std::function<void(const dawcast::CropBox &)> onCropChanged;

  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  void mouseDrag(const juce::MouseEvent &) override;
  void mouseUp(const juce::MouseEvent &) override;
  void mouseMove(const juce::MouseEvent &) override;
  void mouseDoubleClick(const juce::MouseEvent &) override;
  void mouseWheelMove(const juce::MouseEvent &,
                      const juce::MouseWheelDetails &) override;

private:
  juce::Image frame;
  int outW = 1080, outH = 1920;
  bool fill = true, locked = false;
  dawcast::CropBox crop;
  juce::String message;
  enum class Drag { None, Move, Resize } drag = Drag::None;
  dawcast::CropBox dragStart;
  juce::Point<float> dragOrigin;

  juce::Rectangle<float> frameArea() const;  ///< where the frame is drawn
  juce::Rectangle<float> boxArea() const;    ///< focus box on screen
  bool nearCorner(juce::Point<float> p) const;
  void setCropAndNotify(dawcast::CropBox b);
};

/** Two thin horizontal peak meters (L/R) with smooth decay. */
class LevelMeter : public juce::Component {
public:
  void pushLevels(float left, float right); ///< call ~30x per second
  void paint(juce::Graphics &) override;

private:
  std::array<float, 2> level{}, hold{};
};

/** Pill that toggles on/off with a tick, for independent options. */
class ToggleChip : public juce::Button {
public:
  explicit ToggleChip(const juce::String &text);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;
};

/** Small text-only button (e.g. "Show in Finder"). */
class TextLink : public juce::Button {
public:
  explicit TextLink(const juce::String &text);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;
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
