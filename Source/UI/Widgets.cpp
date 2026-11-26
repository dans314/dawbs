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

void FramePreview::setSource(const juce::Image &f, const dawcast::CropBox &b) {
  source = f;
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

  if (source.isValid()) {
    if (fill) {
      const auto r = dawcast::cropRectFor(source.getWidth(), source.getHeight(),
                                          outW, outH, crop);
      g.drawImage(source, juce::roundToInt(frame.getX()),
                  juce::roundToInt(frame.getY()),
                  juce::roundToInt(frame.getWidth()),
                  juce::roundToInt(frame.getHeight()), juce::roundToInt(r.x),
                  juce::roundToInt(r.y), juce::roundToInt(r.w),
                  juce::roundToInt(r.h));
    } else {
      g.drawImage(source, fitAspect(frame, (float)source.getWidth(),
                                    (float)source.getHeight()));
    }
  } else {
    constexpr float dawW = 16.0f, dawH = 10.0f;
    const auto content = fill ? coverAspect(frame, dawW, dawH)
                              : fitAspect(frame, dawW, dawH);
    drawDawMock(g, content);
  }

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
void LivePreview::setLocked(bool l) {
  if (l != locked) {
    locked = l;
    drag = Drag::None;
    repaint();
  }
}

juce::Rectangle<float> LivePreview::frameArea() const {
  const auto box = getLocalBounds().toFloat().reduced(8.0f);
  if (!frame.isValid())
    return box;
  return fitAspect(box, (float)frame.getWidth(), (float)frame.getHeight());
}

juce::Rectangle<float> LivePreview::boxArea() const {
  const auto fa = frameArea();
  if (!frame.isValid())
    return {};
  const auto r = dawcast::cropRectFor(frame.getWidth(), frame.getHeight(), outW,
                                      outH, crop);
  const float sx = fa.getWidth() / (float)frame.getWidth();
  const float sy = fa.getHeight() / (float)frame.getHeight();
  return {fa.getX() + (float)r.x * sx, fa.getY() + (float)r.y * sy,
          (float)r.w * sx, (float)r.h * sy};
}

bool LivePreview::nearCorner(juce::Point<float> p) const {
  const auto b = boxArea();
  for (auto c : {b.getTopLeft(), b.getTopRight(), b.getBottomLeft(),
                 b.getBottomRight()})
    if (c.getDistanceFrom(p) < 12.0f)
      return true;
  return false;
}

void LivePreview::setCropAndNotify(dawcast::CropBox b) {
  if (!frame.isValid())
    return;
  b.zoom = juce::jlimit(0.1, 1.0, b.zoom);
  // Normalise so the stored centre matches the clamped on-screen box.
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
  g.setColour(colours::card);
  g.fillRoundedRectangle(bounds, kCardRadius);
  g.setColour(colours::border);
  g.drawRoundedRectangle(bounds.reduced(0.5f), kCardRadius, 1.0f);

  if (!frame.isValid()) {
    g.setColour(colours::textSecondary);
    g.setFont(fonts::sans(12.5f));
    g.drawFittedText(message.isNotEmpty() ? message
                                          : juce::String("Waiting for the screen preview..."),
                     bounds.reduced(24.0f).toNearestInt(),
                     juce::Justification::centred, 5);
    return;
  }

  const auto fa = frameArea();
  g.drawImage(frame, fa);

  if (!fill) {
    g.setColour(colours::accent);
    g.drawRect(fa, 1.5f);
    return;
  }

  const auto box = boxArea();
  {
    // Dim everything outside the focus box.
    juce::Graphics::ScopedSaveState ss(g);
    g.excludeClipRegion(box.toNearestInt());
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillRect(fa);
  }
  // Rule-of-thirds guides
  g.setColour(juce::Colours::white.withAlpha(0.18f));
  for (int i = 1; i <= 2; ++i) {
    g.fillRect(box.getX() + box.getWidth() * (float)i / 3.0f, box.getY(), 1.0f,
               box.getHeight());
    g.fillRect(box.getX(), box.getY() + box.getHeight() * (float)i / 3.0f,
               box.getWidth(), 1.0f);
  }
  g.setColour(locked ? colours::live : colours::accent);
  g.drawRect(box, 2.0f);
  if (!locked) {
    for (auto c : {box.getTopLeft(), box.getTopRight(), box.getBottomLeft(),
                   box.getBottomRight()})
      g.fillRect(juce::Rectangle<float>(8.0f, 8.0f).withCentre(c));
  }
}

void LivePreview::mouseMove(const juce::MouseEvent &e) {
  if (locked || !fill || !frame.isValid())
    setMouseCursor(juce::MouseCursor::NormalCursor);
  else if (nearCorner(e.position))
    setMouseCursor(juce::MouseCursor::BottomRightCornerResizeCursor);
  else if (boxArea().contains(e.position))
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
  else
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void LivePreview::mouseDown(const juce::MouseEvent &e) {
  drag = Drag::None;
  if (locked || !fill || !frame.isValid())
    return;
  if (nearCorner(e.position)) {
    drag = Drag::Resize;
  } else {
    if (!boxArea().contains(e.position)) {
      // Click outside: jump the box there, then keep dragging.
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
  if (drag == Drag::None)
    return;
  const auto fa = frameArea();
  auto b = dragStart;
  if (drag == Drag::Move) {
    b.centreX += (e.position.x - dragOrigin.x) / fa.getWidth();
    b.centreY += (e.position.y - dragOrigin.y) / fa.getHeight();
  } else {
    // Resize around the box centre: size follows the pointer's distance.
    const auto full = dawcast::cropRectFor(frame.getWidth(), frame.getHeight(),
                                           outW, outH, {0.5, 0.5, 1.0});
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

void LivePreview::mouseUp(const juce::MouseEvent &) { drag = Drag::None; }

void LivePreview::mouseDoubleClick(const juce::MouseEvent &) {
  if (!locked && fill)
    setCropAndNotify({0.5, 0.5, 1.0});
}

void LivePreview::mouseWheelMove(const juce::MouseEvent &,
                                 const juce::MouseWheelDetails &w) {
  if (locked || !fill || !frame.isValid())
    return;
  auto b = crop;
  b.zoom *= 1.0 - (double)w.deltaY * 0.6;
  setCropAndNotify(b);
}

// ─── LevelMeter ───────────────────────────────────────────────────

void LevelMeter::pushLevels(float left, float right) {
  const float raw[2] = {left, right};
  bool changed = false;
  for (size_t i = 0; i < 2; ++i) {
    const float db = raw[i] > 0.001f ? 20.0f * std::log10(raw[i]) : -60.0f;
    const float norm = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    const float next = juce::jmax(norm, level[i] - 0.035f);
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
  const float barH = juce::jmin(5.0f, (b.getHeight() - 3.0f) * 0.5f);
  for (size_t i = 0; i < 2; ++i) {
    const juce::Rectangle<float> bar(b.getX(), b.getY() + (float)i * (barH + 3.0f),
                                     b.getWidth(), barH);
    g.setColour(colours::cardRaised);
    g.fillRoundedRectangle(bar, barH * 0.5f);
    if (level[i] > 0.0f) {
      g.setGradientFill(juce::ColourGradient(colours::g0, bar.getTopLeft(),
                                             colours::g3, bar.getTopRight(),
                                             false));
      g.fillRoundedRectangle(bar.withWidth(juce::jmax(barH, bar.getWidth() * level[i])),
                             barH * 0.5f);
    }
    if (hold[i] > 0.0f) {
      g.setColour(juce::Colour(0xfff2c94c).withAlpha(hold[i]));
      g.fillRoundedRectangle(bar.withLeft(bar.getRight() - barH * 1.6f), barH * 0.5f);
    }
  }
}

// ─── ToggleChip ───────────────────────────────────────────────────

ToggleChip::ToggleChip(const juce::String &text) : juce::Button(text) {
  setClickingTogglesState(true);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void ToggleChip::paintButton(juce::Graphics &g, bool highlighted, bool) {
  const bool on = getToggleState();
  const auto b = getLocalBounds().toFloat().reduced(0.75f);
  const float radius = b.getHeight() * 0.5f;
  if (!isEnabled())
    g.beginTransparencyLayer(0.45f);

  g.setColour(on ? colours::accent : colours::cardRaised);
  g.fillRoundedRectangle(b, radius);
  if (!on) {
    g.setColour(highlighted ? colours::textMuted : colours::border);
    g.drawRoundedRectangle(b, radius, 1.0f);
  }

  auto content = b.reduced(radius * 0.7f, 0.0f);
  const auto mark = content.removeFromLeft(14.0f).withSizeKeepingCentre(14.0f, 14.0f);
  content.removeFromLeft(7.0f);
  if (on) {
    juce::Path tick;
    tick.startNewSubPath(mark.getX() + 2.5f, mark.getCentreY());
    tick.lineTo(mark.getX() + 5.8f, mark.getBottom() - 3.0f);
    tick.lineTo(mark.getRight() - 2.0f, mark.getY() + 3.0f);
    g.setColour(colours::accentInk);
    g.strokePath(tick, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved,
                                            juce::PathStrokeType::rounded));
  } else {
    g.setColour(colours::textMuted);
    g.drawEllipse(mark.reduced(1.5f), 1.3f);
  }
  g.setColour(on ? colours::accentInk : colours::textSecondary);
  g.setFont(fonts::sans(12.5f, on));
  g.drawText(getButtonText(), content.toNearestInt(),
             juce::Justification::centredLeft, true);

  if (!isEnabled())
    g.endTransparencyLayer();
}

// ─── TextLink ─────────────────────────────────────────────────────

TextLink::TextLink(const juce::String &text) : juce::Button(text) {
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void TextLink::paintButton(juce::Graphics &g, bool highlighted, bool) {
  const auto font = fonts::sans(12.0f, true);
  g.setFont(font);
  g.setColour(highlighted ? colours::g3 : colours::accent);
  const auto r = getLocalBounds();
  g.drawText(getButtonText(), r, juce::Justification::centredLeft, true);
  if (highlighted) {
    const float w = juce::GlyphArrangement::getStringWidth(font, getButtonText());
    g.fillRect(0.0f, (float)r.getCentreY() + 8.0f, w, 1.0f);
  }
}

} // namespace dawcast::ui
