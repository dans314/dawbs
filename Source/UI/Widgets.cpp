#include "Widgets.h"
#include "../Caption.h"

namespace dawcast::ui {

namespace {
juce::Rectangle<float> fitAspect(juce::Rectangle<float> box, float aw, float ah) {
  const float scale = std::min(box.getWidth() / aw, box.getHeight() / ah);
  return juce::Rectangle<float>(aw * scale, ah * scale).withCentre(box.getCentre());
}

juce::Rectangle<float> coverAspect(juce::Rectangle<float> box, float aw, float ah) {
  const float scale = std::max(box.getWidth() / aw, box.getHeight() / ah);
  return juce::Rectangle<float>(aw * scale, ah * scale).withCentre(box.getCentre());
}

void beginDisabled(juce::Graphics &g, const juce::Component &c) {
  if (!c.isEnabled())
    g.beginTransparencyLayer(0.4f);
}
void endDisabled(juce::Graphics &g, const juce::Component &c) {
  if (!c.isEnabled())
    g.endTransparencyLayer();
}
} // namespace

// ─── PanelLookAndFeel ─────────────────────────────────────────────

PanelLookAndFeel::PanelLookAndFeel() { refreshColours(); }

void PanelLookAndFeel::refreshColours() {
  setColour(juce::ResizableWindow::backgroundColourId, colours::paper);
  setColour(juce::TextEditor::backgroundColourId, colours::paperBright);
  setColour(juce::TextEditor::textColourId, colours::ink);
  setColour(juce::TextEditor::highlightColourId, colours::haint.withAlpha(0.6f));
  setColour(juce::TextEditor::highlightedTextColourId, colours::ink);
  setColour(juce::TextEditor::outlineColourId, colours::line);
  setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
  setColour(juce::CaretComponent::caretColourId, colours::accent);
  setColour(juce::PopupMenu::backgroundColourId, colours::paperBright);
  setColour(juce::PopupMenu::textColourId, colours::ink);
  setColour(juce::PopupMenu::headerTextColourId, colours::accent);
  setColour(juce::PopupMenu::highlightedBackgroundColourId, colours::wash);
  setColour(juce::PopupMenu::highlightedTextColourId, colours::ink);
  setColour(juce::ScrollBar::thumbColourId, colours::line);
  setColour(juce::TooltipWindow::backgroundColourId, colours::footer);
  setColour(juce::TooltipWindow::textColourId, juce::Colours::white);
  setColour(juce::Slider::thumbColourId, colours::accent);
  setColour(juce::Slider::trackColourId, colours::accent);
  setColour(juce::Slider::backgroundColourId, colours::line);
}

void PanelLookAndFeel::drawRotarySlider(juce::Graphics &g, int x, int y, int width, int height,
                                        float pos, float a0, float a1, juce::Slider &sl) {
  // Big readable knob: dark well, thick white value arc from the 0 dB point,
  // white cap with a pointer line.
  const auto bounds = juce::Rectangle<float>((float)x, (float)y, (float)width, (float)height).reduced(3.0f);
  const float d = juce::jmin(bounds.getWidth(), bounds.getHeight());
  const auto c = bounds.getCentre();
  const float r = d * 0.5f, track = juce::jmax(4.0f, d * 0.11f);
  const float angle = a0 + pos * (a1 - a0);
  const double range = sl.getMaximum() - sl.getMinimum();
  const float zeroPos = range > 0 ? (float)((0.0 - sl.getMinimum()) / range) : 0.0f;
  const float zeroAngle = a0 + juce::jlimit(0.0f, 1.0f, zeroPos) * (a1 - a0);

  juce::Path bg;
  bg.addCentredArc(c.x, c.y, r - track * 0.5f, r - track * 0.5f, 0, a0, a1, true);
  g.setColour(sl.findColour(juce::Slider::rotarySliderOutlineColourId));
  g.strokePath(bg, juce::PathStrokeType(track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  if (std::abs(angle - zeroAngle) > 0.01f) {
    juce::Path val;
    val.addCentredArc(c.x, c.y, r - track * 0.5f, r - track * 0.5f, 0, juce::jmin(zeroAngle, angle),
                      juce::jmax(zeroAngle, angle), true);
    g.setColour(sl.findColour(juce::Slider::rotarySliderFillColourId));
    g.strokePath(val, juce::PathStrokeType(track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  }
  // 0 dB tick
  g.setColour(juce::Colours::white.withAlpha(0.7f));
  g.fillEllipse(juce::Rectangle<float>(3.0f, 3.0f).withCentre(c.getPointOnCircumference(r + 2.0f, zeroAngle)));
  const float capR = r - track - 3.0f;
  g.setColour(juce::Colours::black.withAlpha(0.25f));
  g.fillEllipse(juce::Rectangle<float>(capR * 2, capR * 2).withCentre(c.translated(0, 1.5f)));
  g.setColour(sl.findColour(juce::Slider::thumbColourId));
  g.fillEllipse(juce::Rectangle<float>(capR * 2, capR * 2).withCentre(c));
  g.setColour(sl.findColour(juce::Slider::rotarySliderOutlineColourId));
  g.drawLine(juce::Line<float>(c.getPointOnCircumference(capR * 0.25f, angle), c.getPointOnCircumference(capR * 0.85f, angle)), 3.0f);
}

void PanelLookAndFeel::fillTextEditorBackground(juce::Graphics &g, int width,
                                                int height, juce::TextEditor &) {
  g.setColour(colours::paperBright);
  g.fillRoundedRectangle(juce::Rectangle<float>(0, 0, (float)width, (float)height),
                         kRadius);
}

void PanelLookAndFeel::drawTextEditorOutline(juce::Graphics &g, int width,
                                             int height, juce::TextEditor &te) {
  const auto r = juce::Rectangle<float>(0, 0, (float)width, (float)height).reduced(0.5f);
  const bool focused = te.hasKeyboardFocus(true) && !te.isReadOnly();
  g.setColour(focused ? colours::accent : colours::line);
  g.drawRoundedRectangle(r, kRadius, focused ? 1.5f : 1.0f);
}

void PanelLookAndFeel::drawLinearSlider(juce::Graphics &g, int x, int y, int width,
                                        int height, float sliderPos, float, float,
                                        juce::Slider::SliderStyle, juce::Slider &s) {
  // Goodhertz-style: hairline track with end ticks, square handle.
  const float cy = (float)y + (float)height * 0.5f;
  const float x0 = (float)x + 6.0f, x1 = (float)(x + width) - 6.0f;
  if (!s.isEnabled())
    g.beginTransparencyLayer(0.4f);
  g.setColour(colours::inkMuted);
  g.fillRect(x0, cy - 0.5f, x1 - x0, 1.0f);
  g.fillRect(x0, cy - 5.0f, 1.0f, 10.0f);
  g.fillRect(x1 - 1.0f, cy - 5.0f, 1.0f, 10.0f);
  g.setColour(colours::accent.withAlpha(0.5f));
  g.fillRect(x0, cy - 1.0f, juce::jmax(0.0f, sliderPos - x0), 2.0f);
  g.setColour(colours::accent);
  g.fillRect(juce::Rectangle<float>(13.0f, 13.0f).withCentre({sliderPos, cy}));
  if (!s.isEnabled())
    g.endTransparencyLayer();
}

// ─── SegmentedControl (tag buttons) ───────────────────────────────

SegmentedControl::SegmentedControl(juce::StringArray itemsIn)
    : items(std::move(itemsIn)) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void SegmentedControl::setSelectedIndex(int index, bool notify) {
  index = juce::jlimit(0, juce::jmax(0, items.size() - 1), index);
  if (index == selected)
    return;
  selected = index;
  repaint();
  if (notify && onChange)
    onChange(selected);
}

juce::String SegmentedControl::getTooltip() {
  if (!itemTips.isEmpty()) {
    const auto p = getMouseXYRelative().toFloat();
    for (int i = 0; i < items.size(); ++i)
      if (segmentBounds(i).contains(p) && itemTips[i].isNotEmpty())
        return itemTips[i];
  }
  return juce::SettableTooltipClient::getTooltip();
}

void SegmentedControl::setItemText(int index, const juce::String &text) {
  if (juce::isPositiveAndBelow(index, items.size()) && items[index] != text) {
    items.set(index, text);
    repaint();
  }
}

juce::Rectangle<float> SegmentedControl::segmentBounds(int index) const {
  const auto b = getLocalBounds().toFloat();
  const float gap = 5.0f;
  const int n = juce::jmax(1, items.size());
  const float w = (b.getWidth() - gap * (float)(n - 1)) / (float)n;
  return {b.getX() + (w + gap) * (float)index, b.getY(), w, b.getHeight()};
}

void SegmentedControl::paint(juce::Graphics &g) {
  beginDisabled(g, *this);
  for (int i = 0; i < items.size(); ++i) {
    const auto seg = segmentBounds(i).reduced(0.5f);
    const bool on = (i == selected);
    if (on) {
      g.setColour(colours::accent);
      g.fillRoundedRectangle(seg, kRadius);
    } else {
      g.setColour(colours::paperBright);
      g.fillRoundedRectangle(seg, kRadius);
      g.setColour(colours::wash.darker(0.08f));
      g.drawRoundedRectangle(seg, kRadius, 1.2f);
    }
    g.setColour(on ? juce::Colours::white : colours::accent.withAlpha(0.75f));
    g.setFont(fonts::label(juce::jmin(17.0f, seg.getHeight() * 0.56f)));
    g.drawFittedText(items[i].toUpperCase(), seg.toNearestInt().reduced(2, 0),
                     juce::Justification::centred, 1, 0.55f); // shrink to fit, never "..."
  }
  endDisabled(g, *this);
}

void SegmentedControl::mouseDown(const juce::MouseEvent &e) {
  if (!isEnabled())
    return;
  for (int i = 0; i < items.size(); ++i)
    if (segmentBounds(i).contains(e.position)) {
      // Re-clicking the selected tag still notifies (e.g. "Window ▾" menus).
      if (i == selected) {
        if (onChange)
          onChange(i);
      } else {
        setSelectedIndex(i, true);
      }
      return;
    }
}

// ─── FormatTile ───────────────────────────────────────────────────

FormatTile::FormatTile(int w, int h, juce::String t, juce::String s)
    : juce::Button(t), aspectW(w), aspectH(h), title(std::move(t)),
      subtitle(std::move(s)) {
  setClickingTogglesState(true);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void FormatTile::paintButton(juce::Graphics &g, bool highlighted, bool) {
  const bool on = getToggleState();
  const auto b = getLocalBounds().toFloat().reduced(0.5f);
  beginDisabled(g, *this);

  g.setColour(on ? colours::accent : colours::paperBright);
  g.fillRoundedRectangle(b, kRadius);
  if (!on) {
    g.setColour(highlighted ? colours::accent.withAlpha(0.5f) : colours::wash.darker(0.08f));
    g.drawRoundedRectangle(b, kRadius, 1.2f);
  }

  const auto fg = on ? juce::Colours::white : colours::accent;
  const auto iconBox = juce::Rectangle<float>(b.getX(), b.getY() + 7.0f, b.getWidth(), 20.0f)
                           .withSizeKeepingCentre(24.0f, 20.0f);
  g.setColour(fg);
  g.drawRoundedRectangle(fitAspect(iconBox, (float)aspectW, (float)aspectH), 2.0f, 1.6f);

  g.setFont(fonts::label(17.0f));
  g.drawText(title, b.withTop(b.getY() + 29.0f).withHeight(18.0f).toNearestInt(),
             juce::Justification::centred);
  g.setColour(on ? juce::Colours::white.withAlpha(0.8f) : colours::inkSoft);
  g.setFont(fonts::italic(10.5f));
  g.drawText(subtitle, b.withTop(b.getY() + 47.0f).withHeight(13.0f).toNearestInt(),
             juce::Justification::centred);
  endDisabled(g, *this);
}

// ─── RecordButton (on the centre band) ───────────────────────────

RecordButton::RecordButton() : juce::Button("Record") {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void RecordButton::setRecording(bool r) {
  if (r == recording)
    return;
  recording = r;
  updateTimer();
  repaint();
}

void RecordButton::setLiveState(bool isLive, bool isPaused) {
  if (isLive == live && isPaused == paused)
    return;
  live = isLive;
  paused = isPaused;
  pulse = 0.0f;
  updateTimer();
  repaint();
}

void RecordButton::updateTimer() {
  if (recording || live || paused)
    startTimerHz(30);
  else {
    stopTimer();
    pulse = 0.0f;
  }
}

void RecordButton::timerCallback() {
  pulse += paused ? 0.1f : live ? 0.209f : 0.07f; // blink ~1 Hz, breathe ~2 s
  if (pulse > juce::MathConstants<float>::twoPi)
    pulse -= juce::MathConstants<float>::twoPi;
  repaint();
}

void RecordButton::paintButton(juce::Graphics &g, bool highlighted, bool down) {
  const float size = (float)juce::jmin(getWidth(), getHeight());
  const auto b = juce::Rectangle<float>(size, size)
                     .withCentre(getLocalBounds().toFloat().getCentre())
                     .reduced(3.0f);
  if (!isEnabled())
    g.beginTransparencyLayer(0.4f);
  const float shrink = down ? 2.0f : 0.0f;
  const float wave = 0.5f + 0.5f * std::sin(pulse); // 0..1

  if (live || paused) {
    // Recording: solid red, blinking about once a second.
    // Paused: amber-yellow, slow soft pulse (breathing).
    const auto red = juce::Colour(0xffe5322d), yellow = juce::Colour(0xffffc21a);
    const bool blinkOn = std::fmod(pulse, juce::MathConstants<float>::twoPi) < juce::MathConstants<float>::pi;
    const auto fillCol = paused ? yellow.withAlpha(0.55f + 0.45f * wave)
                                : red.withAlpha(blinkOn ? 1.0f : 0.35f);
    if (paused || blinkOn) { // glow
      g.setColour((paused ? yellow : red).withAlpha(paused ? 0.25f * wave : 0.3f));
      g.fillEllipse(b.expanded(1.5f));
    }
    g.setColour(fillCol);
    g.fillEllipse(b.reduced(2.0f + shrink));
    g.setColour(juce::Colours::white);
    g.drawEllipse(b, 3.0f);
    const auto ink = paused ? juce::Colour(0xff3a2a00) : juce::Colours::white;
    g.setColour(ink);
    if (paused) { // pause bars
      const auto ic = juce::Rectangle<float>(size * 0.28f, size * 0.3f).withCentre(b.getCentre());
      const float bw = ic.getWidth() * 0.34f;
      g.fillRoundedRectangle(ic.withWidth(bw), 2.0f);
      g.fillRoundedRectangle(ic.withTrimmedLeft(ic.getWidth() - bw), 2.0f);
    } else {
      const auto sq = juce::Rectangle<float>(size * 0.3f, size * 0.3f).withCentre(b.getCentre());
      g.fillRoundedRectangle(sq, size * 0.04f);
    }
    if (!isEnabled())
      g.endTransparencyLayer();
    return;
  }

  const float ringAlpha = recording ? 0.45f + 0.55f * wave : 1.0f;
  g.setColour(juce::Colours::white.withAlpha(ringAlpha));
  g.drawEllipse(b, 3.5f);

  if (recording) {
    const auto sq = juce::Rectangle<float>(size * 0.3f, size * 0.3f)
                        .withCentre(b.getCentre())
                        .reduced(shrink);
    g.setColour(juce::Colours::white);
    g.fillRoundedRectangle(sq, size * 0.04f);
  } else {
    const auto dot = b.reduced(size * 0.12f + shrink);
    g.setColour(highlighted ? colours::wash : juce::Colours::white);
    g.fillEllipse(dot);
    g.setColour(colours::band);
    g.fillEllipse(dot.withSizeKeepingCentre(size * 0.16f, size * 0.16f));
  }
  if (!isEnabled())
    g.endTransparencyLayer();
}

// ─── OutlineButton ────────────────────────────────────────────────

OutlineButton::OutlineButton(const juce::String &text, bool chev)
    : juce::Button(text), chevron(chev) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void OutlineButton::paintButton(juce::Graphics &g, bool highlighted, bool down) {
  const auto b = getLocalBounds().toFloat().reduced(0.75f);
  beginDisabled(g, *this);
  g.setColour(down ? colours::wash : colours::paperBright);
  g.fillRoundedRectangle(b, kRadius);
  g.setColour(highlighted ? colours::accent : colours::accent.withAlpha(0.6f));
  g.drawRoundedRectangle(b, kRadius, 1.5f);

  auto content = b.reduced(10.0f, 0.0f);
  if (showFolder) {
    const auto ic = content.removeFromLeft(14.0f).withSizeKeepingCentre(14.0f, 11.0f);
    juce::Path folder;
    folder.startNewSubPath(ic.getX(), ic.getBottom());
    folder.lineTo(ic.getX(), ic.getY());
    folder.lineTo(ic.getX() + ic.getWidth() * 0.4f, ic.getY());
    folder.lineTo(ic.getX() + ic.getWidth() * 0.52f, ic.getY() + 2.0f);
    folder.lineTo(ic.getRight(), ic.getY() + 2.0f);
    folder.lineTo(ic.getRight(), ic.getBottom());
    folder.closeSubPath();
    g.setColour(colours::accent);
    g.strokePath(folder, juce::PathStrokeType(1.3f));
    content.removeFromLeft(7.0f);
  }
  if (chevron) {
    const auto cv = content.removeFromRight(10.0f).withSizeKeepingCentre(8.0f, 5.0f);
    juce::Path p;
    p.startNewSubPath(cv.getX(), cv.getY());
    p.lineTo(cv.getCentreX(), cv.getBottom());
    p.lineTo(cv.getRight(), cv.getY());
    g.setColour(colours::accent);
    g.strokePath(p, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                         juce::PathStrokeType::rounded));
    content.removeFromRight(6.0f);
  }
  g.setColour(colours::ink);
  g.setFont(fonts::sans(12.5f, true));
  g.drawText(getButtonText(), content.toNearestInt(), juce::Justification::centredLeft, true);
  endDisabled(g, *this);
}

// ─── FontSelector ─────────────────────────────────────────────────

namespace {
/** Popup menu row that shows a font name in its own typeface. */
struct FontMenuItem : public juce::PopupMenu::CustomComponent {
  explicit FontMenuItem(juce::String f) : family(std::move(f)) {}
  void getIdealSize(int &w, int &h) override {
    w = 240;
    h = 30;
  }
  void paint(juce::Graphics &g) override {
    g.fillAll(isItemHighlighted() ? colours::wash : colours::paperBright);
    g.setColour(colours::ink);
    g.setFont(fonts::caption(family, 19.0f));
    g.drawText(family, getLocalBounds().reduced(12, 0), juce::Justification::centredLeft);
  }
  juce::String family;
};
} // namespace

FontSelector::FontSelector() : current(captionFonts()[0]) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void FontSelector::setFont(const juce::String &family) {
  current = family.isNotEmpty() ? family : captionFonts()[0];
  repaint();
}

void FontSelector::step(int delta) {
  const auto &list = captionFonts();
  int i = list.indexOf(current);
  i = (i < 0 ? 0 : i + delta + list.size()) % list.size();
  current = list[i];
  repaint();
  if (onChange)
    onChange(current);
}

void FontSelector::showMenu() {
  juce::PopupMenu menu;
  const auto &list = captionFonts();
  for (int i = 0; i < list.size(); ++i) {
    juce::PopupMenu::Item item;
    item.itemID = i + 1;
    item.isTicked = list[i] == current;
    item.customComponent = new FontMenuItem(list[i]);
    menu.addItem(item);
  }
  menu.setLookAndFeel(&getLookAndFeel()); // light menu, not JUCE's dark default
  menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this),
                     [safe = juce::Component::SafePointer<FontSelector>(this)](int id) {
                       if (safe == nullptr || id <= 0)
                         return;
                       safe->current = captionFonts()[id - 1];
                       safe->repaint();
                       if (safe->onChange)
                         safe->onChange(safe->current);
                     });
}

void FontSelector::paint(juce::Graphics &g) {
  const auto b = getLocalBounds().toFloat().reduced(0.75f);
  beginDisabled(g, *this);
  g.setColour(colours::paperBright);
  g.fillRoundedRectangle(b, kRadius);
  g.setColour(colours::accent.withAlpha(0.6f));
  g.drawRoundedRectangle(b, kRadius, 1.5f);

  g.setColour(colours::accent.withAlpha(0.7f));
  g.setFont(fonts::sans(18.0f));
  g.drawText(juce::String::fromUTF8("‹"), b.withWidth(22.0f).toNearestInt(),
             juce::Justification::centred);
  g.drawText(juce::String::fromUTF8("›"),
             b.withLeft(b.getRight() - 22.0f).toNearestInt(), juce::Justification::centred);

  g.setColour(colours::accent);
  g.setFont(fonts::caption(current, juce::jmin(19.0f, b.getHeight() * 0.62f)));
  g.drawFittedText(current, b.reduced(24.0f, 0.0f).toNearestInt(),
                   juce::Justification::centred, 1, 0.7f);
  endDisabled(g, *this);
}

void FontSelector::mouseDown(const juce::MouseEvent &e) {
  if (!isEnabled())
    return;
  if (e.position.x < 24.0f)
    step(-1);
  else if (e.position.x > (float)getWidth() - 24.0f)
    step(+1);
  else
    showMenu();
}

// ─── FramePreview ─────────────────────────────────────────────────

void FramePreview::setSource(const juce::Image &f, const dawcast::CropBox &b) {
  source = f;
  ++sourceSerial; // a new picture (addresses can be reused, so count instead)
  crop = b;
  repaint();
}
void FramePreview::setFormat(int w, int h) {
  outW = juce::jmax(1, w);
  outH = juce::jmax(1, h);
  repaint();
}
void FramePreview::setFill(bool f) {
  fill = f;
  repaint();
}
void FramePreview::setCaption(const juce::String &t, const dawcast::TextStyle &st) {
  caption = t;
  captionStyle = st;
  repaint();
}
void FramePreview::setPip(const dawcast::PipSettings &p, const juce::Image &cam) {
  pip = p;
  pipFrame = cam;
  repaint();
}

void FramePreview::drawDawMock(juce::Graphics &g, juce::Rectangle<float> a) const {
  g.setColour(juce::Colour(0xff1a2226));
  g.fillRect(a);
  g.setColour(juce::Colour(0xff263236));
  g.fillRect(a.withHeight(a.getHeight() * 0.09f));
  const auto body = a.withTrimmedTop(a.getHeight() * 0.11f);
  g.setColour(juce::Colour(0xff212c30));
  g.fillRect(body.withWidth(a.getWidth() * 0.12f));
  static const juce::uint32 clipColours[] = {0xff5aa9b4, 0xff9fd6d3, 0xff3f8f9b,
                                             0xffc9e9e4, 0xff74bcc2, 0xff2b6f7b};
  static const float starts[6][3] = {{0.14f, 0.42f, 0.70f}, {0.20f, 0.55f, 0.0f},
                                     {0.14f, 0.30f, 0.62f}, {0.36f, 0.80f, 0.0f},
                                     {0.14f, 0.50f, 0.0f},  {0.25f, 0.66f, 0.0f}};
  const float rowH = body.getHeight() / 6.0f;
  for (int r = 0; r < 6; ++r)
    for (int c = 0; c < 3; ++c) {
      const float s = starts[r][c];
      if (s <= 0.0f)
        continue;
      const juce::Rectangle<float> clip(a.getX() + a.getWidth() * s,
                                        body.getY() + rowH * (float)r + rowH * 0.18f,
                                        a.getWidth() * 0.2f, rowH * 0.64f);
      g.setColour(juce::Colour(clipColours[r]).withAlpha(0.85f));
      g.fillRoundedRectangle(clip.getIntersection(a), 1.5f);
    }
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.fillRect(juce::Rectangle<float>(a.getX() + a.getWidth() * 0.47f, a.getY(), 1.0f,
                                    a.getHeight()));
}

void FramePreview::drawAppGuides(juce::Graphics &g, juce::Rectangle<float> frame) const {
  // What the app covers: shaded edges + its button rail + a sketch of its
  // caption; the dashed line is the safe area (centred, with the notch the
  // like / comment / share buttons take out of its lower right).
  const auto z = dawcast::safeZoneFor(platform == dawcast::kAllApps ? dawcast::kUniversal : platform,
                                      outW, outH);
  if (!z.active())
    return;
  const float W = frame.getWidth(), H = frame.getHeight();
  const float x0 = frame.getX() + W * (float)z.left, x1 = frame.getRight() - W * (float)z.right;
  const float y0 = frame.getY() + H * (float)z.top, y1 = frame.getBottom() - H * (float)z.bottom;
  const bool notch = z.rail > z.right && z.railTop < 1.0 - z.bottom;
  const float railX = frame.getRight() - W * (float)z.rail;
  const float railY = frame.getY() + H * (float)z.railTop;
  juce::Path safe;
  safe.startNewSubPath(x0, y0);
  safe.lineTo(x1, y0);
  if (notch) {
    safe.lineTo(x1, railY);
    safe.lineTo(railX, railY);
    safe.lineTo(railX, y1);
  } else {
    safe.lineTo(x1, y1);
  }
  safe.lineTo(x0, y1);
  safe.closeSubPath();
  {
    juce::Path covered;
    covered.addRectangle(frame);
    covered.addPath(safe);
    covered.setUsingNonZeroWinding(false);
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillPath(covered);
  }
  const bool videoApp = platform <= dawcast::kAllApps;
  g.setColour(juce::Colours::white.withAlpha(0.35f));
  if (videoApp && z.rail > 0.0) { // the button stack, centred in its rail
    const float d = juce::jmin(W * (float)z.rail * 0.62f, W * 0.075f);
    const float cx = frame.getRight() - W * (float)z.rail * 0.5f;
    for (int i = 0; i < 4; ++i)
      g.fillEllipse(cx - d * 0.5f, railY + H * 0.03f + (d + H * 0.03f) * (float)i, d, d);
  }
  if (videoApp) {
    g.fillRoundedRectangle(frame.getX() + W * 0.05f, frame.getBottom() - H * (float)z.bottom * 0.55f,
                           W * 0.36f, H * 0.016f, 1.0f);
    g.fillRoundedRectangle(frame.getX() + W * 0.05f, frame.getBottom() - H * (float)z.bottom * 0.42f,
                           W * 0.55f, H * 0.013f, 1.0f);
  }
  // safe area outline
  const float dash[] = {4.0f, 3.0f};
  juce::Path dashed;
  juce::PathStrokeType(1.0f).createDashedStroke(dashed, safe, dash, 2);
  g.setColour(colours::haint.withAlpha(0.9f));
  g.fillPath(dashed);
}

void FramePreview::paint(juce::Graphics &g) {
  const auto box = getLocalBounds().toFloat().reduced(1.0f);
  const auto frame = fitAspect(box, (float)outW, (float)outH);
  const float radius = juce::jmin(8.0f, frame.getWidth() * 0.06f);
  const auto zone = safeZonesOn ? dawcast::safeZoneFor(platform == dawcast::kAllApps ? dawcast::kUniversal : platform,
                                                       outW, outH)
                                : dawcast::SafeZone{};

  g.saveState();
  juce::Path clipPath;
  clipPath.addRoundedRectangle(frame, radius);
  g.reduceClipRegion(clipPath);

  // Compose the frame offscreen (so the visualizer can draw into its pixels,
  // exactly like the recorder does into the video canvas).
  const int fw = juce::jmax(2, juce::roundToInt(frame.getWidth()));
  const int fh = juce::jmax(2, juce::roundToInt(frame.getHeight()));
  // The screen picture only changes with a new frame / crop: cache it, so a
  // repaint for the visualizer (30x a second) doesn't rescale it every time.
  const juce::String baseKey = juce::String(sourceSerial) + "|" +
                               juce::String(crop.centreX) + "," + juce::String(crop.centreY) + "," +
                               juce::String(crop.zoom) + "|" + juce::String((int)fill) + "|" + juce::String(fw) +
                               "x" + juce::String(fh) + "|" + juce::String(outW) + "x" + juce::String(outH);
  if (baseKey != baseCacheKey || !baseCache.isValid()) {
    baseCacheKey = baseKey;
    baseCache = juce::Image(juce::Image::ARGB, fw, fh, true, juce::SoftwareImageType());
    juce::Graphics cg(baseCache);
    cg.fillAll(juce::Colour(0xff030607));
    const juce::Rectangle<float> full(0.0f, 0.0f, (float)fw, (float)fh);
    if (source.isValid()) {
      if (fill) {
        const auto r = dawcast::cropRectFor(source.getWidth(), source.getHeight(), outW, outH, crop);
        cg.drawImage(source, 0, 0, fw, fh, juce::roundToInt(r.x), juce::roundToInt(r.y),
                     juce::roundToInt(r.w), juce::roundToInt(r.h));
      } else {
        cg.drawImage(source, fitAspect(full, (float)source.getWidth(), (float)source.getHeight()));
      }
    } else {
      drawDawMock(cg, fill ? coverAspect(full, 16.0f, 10.0f) : fitAspect(full, 16.0f, 10.0f));
    }
  }
  if (visualizer != nullptr && visualizer->getSettings().style != 0) {
    // the visualizer draws into a copy of the cached picture
    if (!comp.isValid() || comp.getWidth() != fw || comp.getHeight() != fh)
      comp = juce::Image(juce::Image::ARGB, fw, fh, true, juce::SoftwareImageType());
    {
      const juce::Image::BitmapData src(baseCache, juce::Image::BitmapData::readOnly);
      juce::Image::BitmapData dst(comp, juce::Image::BitmapData::writeOnly);
      for (int y = 0; y < fh; ++y)
        std::memcpy(dst.getLinePointer(y), src.getLinePointer(y), (size_t)fw * (size_t)src.pixelStride);
      if (dst.pixelStride == 4)
        visualizer->render(dst.data, dst.lineStride, fw, fh);
    }
    g.drawImageAt(comp, juce::roundToInt(frame.getX()), juce::roundToInt(frame.getY()));
  } else {
    g.drawImageAt(baseCache, juce::roundToInt(frame.getX()), juce::roundToInt(frame.getY()));
  }
  lastFrame = frame;
  visBox = {};
  if (visualizer != nullptr && dawcast::visHasArea(visualizer->getSettings().style)) {
    int top = 0, areaH = 0;
    dawcast::visualizerArea(visualizer->getSettings(), outW, outH, top, areaH);
    visBox = {0.0f, (float)top, (float)outW, (float)areaH};
  }

  const float sx = frame.getWidth() / (float)outW;
  if (guides && safeZonesOn)
    drawAppGuides(g, frame);

  // Overlay bubble — same geometry the muxer uses.
  pipBox = {};
  if (pip.enabled) {
    auto p = pip;
    p.layout = 0;
    if (const auto bz = dawcast::bubbleZoneFor(platform, outW, outH); zone.active() && bz.active()) {
      p.safeTop = bz.top;
      p.safeBottom = bz.bottom;
      p.safeLeft = bz.left;
      p.safeRight = p.corner >= 2 ? bz.rightFor(1.0, 1.0) : bz.right; // low: clear of the button rail
    }
    const auto r = dawcast::pipRect(outW, outH, p);
    pipBox = {(float)r.x, (float)r.y, (float)r.w, (float)r.h};
    const juce::Rectangle<float> pr(frame.getX() + (float)r.x * sx, frame.getY() + (float)r.y * sx,
                                    (float)r.w * sx, (float)r.h * sx);
    juce::Path shape;
    if (p.cutout && pipFrame.isValid()) {
      // Cutout: just the person (the camera's background removed), no frame.
      const float iw = (float)pipFrame.getWidth(), ih = (float)pipFrame.getHeight();
      g.drawImage(pipFrame, coverAspect(pr, iw, ih));
    } else {
    if (p.circle)
      shape.addEllipse(pr);
    else
      shape.addRoundedRectangle(pr, juce::jmin(pr.getWidth(), pr.getHeight()) * 0.14f);
    {
      juce::Graphics::ScopedSaveState ss(g);
      g.reduceClipRegion(shape);
      g.setColour(juce::Colour(0xff0c0c0c));
      g.fillRect(pr);
      if (pipFrame.isValid()) {
        const float iw = (float)pipFrame.getWidth(), ih = (float)pipFrame.getHeight();
        g.drawImage(pipFrame, p.fit ? fitAspect(pr, iw, ih) : coverAspect(pr, iw, ih));
      } else {
        g.setColour(colours::bandDeep);
        g.fillRect(pr);
        g.setColour(juce::Colours::white.withAlpha(0.8f));
        g.setFont(fonts::label(juce::jmax(6.0f, juce::jmin(pr.getHeight(), pr.getWidth()) * 0.22f)));
        g.drawText("FEED", pr.toNearestInt(), juce::Justification::centred);
      }
    }
    g.setColour(colours::haint);
    g.strokePath(shape, juce::PathStrokeType(juce::jmax(1.0f, (float)outW * 0.004f * sx)));
    }
  }

  // Watermark + caption (the recorder's own renderers) change rarely but are
  // costly (text layout, shadow blur): draw them once into a layer at the
  // screen's real pixel density and reuse it until something changes.
  {
    const float scale = juce::jmax(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const juce::String textKey =
        caption + "|" + juce::JSON::toString(captionStyle.toVar(), true) + "|" + juce::String(outW) + "x" +
        juce::String(outH) + "|" + juce::String(fw) + "x" + juce::String(fh) + "@" + juce::String(scale) + "|" +
        juce::String(platform) + "|" + wmText + "|" +
        juce::String(wmLogoSerial) + "|" + juce::String(wmCorner) +
        "|" + juce::String(wmOpacity) + "|" + juce::String(wmX) + "," + juce::String(wmY);
    if (textKey != textCacheKey) {
      textCacheKey = textKey;
      const int tw = juce::roundToInt(fw * scale), th = juce::roundToInt(fh * scale);
      textCache = juce::Image(juce::Image::ARGB, juce::jmax(1, tw), juce::jmax(1, th), true, juce::SoftwareImageType());
      juce::Graphics tg(textCache);
      tg.addTransform(juce::AffineTransform::scale(scale));
      const juce::Rectangle<float> local(0.0f, 0.0f, (float)fw, (float)fh);
      wmBox = {};
      dawcast::drawWatermark(tg, local, outW, outH, wmText, wmLogo, wmCorner, wmOpacity, zone, wmX, wmY, &wmBox);
      captionBox = {};
      if (caption.isNotEmpty())
        dawcast::drawCaption(tg, local, outW, outH, caption, captionStyle, zone, &captionBox);
    }
    g.drawImageTransformed(textCache, juce::AffineTransform::scale(1.0f / scale)
                                          .translated((float)juce::roundToInt(frame.getX()),
                                                      (float)juce::roundToInt(frame.getY())));
  }

  // While dragging with SNAP on: show the grid the layers snap to.
  if (dragWhat != DragWhat::None && snapLayers) {
    for (int k = 1; k < 12; ++k) {
      const bool major = k % 4 == 0 || k == 6; // thirds + centre
      g.setColour(colours::haint.withAlpha(major ? 0.55f : 0.22f));
      const float x = frame.getX() + frame.getWidth() * (float)k / 12.0f;
      const float y = frame.getY() + frame.getHeight() * (float)k / 12.0f;
      g.drawVerticalLine(juce::roundToInt(x), frame.getY(), frame.getBottom());
      g.drawHorizontalLine(juce::roundToInt(y), frame.getX(), frame.getRight());
    }
  }
  // Mouse highlight (Follow): the same ring the recorder draws.
  if (cursorShown && fill) {
    const auto r = dawcast::cropRectFor(source.isValid() ? source.getWidth() : 16, source.isValid() ? source.getHeight() : 9,
                                        outW, outH, crop);
    const double sw = source.isValid() ? source.getWidth() : 16, sh = source.isValid() ? source.getHeight() : 9;
    const double px = (cursorX * sw - r.x) / juce::jmax(1.0, (double)r.w), py = (cursorY * sh - r.y) / juce::jmax(1.0, (double)r.h);
    if (px >= 0.0 && px <= 1.0 && py >= 0.0 && py <= 1.0) {
      // Same size + place as the recorder's ring: over the arrow, a tad bigger.
      double ccx = 0, ccy = 0, rr = 0;
      dawcast::cursorRingGeometry(frame.getX() + px * frame.getWidth(), frame.getY() + py * frame.getHeight(),
                                  cursorPxPerPt * frame.getWidth() / juce::jmax(1.0, (double)r.w), ccx, ccy, rr);
      const float cx = (float)ccx, cy = (float)ccy;
      const float rad = juce::jmax(3.0f, (float)rr);
      g.setColour(colours::haint.withAlpha(0.22f));
      g.fillEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
      g.setColour(colours::haint.withAlpha(0.95f));
      g.drawEllipse(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, juce::jmax(1.2f, rad * 0.14f));
    }
  }
  // Click ripple (EXTRA > CLICKS), around the mouse like the recorder draws it.
  if (rippleAge >= 0.0 && cursorKnown && fill) {
    const auto r = dawcast::cropRectFor(source.isValid() ? source.getWidth() : 16, source.isValid() ? source.getHeight() : 9,
                                        outW, outH, crop);
    const double sw = source.isValid() ? source.getWidth() : 16, sh = source.isValid() ? source.getHeight() : 9;
    const double px = (cursorX * sw - r.x) / juce::jmax(1.0, (double)r.w), py = (cursorY * sh - r.y) / juce::jmax(1.0, (double)r.h);
    const float ppp = (float)(cursorPxPerPt * frame.getWidth() / juce::jmax(1.0, (double)r.w));
    dawcast::brand::drawRipple(g, frame.getX() + (float)px * frame.getWidth(), frame.getY() + (float)py * frame.getHeight(),
                               14.0f * ppp, rippleAge, juce::Colours::white);
  }
  // Brand kit: lower third (shown while not previewing a card).
  if (showLowerThird && cardMode == 0)
    dawcast::brand::drawLowerThird(g, frame, outW, outH, kit, zone, 1.0f);
  if (cardMode == 1)
    dawcast::brand::drawIntroCard(g, frame, outW, outH, kit, kitLogo, cardTime);
  else if (cardMode == 2)
    dawcast::brand::drawEndCard(g, frame, outW, outH, kit, kitLogo, cardTime);

  // While dragging: outline what's being moved.
  if (dragWhat != DragWhat::None) {
    const auto b = boxFor(dragWhat);
    g.setColour(colours::haint);
    g.drawRect(juce::Rectangle<float>(frame.getX() + b.getX() * sx, frame.getY() + b.getY() * sx,
                                      b.getWidth() * sx, b.getHeight() * sx), 1.5f);
  }
  if (showTitle)
    dawcast::drawTitleCard(g, frame, outW, outH, titleText, captionStyle, zone);

  g.restoreState();
  g.setColour(colours::ink.withAlpha(0.35f));
  g.drawRoundedRectangle(frame, radius, 1.0f);
}

juce::Point<float> FramePreview::toCanvas(juce::Point<float> p) const {
  if (lastFrame.isEmpty())
    return {-1.0f, -1.0f};
  const float s = (float)outW / lastFrame.getWidth();
  return {(p.x - lastFrame.getX()) * s, (p.y - lastFrame.getY()) * s};
}

FramePreview::DragWhat FramePreview::hitTest(juce::Point<float> c) const {
  const float pad = (float)juce::jmin(outW, outH) * 0.02f;
  if (!pipBox.isEmpty() && pipBox.expanded(pad).contains(c) && onPipMoved)
    return DragWhat::Pip;
  if (!wmBox.isEmpty() && wmBox.expanded(pad).contains(c) && onWatermarkMoved)
    return DragWhat::Watermark;
  if (!captionBox.isEmpty() && captionBox.expanded(pad).contains(c) && onCaptionMoved)
    return DragWhat::Caption;
  if (!visBox.isEmpty() && visBox.expanded(0, pad).contains(c) && onVisMoved)
    return DragWhat::Vis;
  return DragWhat::None;
}

void FramePreview::mouseMove(const juce::MouseEvent &e) {
  setMouseCursor(isEnabled() && hitTest(toCanvas(e.position)) != DragWhat::None
                     ? juce::MouseCursor::DraggingHandCursor
                     : juce::MouseCursor::NormalCursor);
}

void FramePreview::mouseDown(const juce::MouseEvent &e) {
  const auto c = toCanvas(e.position);
  dragWhat = isEnabled() ? hitTest(c) : DragWhat::None;
  dragOffset = boxFor(dragWhat).getCentre() - c;
  repaint();
}

void FramePreview::mouseDrag(const juce::MouseEvent &e) {
  if (dragWhat == DragWhat::None)
    return;
  const auto c = toCanvas(e.position) + dragOffset; // new element centre
  double fx = juce::jlimit(0.0, 1.0, (double)c.x / outW);
  double fy = juce::jlimit(0.0, 1.0, (double)c.y / outH);
  if (snapLayers) { // centre on the grid
    fx = std::round(fx * 12.0) / 12.0;
    fy = std::round(fy * 12.0) / 12.0;
  }
  if (dragWhat == DragWhat::Pip && onPipMoved)
    onPipMoved(fx, fy);
  else if (dragWhat == DragWhat::Caption && onCaptionMoved)
    onCaptionMoved((float)fy);
  else if (dragWhat == DragWhat::Watermark && onWatermarkMoved)
    onWatermarkMoved(fx, fy);
  else if (dragWhat == DragWhat::Vis && onVisMoved)
    onVisMoved((float)fy);
}

void FramePreview::mouseUp(const juce::MouseEvent &) {
  dragWhat = DragWhat::None;
  repaint();
}

// ─── LivePreview ──────────────────────────────────────────────────

void LivePreview::setFrame(const juce::Image &f) {
  frame = f;
  repaint();
}
void LivePreview::setFormat(int w, int h) {
  outW = juce::jmax(1, w);
  outH = juce::jmax(1, h);
  repaint();
}
void LivePreview::setFill(bool f) {
  fill = f;
  repaint();
}
void LivePreview::setCrop(const dawcast::CropBox &b) {
  crop = b;
  repaint();
}
void LivePreview::setMessage(const juce::String &t) {
  if (t != message) {
    message = t;
    repaint();
  }
}
void LivePreview::setFollow(bool f) {
  follow = f;
  repaint();
}

void LivePreview::showCropPosition(const dawcast::CropBox &b) {
  crop.centreX = b.centreX;
  crop.centreY = b.centreY;
  repaint();
}

void LivePreview::setLocked(bool l) {
  if (l != locked) {
    locked = l;
    drag = Drag::None;
    repaint();
  }
}

juce::Rectangle<float> LivePreview::frameArea() const {
  const auto box = getLocalBounds().toFloat().reduced(6.0f);
  if (!frame.isValid())
    return box;
  return fitAspect(box, (float)frame.getWidth(), (float)frame.getHeight());
}

juce::Rectangle<float> LivePreview::boxArea() const {
  const auto fa = frameArea();
  if (!frame.isValid())
    return {};
  const auto r = dawcast::cropRectFor(frame.getWidth(), frame.getHeight(), outW, outH, crop);
  const float sx = fa.getWidth() / (float)frame.getWidth();
  const float sy = fa.getHeight() / (float)frame.getHeight();
  return {fa.getX() + (float)r.x * sx, fa.getY() + (float)r.y * sy, (float)r.w * sx,
          (float)r.h * sy};
}

bool LivePreview::nearCorner(juce::Point<float> p) const {
  const auto b = boxArea();
  for (auto c : {b.getTopLeft(), b.getTopRight(), b.getBottomLeft(), b.getBottomRight()})
    if (c.getDistanceFrom(p) < 12.0f)
      return true;
  return false;
}

dawcast::CropBox LivePreview::snapped(dawcast::CropBox b) {
  static const double grid[] = {0.0,   0.125, 0.25, 1.0 / 3.0, 0.375, 0.5,
                                0.625, 2.0 / 3.0, 0.75, 0.875, 1.0};
  auto nearest = [](double v) {
    double best = v, dist = 1e9;
    for (double g : grid)
      if (std::abs(g - v) < dist) {
        dist = std::abs(g - v);
        best = g;
      }
    return best;
  };
  b.centreX = nearest(b.centreX);
  b.centreY = nearest(b.centreY);
  b.zoom = juce::jlimit(0.1, 1.0, std::round(b.zoom * 20.0) / 20.0);
  return b;
}

void LivePreview::setCropAndNotify(dawcast::CropBox b) {
  if (!frame.isValid())
    return;
  if (snap)
    b = snapped(b);
  b.zoom = juce::jlimit(0.1, 1.0, b.zoom);
  const int fw = frame.getWidth(), fh = frame.getHeight();
  const auto r = dawcast::cropRectFor(fw, fh, outW, outH, b);
  b.centreX = (r.x + r.w * 0.5) / fw;
  b.centreY = (r.y + r.h * 0.5) / fh;
  crop = b;
  repaint();
  if (onCropChanged)
    onCropChanged(crop);
}

void LivePreview::paint(juce::Graphics &g) {
  const auto bounds = getLocalBounds().toFloat();
  g.setColour(juce::Colour(0xff0c1416));
  g.fillRoundedRectangle(bounds, kRadius);

  if (!frame.isValid()) {
    g.setColour(colours::haint);
    g.setFont(fonts::sans(12.5f));
    g.drawFittedText(message.isNotEmpty() ? message
                                          : juce::String("Waiting for the preview..."),
                     bounds.reduced(26.0f).toNearestInt(), juce::Justification::centred, 5);
    return;
  }

  const auto fa = frameArea();
  g.drawImage(frame, fa);

  if (drawMode) { // drawing a free-format frame
    g.setColour(juce::Colour(0xff0c1416).withAlpha(0.45f));
    g.fillRect(fa);
    if (!drawnRect.isEmpty()) {
      {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(drawnRect.toNearestInt());
        g.drawImage(frame, fa);
      }
      g.setColour(colours::haint);
      g.drawRect(drawnRect, 2.0f);
      const auto sz = juce::String(juce::roundToInt(drawnRect.getWidth() / fa.getWidth() * frame.getWidth())) +
                      juce::String::fromUTF8(" \xc3\x97 ") +
                      juce::String(juce::roundToInt(drawnRect.getHeight() / fa.getHeight() * frame.getHeight()));
      g.setFont(fonts::label(13.0f));
      g.drawText(sz, drawnRect.withHeight(18.0f).translated(0, -18.0f).toNearestInt(),
                 juce::Justification::centredLeft);
    } else {
      g.setColour(colours::haint);
      g.setFont(fonts::label(18.0f));
      g.drawText("DRAG TO DRAW YOUR FRAME", fa.toNearestInt(), juce::Justification::centred);
    }
    return;
  }

  if (!fill) {
    g.setColour(colours::haint);
    g.drawRect(fa, 2.0f);
    return;
  }

  const auto box = boxArea();
  {
    juce::Graphics::ScopedSaveState ss(g);
    g.excludeClipRegion(box.toNearestInt());
    g.setColour(juce::Colour(0xff0c1416).withAlpha(0.62f));
    g.fillRect(fa);
  }
  if (snap) { // the grid the box snaps to
    for (int i = 1; i < 8; ++i) {
      g.setColour(colours::haint.withAlpha(i == 4 ? 0.55f : 0.22f));
      g.fillRect(fa.getX() + fa.getWidth() * (float)i / 8.0f, fa.getY(), 1.0f, fa.getHeight());
      g.fillRect(fa.getX(), fa.getY() + fa.getHeight() * (float)i / 8.0f, fa.getWidth(), 1.0f);
    }
    g.setColour(colours::haint.withAlpha(0.4f));
    for (int i = 1; i <= 2; ++i) {
      const float t = (float)i / 3.0f;
      const float dash[] = {3.0f, 3.0f};
      g.drawDashedLine({fa.getX() + fa.getWidth() * t, fa.getY(), fa.getX() + fa.getWidth() * t, fa.getBottom()}, dash, 2);
      g.drawDashedLine({fa.getX(), fa.getY() + fa.getHeight() * t, fa.getRight(), fa.getY() + fa.getHeight() * t}, dash, 2);
    }
  }
  g.setColour(juce::Colours::white.withAlpha(0.2f));
  for (int i = 1; i <= 2; ++i) {
    g.fillRect(box.getX() + box.getWidth() * (float)i / 3.0f, box.getY(), 1.0f, box.getHeight());
    g.fillRect(box.getX(), box.getY() + box.getHeight() * (float)i / 3.0f, box.getWidth(), 1.0f);
  }
  g.setColour(locked ? juce::Colours::white : colours::haint);
  g.drawRect(box, 2.0f);
  if (follow) {
    const auto tagFont = fonts::label(13.0f);
    g.setFont(tagFont);
    const float tw = juce::GlyphArrangement::getStringWidth(tagFont, "FOLLOWS MOUSE") + 12.0f;
    const juce::Rectangle<float> tag(box.getX(), juce::jmax(0.0f, box.getY() - 18.0f), tw, 16.0f);
    g.fillRect(tag);
    g.setColour(juce::Colour(0xff0c1416));
    g.drawText("FOLLOWS MOUSE", tag.toNearestInt(), juce::Justification::centred);
  }
  if (!locked)
    for (auto c : {box.getTopLeft(), box.getTopRight(), box.getBottomLeft(), box.getBottomRight()})
      g.fillRect(juce::Rectangle<float>(9.0f, 9.0f).withCentre(c));
}

void LivePreview::setDrawMode(bool d) {
  drawMode = d;
  drawnRect = {};
  setMouseCursor(d ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
  repaint();
}

void LivePreview::mouseMove(const juce::MouseEvent &e) {
  if (drawMode) {
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    return;
  }
  if (locked || !fill || !frame.isValid())
    setMouseCursor(juce::MouseCursor::NormalCursor);
  else if (nearCorner(e.position))
    setMouseCursor(juce::MouseCursor::BottomRightCornerResizeCursor);
  else if (follow)
    setMouseCursor(juce::MouseCursor::NormalCursor);
  else if (boxArea().contains(e.position))
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
  else
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LivePreview::mouseDown(const juce::MouseEvent &e) {
  drag = Drag::None;
  if (drawMode && frame.isValid() && !locked) {
    dragOrigin = e.position;
    drawnRect = {e.position, e.position};
    return;
  }
  if (locked || !fill || !frame.isValid())
    return;
  if (nearCorner(e.position)) {
    drag = Drag::Resize;
  } else if (follow) {
    return; // position comes from the mouse in follow mode
  } else {
    if (!boxArea().contains(e.position)) {
      const auto fa = frameArea();
      auto b = crop;
      b.centreX = (e.position.x - fa.getX()) / fa.getWidth();
      b.centreY = (e.position.y - fa.getY()) / fa.getHeight();
      setCropAndNotify(b);
    }
    drag = Drag::Move;
  }
  dragStart = crop;
  dragOrigin = e.position;
}

void LivePreview::mouseDrag(const juce::MouseEvent &e) {
  if (drawMode && frame.isValid() && !locked) {
    drawnRect = juce::Rectangle<float>(dragOrigin, e.position).getIntersection(frameArea());
    repaint();
    return;
  }
  if (drag == Drag::None)
    return;
  const auto fa = frameArea();
  auto b = dragStart;
  if (drag == Drag::Move) {
    b.centreX += (e.position.x - dragOrigin.x) / fa.getWidth();
    b.centreY += (e.position.y - dragOrigin.y) / fa.getHeight();
  } else {
    const auto full = dawcast::cropRectFor(frame.getWidth(), frame.getHeight(), outW, outH,
                                           {0.5, 0.5, 1.0});
    const float sx = fa.getWidth() / (float)frame.getWidth();
    const float maxW = (float)full.w * sx, maxH = (float)full.h * sx;
    const auto c = boxArea().getCentre();
    b.zoom = juce::jmax(std::abs(e.position.x - c.x) * 2.0f / maxW,
                        std::abs(e.position.y - c.y) * 2.0f / maxH);
    b.centreX = crop.centreX;
    b.centreY = crop.centreY;
  }
  setCropAndNotify(b);
}

void LivePreview::mouseUp(const juce::MouseEvent &) {
  drag = Drag::None;
  if (!drawMode)
    return;
  const auto fa = frameArea();
  if (drawnRect.getWidth() > 8.0f && drawnRect.getHeight() > 8.0f && !fa.isEmpty()) {
    const juce::Rectangle<double> r((drawnRect.getX() - fa.getX()) / fa.getWidth(),
                                    (drawnRect.getY() - fa.getY()) / fa.getHeight(),
                                    drawnRect.getWidth() / fa.getWidth(),
                                    drawnRect.getHeight() / fa.getHeight());
    setDrawMode(false);
    if (onBoxDrawn)
      onBoxDrawn(r);
  } else {
    drawnRect = {};
    repaint();
  }
}

void LivePreview::mouseDoubleClick(const juce::MouseEvent &) {
  if (!locked && fill)
    setCropAndNotify({0.5, 0.5, 1.0});
}

void LivePreview::mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w) {
  if (locked || !fill || !frame.isValid())
    return;
  auto b = crop;
  b.zoom *= 1.0 - (double)w.deltaY * 0.6;
  setCropAndNotify(b);
}

// ─── LevelMeter (vertical, on the band) ──────────────────────────

void LevelMeter::pushLevels(float left, float right) {
  const float raw[2] = {left, right};
  bool changed = false;
  for (size_t i = 0; i < 2; ++i) {
    const float db = raw[i] > 0.001f ? 20.0f * std::log10(raw[i]) : -60.0f;
    const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    const float next = juce::jmax(norm, level[i] - 0.03f);
    hold[i] = raw[i] >= 0.999f ? 1.0f : juce::jmax(0.0f, hold[i] - 0.02f);
    if (std::abs(next - level[i]) > 0.001f)
      changed = true;
    level[i] = next;
  }
  if (changed)
    repaint();
}

void LevelMeter::paint(juce::Graphics &g) {
  const auto b = getLocalBounds().toFloat();
  const float barW = juce::jmin(10.0f, (b.getWidth() - 6.0f) * 0.5f);
  const float totalW = barW * 2.0f + 6.0f;
  const float x0 = b.getCentreX() - totalW * 0.5f;
  for (size_t i = 0; i < 2; ++i) {
    const juce::Rectangle<float> bar(x0 + (float)i * (barW + 6.0f), b.getY(), barW,
                                     b.getHeight());
    g.setColour(colours::bandDeep);
    g.fillRect(bar);
    const float h = bar.getHeight() * level[i];
    // Clipping: the whole bar goes red (and stays red ~1.5 s so you see it).
    const bool clipping = hold[i] > 0.0f;
    const auto red = juce::Colour(0xffff3b30);
    g.setColour(clipping ? red.withAlpha(0.6f + 0.4f * hold[i]) : juce::Colours::white.withAlpha(0.9f));
    g.fillRect(bar.withTop(bar.getBottom() - h));
    if (clipping) {
      g.setColour(red);
      g.fillRect(bar.withHeight(6.0f));
    }
  }
  // dB ticks
  g.setColour(juce::Colours::white.withAlpha(0.45f));
  for (float db : {-6.0f, -12.0f, -24.0f, -48.0f}) {
    const float y = b.getY() + b.getHeight() * (1.0f - (db + 60.0f) / 60.0f);
    g.fillRect(x0 - 5.0f, y, 3.0f, 1.0f);
    g.fillRect(x0 + totalW + 2.0f, y, 3.0f, 1.0f);
  }
}

// ─── TextLink ─────────────────────────────────────────────────────

TextLink::TextLink(const juce::String &text, bool dark) : juce::Button(text), onDark(dark) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TextLink::paintButton(juce::Graphics &g, bool highlighted, bool) {
  const auto font = fonts::label(fontSize);
  g.setFont(font);
  g.setColour((onDark ? (highlighted ? juce::Colours::white : colours::haint)
                      : (highlighted ? colours::ink : colours::accent))
                  .withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f));
  const auto r = getLocalBounds();
  g.drawText(getButtonText(), r, juce::Justification::centredLeft, true);
  if (highlighted) {
    const float w = juce::GlyphArrangement::getStringWidth(font, getButtonText());
    g.fillRect(0.0f, (float)r.getCentreY() + fontSize * 0.6f, w, 1.0f);
  }
}

} // namespace dawcast::ui
