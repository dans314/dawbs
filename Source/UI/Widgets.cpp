#include "Widgets.h"

namespace dawcast::ui {

namespace {
void strokeGradient(juce::Graphics &g, const juce::Path &p,
                    juce::Rectangle<float> gradientArea, float thickness) {
  g.setGradientFill(brandGradient(gradientArea));
  g.strokePath(p, juce::PathStrokeType(thickness));
}

juce::Path roundedRectPath(juce::Rectangle<float> r, float radius) {
  juce::Path p;
  p.addRoundedRectangle(r, radius);
  return p;
}

juce::Rectangle<float> fitAspect(juce::Rectangle<float> box, float aw,
                                 float ah) {
  const float scale = std::min(box.getWidth() / aw, box.getHeight() / ah);
  return juce::Rectangle<float>(aw * scale, ah * scale)
      .withCentre(box.getCentre());
}

juce::Rectangle<float> coverAspect(juce::Rectangle<float> box, float aw,
                                   float ah) {
  const float scale = std::max(box.getWidth() / aw, box.getHeight() / ah);
  return juce::Rectangle<float>(aw * scale, ah * scale)
      .withCentre(box.getCentre());
}
} // namespace

// ─── EditsLookAndFeel ─────────────────────────────────────────────

EditsLookAndFeel::EditsLookAndFeel() {
  setColour(juce::ResizableWindow::backgroundColourId, colours::background);
  setColour(juce::TextEditor::backgroundColourId, colours::card);
  setColour(juce::TextEditor::textColourId, colours::textPrimary);
  setColour(juce::TextEditor::highlightColourId,
            colours::g1.withAlpha(0.5f));
  setColour(juce::TextEditor::highlightedTextColourId, colours::textPrimary);
  setColour(juce::TextEditor::outlineColourId, colours::border);
  setColour(juce::TextEditor::focusedOutlineColourId, colours::accent);
  setColour(juce::CaretComponent::caretColourId, colours::accent);
  setColour(juce::PopupMenu::backgroundColourId, colours::cardRaised);
  setColour(juce::PopupMenu::textColourId, colours::textPrimary);
  setColour(juce::PopupMenu::highlightedBackgroundColourId,
            juce::Colour(0xff1d2e33));
  setColour(juce::PopupMenu::highlightedTextColourId, colours::textPrimary);
  setColour(juce::ScrollBar::thumbColourId, colours::border);
}

void EditsLookAndFeel::fillTextEditorBackground(juce::Graphics &g, int width,
                                                int height,
                                                juce::TextEditor &) {
  g.setColour(colours::card);
  g.fillRoundedRectangle(juce::Rectangle<float>(0, 0, (float)width, (float)height),
                         12.0f);
}

void EditsLookAndFeel::drawTextEditorOutline(juce::Graphics &g, int width,
                                             int height, juce::TextEditor &te) {
  const auto r = juce::Rectangle<float>(0, 0, (float)width, (float)height)
                     .reduced(0.75f);
  const auto path = roundedRectPath(r, 12.0f);
  if (te.hasKeyboardFocus(true) && !te.isReadOnly()) {
    strokeGradient(g, path, r, 1.5f);
  } else {
    g.setColour(colours::border);
    g.strokePath(path, juce::PathStrokeType(1.0f));
  }
}

// ─── SegmentedControl ─────────────────────────────────────────────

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

juce::Rectangle<float> SegmentedControl::segmentBounds(int index) const {
  const auto inner = getLocalBounds().toFloat().reduced(3.0f);
  const float w = inner.getWidth() / (float)juce::jmax(1, items.size());
  return {inner.getX() + w * (float)index, inner.getY(), w, inner.getHeight()};
}

void SegmentedControl::paint(juce::Graphics &g) {
  const auto b = getLocalBounds().toFloat();
  if (!isEnabled())
    g.beginTransparencyLayer(0.45f);

  g.setColour(colours::cardRaised);
  g.fillRoundedRectangle(b, b.getHeight() * 0.5f);

  for (int i = 0; i < items.size(); ++i) {
    const auto seg = segmentBounds(i);
    const bool isSel = (i == selected);
    if (isSel) {
      g.setColour(colours::accent);
      g.fillRoundedRectangle(seg, seg.getHeight() * 0.5f);
    }
    g.setColour(isSel ? colours::accentInk : colours::textSecondary);
    g.setFont(fonts::sans(12.5f, isSel));
    g.drawFittedText(items[i], seg.toNearestInt().reduced(4, 0),
                     juce::Justification::centred, 1);
  }

  if (!isEnabled())
    g.endTransparencyLayer();
}

void SegmentedControl::mouseDown(const juce::MouseEvent &e) {
  if (!isEnabled())
    return;
  for (int i = 0; i < items.size(); ++i)
    if (segmentBounds(i).contains(e.position)) {
      setSelectedIndex(i, true);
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
  const auto b = getLocalBounds().toFloat().reduced(0.75f);
  if (!isEnabled())
    g.beginTransparencyLayer(0.45f);

  g.setColour(on ? colours::cardRaised : colours::card);
  g.fillRoundedRectangle(b, 12.0f);
  const auto outline = roundedRectPath(b, 12.0f);
  if (on) {
    strokeGradient(g, outline, b, 1.6f);
  } else {
    g.setColour(highlighted ? colours::textMuted : colours::border);
    g.strokePath(outline, juce::PathStrokeType(1.0f));
  }

  // Aspect icon
  const auto iconBox = juce::Rectangle<float>(b.getX(), b.getY() + 9.0f,
                                              b.getWidth(), 22.0f)
                           .withSizeKeepingCentre(26.0f, 22.0f);
  const auto icon = fitAspect(iconBox, (float)aspectW, (float)aspectH);
  g.setColour(on ? colours::textPrimary : colours::textSecondary);
  g.drawRoundedRectangle(icon, 2.5f, 1.4f);

  // Labels
  g.setColour(on ? colours::textPrimary : colours::textSecondary);
  g.setFont(fonts::sans(11.5f, true));
  g.drawText(title, b.withTop(b.getY() + 36.0f).withHeight(14.0f).toNearestInt(),
             juce::Justification::centred);
  g.setColour(on ? colours::textSecondary : colours::textMuted);
  g.setFont(fonts::sans(9.5f));
  g.drawText(subtitle,
             b.withTop(b.getY() + 50.0f).withHeight(12.0f).toNearestInt(),
             juce::Justification::centred);

  if (!isEnabled())
    g.endTransparencyLayer();
}

// ─── RecordButton ─────────────────────────────────────────────────

RecordButton::RecordButton() : juce::Button("Record") {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void RecordButton::setRecording(bool r) {
  if (r == recording)
    return;
  recording = r;
  if (recording)
    startTimerHz(30);
  else {
    stopTimer();
    pulse = 0.0f;
  }
  repaint();
}

void RecordButton::timerCallback() {
  pulse += 0.06f;
  if (pulse > juce::MathConstants<float>::twoPi)
    pulse -= juce::MathConstants<float>::twoPi;
  repaint();
}

void RecordButton::paintButton(juce::Graphics &g, bool highlighted,
                               bool down) {
  const float size = (float)juce::jmin(getWidth(), getHeight());
  const auto b = juce::Rectangle<float>(size, size)
                     .withCentre(getLocalBounds().toFloat().getCentre())
                     .reduced(2.0f);
  if (!isEnabled())
    g.beginTransparencyLayer(0.35f);

  // Ring
  juce::Path ring;
  ring.addEllipse(b.reduced(1.5f));
  if (recording) {
    const float a = 0.55f + 0.45f * (0.5f + 0.5f * std::sin(pulse));
    g.beginTransparencyLayer(a);
    strokeGradient(g, ring, b, 3.0f);
    g.endTransparencyLayer();
  } else {
    strokeGradient(g, ring, b, 3.0f);
  }

  const float shrink = down ? 1.0f : 0.0f;
  if (recording) {
    // Stop square
    const auto sq = juce::Rectangle<float>(size * 0.32f, size * 0.32f)
                        .withCentre(b.getCentre())
                        .reduced(shrink);
    g.setGradientFill(brandGradient(sq));
    g.fillRoundedRectangle(sq, size * 0.06f);
  } else {
    const auto dot = b.reduced(size * 0.11f + shrink);
    g.setGradientFill(brandGradient(dot));
    g.fillEllipse(dot);
    if (highlighted) {
      g.setColour(juce::Colours::white.withAlpha(0.12f));
      g.fillEllipse(dot);
    }
  }

  if (!isEnabled())
    g.endTransparencyLayer();
}

// ─── GradientPillButton ───────────────────────────────────────────

GradientPillButton::GradientPillButton(const juce::String &text, bool chev)
    : juce::Button(text), chevron(chev) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void GradientPillButton::paintButton(juce::Graphics &g, bool highlighted,
                                     bool down) {
  const auto b = getLocalBounds().toFloat().reduced(0.75f);
  const float radius = b.getHeight() * 0.5f;
  if (!isEnabled())
    g.beginTransparencyLayer(0.45f);

  g.setColour(down ? colours::cardRaised : colours::card);
  g.fillRoundedRectangle(b, radius);
  strokeGradient(g, roundedRectPath(b, radius), b, highlighted ? 1.8f : 1.3f);

  auto content = b.reduced(radius * 0.8f, 0.0f);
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
    g.setColour(colours::textSecondary);
    g.strokePath(folder, juce::PathStrokeType(1.2f));
    content.removeFromLeft(7.0f);
  }
  if (chevron) {
    const auto cv = content.removeFromRight(10.0f).withSizeKeepingCentre(8.0f, 5.0f);
    juce::Path p;
    p.startNewSubPath(cv.getX(), cv.getY());
    p.lineTo(cv.getCentreX(), cv.getBottom());
    p.lineTo(cv.getRight(), cv.getY());
    g.setColour(colours::textSecondary);
    g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved,
                                         juce::PathStrokeType::rounded));
    content.removeFromRight(6.0f);
  }
  g.setColour(colours::textPrimary);
  g.setFont(fonts::sans(12.5f, true));
  g.drawText(getButtonText(), content.toNearestInt(),
             juce::Justification::centredLeft, true);

  if (!isEnabled())
    g.endTransparencyLayer();
}

// ─── FramePreview ─────────────────────────────────────────────────

void FramePreview::setFormat(int w, int h) {
  outW = juce::jmax(1, w);
  outH = juce::jmax(1, h);
  repaint();
}
void FramePreview::setFill(bool f) {
  fill = f;
  repaint();
}
void FramePreview::setCaption(const juce::String &t, const juce::String &p,
                              int s) {
  caption = t.trim();
  captionPos = p;
  captionSize = s;
  repaint();
}

void FramePreview::drawDawMock(juce::Graphics &g,
                               juce::Rectangle<float> a) const {
  g.setColour(juce::Colour(0xff1a2226));
  g.fillRect(a);
  // Transport bar
  g.setColour(juce::Colour(0xff263236));
  g.fillRect(a.withHeight(a.getHeight() * 0.09f));
  // Track headers column
  const auto body = a.withTrimmedTop(a.getHeight() * 0.11f);
  g.setColour(juce::Colour(0xff212c30));
  g.fillRect(body.withWidth(a.getWidth() * 0.12f));

  static const juce::uint32 clipColours[] = {0xff5aa9b4, 0xff9fd6d3,
                                             0xff3f8f9b, 0xffc9e9e4,
                                             0xff74bcc2, 0xff2b6f7b};
  static const float starts[6][3] = {{0.14f, 0.42f, 0.70f}, {0.20f, 0.55f, 0.0f},
                                     {0.14f, 0.30f, 0.62f}, {0.36f, 0.80f, 0.0f},
                                     {0.14f, 0.50f, 0.0f},  {0.25f, 0.66f, 0.0f}};
  const float rowH = body.getHeight() / 6.0f;
  for (int r = 0; r < 6; ++r) {
    for (int c = 0; c < 3; ++c) {
      const float s = starts[r][c];
      if (s <= 0.0f)
        continue;
      const float len = (c == 2 || starts[r][c + 1] <= 0.0f) ? 0.18f : 0.22f;
      const juce::Rectangle<float> clip(a.getX() + a.getWidth() * s,
                                        body.getY() + rowH * (float)r + rowH * 0.18f,
                                        a.getWidth() * len, rowH * 0.64f);
      g.setColour(juce::Colour(clipColours[r]).withAlpha(0.8f));
      g.fillRoundedRectangle(clip.getIntersection(a), 1.5f);
    }
  }
  // Playhead
  g.setColour(juce::Colours::white.withAlpha(0.85f));
  g.fillRect(juce::Rectangle<float>(a.getX() + a.getWidth() * 0.47f, a.getY(),
                                    1.0f, a.getHeight()));
}

void FramePreview::paint(juce::Graphics &g) {
  const auto box = getLocalBounds().toFloat().reduced(1.0f);
  const auto frame = fitAspect(box, (float)outW, (float)outH);
  const float radius = juce::jmin(10.0f, frame.getWidth() * 0.08f);

  g.saveState();
  juce::Path clipPath = roundedRectPath(frame, radius);
  g.reduceClipRegion(clipPath);
  g.setColour(juce::Colour(0xff030607));
  g.fillRect(frame);

  constexpr float dawW = 16.0f, dawH = 10.0f;
  const auto content = fill ? coverAspect(frame, dawW, dawH)
                            : fitAspect(frame, dawW, dawH);
  drawDawMock(g, content);

  const bool portrait = outH > outW;
  const bool fullScreenVertical = outH > outW * 3 / 2; // 9:16 Reels / TikTok
  if (fullScreenVertical) {
    // Platform UI zones (action buttons + caption area) to show safe space.
    const float u = frame.getWidth();
    g.setColour(juce::Colours::white.withAlpha(0.28f));
    for (int i = 0; i < 4; ++i)
      g.fillEllipse(frame.getRight() - u * 0.13f,
                    frame.getY() + frame.getHeight() * (0.56f + 0.075f * (float)i),
                    u * 0.07f, u * 0.07f);
    g.fillRoundedRectangle(frame.getX() + u * 0.07f,
                           frame.getY() + frame.getHeight() * 0.86f, u * 0.38f,
                           frame.getHeight() * 0.018f, 1.0f);
    g.fillRoundedRectangle(frame.getX() + u * 0.07f,
                           frame.getY() + frame.getHeight() * 0.9f, u * 0.55f,
                           frame.getHeight() * 0.014f, 1.0f);
  }

  // Caption, positioned with the same rules the recorder uses.
  if (caption.isNotEmpty()) {
    const float scale = frame.getWidth() / (float)outW;
    float level = 0.055f;
    if (captionSize == 1)
      level = 0.04f;
    else if (captionSize == 3)
      level = 0.075f;
    const float fontPx =
        (float)juce::jmin(outW, outH) * level * scale;
    const float pad = fontPx * 0.45f;
    const auto font = fonts::sans(juce::jmax(3.0f, fontPx), true);
    const juce::String firstLine =
        caption.upToFirstOccurrenceOf("\n", false, false);
    const float maxW = frame.getWidth() * 0.84f;
    const float textW = juce::jmin(
        maxW - 2.0f * pad,
        juce::GlyphArrangement::getStringWidth(font, firstLine));
    const int lines =
        juce::jmax(1, juce::StringArray::fromLines(caption).size());
    const float boxW = textW + 2.0f * pad;
    const float boxH = fontPx * 1.25f * (float)lines + 2.0f * pad;
    const float h = frame.getHeight();
    float y = frame.getY() + h * (portrait ? 0.12f : 0.06f);
    if (captionPos == "center")
      y = frame.getY() + (h - boxH) * 0.5f;
    else if (captionPos == "bottom")
      y = frame.getY() + h * (portrait ? 0.72f : 0.92f) - boxH;
    const juce::Rectangle<float> capBox(frame.getCentreX() - boxW * 0.5f, y,
                                        boxW, boxH);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillRoundedRectangle(capBox, fontPx * 0.35f);
    g.setColour(juce::Colours::white);
    g.setFont(font);
    g.drawFittedText(caption, capBox.reduced(pad * 0.6f).toNearestInt(),
                     juce::Justification::centred, lines, 1.0f);
  }
  g.restoreState();

  g.setColour(colours::border.brighter(0.2f));
  g.drawRoundedRectangle(frame, radius, 1.0f);
}

// ─── StatusChip ───────────────────────────────────────────────────

StatusChip::StatusChip() = default;

void StatusChip::setState(State s) {
  if (s == state)
    return;
  state = s;
  if (state == State::Recording)
    startTimerHz(20);
  else
    stopTimer();
  repaint();
}

void StatusChip::timerCallback() {
  pulse += 0.12f;
  repaint();
}

void StatusChip::paint(juce::Graphics &g) {
  const auto b = getLocalBounds().toFloat();
  g.setColour(colours::cardRaised);
  g.fillRoundedRectangle(b, b.getHeight() * 0.5f);

  juce::Colour dot = colours::textMuted;
  juce::String label = "Starting";
  switch (state) {
  case State::Ready:
    dot = colours::accent;
    label = "Ready";
    break;
  case State::Recording:
    dot = colours::live.withAlpha(0.45f + 0.55f * (0.5f + 0.5f * std::sin(pulse)));
    label = "REC";
    break;
  case State::Offline:
    dot = juce::Colour(0xfff59e0b);
    label = "Offline";
    break;
  case State::Starting:
    break;
  }
  const float d = 7.0f;
  g.setColour(dot);
  g.fillEllipse(b.getX() + 10.0f, b.getCentreY() - d * 0.5f, d, d);
  g.setColour(colours::textPrimary);
  g.setFont(fonts::sans(11.5f, true));
  g.drawText(label, b.withTrimmedLeft(10.0f + d + 6.0f).toNearestInt(),
             juce::Justification::centredLeft);
}

} // namespace dawcast::ui
