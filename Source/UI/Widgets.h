#pragma once
// Widgets.h — controls for the DawCast panel UI.

#include "../Brand.h"
#include "../Caption.h"
#include "../Recorder/Compositor.h"
#include "../Recorder/Effects.h"
#include "Theme.h"
#include <array>
#include <functional>

namespace dawcast::ui {

/** Light text fields and popup menus. */
class PanelLookAndFeel : public juce::LookAndFeel_V4 {
public:
  PanelLookAndFeel();
  void fillTextEditorBackground(juce::Graphics &, int width, int height,
                                juce::TextEditor &) override;
  void drawTextEditorOutline(juce::Graphics &, int width, int height,
                             juce::TextEditor &) override;
  juce::Font getPopupMenuFont() override { return fonts::sans(14.0f); }
  /** Re-reads the palette (after a skin change). */
  void refreshColours();
  void drawRotarySlider(juce::Graphics &, int x, int y, int width, int height, float pos,
                        float startAngle, float endAngle, juce::Slider &) override;
  void drawLinearSlider(juce::Graphics &, int x, int y, int width, int height,
                        float sliderPos, float minSliderPos, float maxSliderPos,
                        juce::Slider::SliderStyle, juce::Slider &) override;
};

/** Row of tag buttons, one selected: filled haint with white bold italic
 *  text when on, outlined when off (Goodhertz-style). */
class SegmentedControl : public juce::Component,
                         public juce::SettableTooltipClient {
public:
  explicit SegmentedControl(juce::StringArray items);

  void setSelectedIndex(int index, bool notify = false);
  int getSelectedIndex() const noexcept { return selected; }
  void setItemText(int index, const juce::String &text);
  /** One hover explanation per button (falls back to the control's tooltip). */
  void setItemTooltips(juce::StringArray tips) { itemTips = std::move(tips); }
  juce::String getTooltip() override;
  std::function<void(int)> onChange;

  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  void enablementChanged() override { repaint(); }

private:
  juce::StringArray items, itemTips;
  int selected = 0;
  juce::Rectangle<float> segmentBounds(int index) const;
};

/** Output-format tile: small aspect rectangle + ratio + platform. */
class FormatTile : public juce::Button {
public:
  FormatTile(int aspectW, int aspectH, juce::String title,
             juce::String subtitle);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;

private:
  int aspectW, aspectH;
  juce::String title, subtitle;
};

/** Big round record / stop button for the centre band. */
class RecordButton : public juce::Button, private juce::Timer {
public:
  RecordButton();
  void setRecording(bool shouldShowRecording);
  bool isShowingRecording() const noexcept { return recording; }
  /** Live states get colour: red + blinking while recording, yellow +
   *  pulsing while paused. A count-in shows the plain stop icon. */
  void setLiveState(bool isRecordingLive, bool isPaused);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;

private:
  void timerCallback() override;
  bool recording = false, live = false, paused = false;
  float pulse = 0.0f;
  void updateTimer();
};

/** Outlined box button with an optional folder icon and chevron. */
class OutlineButton : public juce::Button {
public:
  explicit OutlineButton(const juce::String &text, bool chevron = false);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;
  void setLeadingIcon(bool folder) {
    showFolder = folder;
    repaint();
  }

private:
  bool chevron;
  bool showFolder = false;
};

/** Font chooser: ‹ Name › with the name drawn in its own typeface; arrows
 *  step through the list, clicking the name opens a menu of all of them. */
class FontSelector : public juce::Component {
public:
  FontSelector();
  void setFont(const juce::String &family);
  const juce::String &getFont() const noexcept { return current; }
  std::function<void(const juce::String &)> onChange;

  void paint(juce::Graphics &) override;
  void mouseDown(const juce::MouseEvent &) override;
  void enablementChanged() override { repaint(); }

private:
  juce::String current;
  void step(int delta);
  void showMenu();
};

/** Small output preview: the real (cropped) capture frame, the camera
 *  bubble and the caption, laid out exactly as the recorder will. */
class FramePreview : public juce::Component {
public:
  void setSource(const juce::Image &frame, const dawcast::CropBox &box);
  void setFormat(int width, int height);
  void setFill(bool shouldFill);
  void setCaption(const juce::String &text, const dawcast::TextStyle &style);
  void setPip(const dawcast::PipSettings &pip, const juce::Image &cameraFrame);
  void setVisualizer(const dawcast::AudioVisualizer *vis) { visualizer = vis; repaint(); }
  /** Audio-reactive extras, animated from the visualizer's live analysis. */
  void setReactive(const dawcast::ReactiveFx &f) { fx = f; repaint(); }
  /** Dragged layers snap their centre to a 12 x 12 grid (thirds, quarters, middle). */
  void setSnap(bool s) { snapLayers = s; }
  /** Brand kit: lower third (shown so you can see it), and a card preview
   *  (1 intro / 2 end card) `cardT` seconds in. */
  void setBrand(const dawcast::BrandKit &k, const juce::Image &logo, bool lowerThird, int card = 0,
                double cardT = 0.0) {
    kit = k; kitLogo = logo; showLowerThird = lowerThird; cardMode = card; cardTime = cardT; repaint();
  }
  /** Click ripple at the mouse, `age` seconds after the click (< 0 = none). */
  void setRipple(double age) { if (age != rippleAge) { rippleAge = age; repaint(); } }
  /** Follow + highlight: where the mouse is, as a fraction of the (cropped) source. */
  /** `pxPerPt`: source-image pixels per screen point (sizes the ring like the arrow). */
  void setCursor(bool show, double fx, double fy, double pxPerPt = 1.0, bool known = false) {
    known = known || show; // position known (click ripples) even without the highlight ring
    if (show != cursorShown || known != cursorKnown || std::abs(fx - cursorX) > 1e-4 ||
        std::abs(fy - cursorY) > 1e-4 || std::abs(pxPerPt - cursorPxPerPt) > 1e-3) {
      cursorShown = show; cursorKnown = known; cursorX = fx; cursorY = fy; cursorPxPerPt = pxPerPt; repaint();
    }
  }
  /** App template: safe area for text / bubble + the app's UI drawn as guides. */
  void setPlatform(int p) { if (p != platform) { platform = p; repaint(); } }
  void setShowGuides(bool g) { if (g != guides) { guides = g; repaint(); } }
  /** EXTRA > SAFE ZONES off: no app safe areas (layout) and no guides. */
  void setSafeZones(bool on) { if (on != safeZonesOn) { safeZonesOn = on; repaint(); } }
  /** Free drag: the camera bubble (centre x, y as fractions), the
   *  visualizer and the caption (vertical centre as a fraction). */
  std::function<void(double, double)> onPipMoved;
  std::function<void(float)> onVisMoved, onCaptionMoved;
  std::function<void(double, double)> onWatermarkMoved; ///< centre x, y (fractions)
  void mouseDown(const juce::MouseEvent &) override;
  void mouseDrag(const juce::MouseEvent &) override;
  void mouseUp(const juce::MouseEvent &) override;
  void mouseMove(const juce::MouseEvent &) override;
  void setWatermark(const juce::String &text, const juce::Image &logo, int corner, float opacity,
                    float posX = -1.0f, float posY = -1.0f) {
    if (logo.getPixelData() != wmLogo.getPixelData())
      ++wmLogoSerial;
    wmText = text; wmLogo = logo; wmCorner = corner; wmOpacity = opacity; wmX = posX; wmY = posY; repaint();
  }
  void setTitleCard(const juce::String &text, bool show) {
    if (text != titleText || show != showTitle) { titleText = text; showTitle = show; repaint(); }
  }
  void paint(juce::Graphics &) override;

private:
  int outW = 1080, outH = 1920;
  bool fill = true;
  juce::String caption;
  dawcast::TextStyle captionStyle;
  juce::Image source, pipFrame, wmLogo;
  dawcast::CropBox crop;
  dawcast::PipSettings pip;
  const dawcast::AudioVisualizer *visualizer = nullptr;
  dawcast::ReactiveFx fx;
  bool snapLayers = false, cursorShown = false;
  double cursorX = 0.5, cursorY = 0.5, cursorPxPerPt = 1.0;
  dawcast::BrandKit kit;
  juce::Image kitLogo;
  bool showLowerThird = false, cursorKnown = false;
  int cardMode = 0;
  double cardTime = 0.0, rippleAge = -1.0;
  juce::Image baseCache, comp, textCache; ///< cached screen picture, scratch, text layer
  juce::String baseCacheKey, textCacheKey;
  juce::uint64 sourceSerial = 0, wmLogoSerial = 0;
  int platform = dawcast::kUniversal;
  // Hit areas from the last paint (canvas pixels) + the frame on screen.
  juce::Rectangle<float> lastFrame, captionBox, pipBox, visBox;
  enum class DragWhat { None, Pip, Caption, Vis, Watermark } dragWhat = DragWhat::None;
  juce::Rectangle<float> wmBox;
  float wmX = -1.0f, wmY = -1.0f;
  juce::Rectangle<float> boxFor(DragWhat d) const {
    return d == DragWhat::Pip ? pipBox : d == DragWhat::Caption ? captionBox : d == DragWhat::Watermark ? wmBox : visBox;
  }
  juce::Point<float> dragOffset; // pointer to element centre, canvas pixels
  juce::Point<float> toCanvas(juce::Point<float> p) const;
  DragWhat hitTest(juce::Point<float> canvasPos) const;
  bool guides = true, safeZonesOn = true;
  void drawAppGuides(juce::Graphics &, juce::Rectangle<float> frame) const;
  juce::String wmText, titleText;
  int wmCorner = 3;
  float wmOpacity = 0.8f;
  bool showTitle = false;
  void drawDawMock(juce::Graphics &, juce::Rectangle<float> area) const;
};

/** Live view of the capture source with the aspect-locked focus box. */
class LivePreview : public juce::Component {
public:
  void setFrame(const juce::Image &frame);
  void setFormat(int width, int height);
  void setFill(bool shouldFill);
  void setCrop(const dawcast::CropBox &box);
  const dawcast::CropBox &getCrop() const noexcept { return crop; }
  void setMessage(const juce::String &text);
  void setLocked(bool isLocked);
  /** Follow-mouse mode: the box position is driven from outside (only its
   *  size can be changed by the user). */
  void setFollow(bool shouldFollow);
  /** Free format: the next drag draws a new frame shape on the preview.
   *  onBoxDrawn gets it as a fraction of the source (x, y, w, h). */
  void setDrawMode(bool shouldDraw);
  bool isDrawing() const noexcept { return drawMode; }
  std::function<void(juce::Rectangle<double>)> onBoxDrawn;
  /** Snap the box to a grid (eighths + thirds of the frame, zoom in 5% steps). */
  void setSnap(bool shouldSnap) { snap = shouldSnap; repaint(); }
  static dawcast::CropBox snapped(dawcast::CropBox b);
  /** Moves the box without notifying (follow-mouse animation). */
  void showCropPosition(const dawcast::CropBox &b);
  const juce::Image &getFrame() const noexcept { return frame; }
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
  bool fill = true, locked = false, follow = false, snap = false, drawMode = false;
  juce::Rectangle<float> drawnRect;
  dawcast::CropBox crop;
  juce::String message;
  enum class Drag { None, Move, Resize } drag = Drag::None;
  dawcast::CropBox dragStart;
  juce::Point<float> dragOrigin;

  juce::Rectangle<float> frameArea() const;
  juce::Rectangle<float> boxArea() const;
  bool nearCorner(juce::Point<float> p) const;
  void setCropAndNotify(dawcast::CropBox b);
};

/** Two peak meters (L/R) with decay; vertical for the centre band. */
class LevelMeter : public juce::Component {
public:
  void pushLevels(float left, float right);
  void paint(juce::Graphics &) override;

private:
  std::array<float, 2> level{}, hold{};
};

/** Small text-only button (e.g. "Show in Finder"). */
class TextLink : public juce::Button {
public:
  explicit TextLink(const juce::String &text, bool onDark = false);
  void paintButton(juce::Graphics &, bool highlighted, bool down) override;
  void setFontSize(float px) { fontSize = px; repaint(); }

private:
  bool onDark;
  float fontSize = 15.0f;
};

} // namespace dawcast::ui
