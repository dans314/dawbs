#include "TextStylePanel.h"

namespace dawcast::ui {

// ─── ToggleTag ────────────────────────────────────────────────────

ToggleTag::ToggleTag(const juce::String &text, bool italic)
    : juce::Button(text), italicText(italic) {
  setClickingTogglesState(true);
  setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void ToggleTag::paintButton(juce::Graphics &g, bool highlighted, bool) {
  const bool on = getToggleState();
  const auto b = getLocalBounds().toFloat().reduced(0.5f);
  g.setColour(on ? colours::accent : colours::paperBright);
  g.fillRoundedRectangle(b, kRadius);
  if (!on) {
    g.setColour(highlighted ? colours::accent.withAlpha(0.5f) : colours::wash.darker(0.08f));
    g.drawRoundedRectangle(b, kRadius, 1.2f);
  }
  g.setColour(on ? juce::Colours::white : colours::accent.withAlpha(0.75f));
  g.setFont(fonts::label(16.0f, italicText));
  g.drawFittedText(getButtonText(), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1,
                   0.55f); // shrink to fit, never "..."
}

// ─── SwatchRow ────────────────────────────────────────────────────

const std::array<juce::uint32, 8> &SwatchRow::palette() {
  static const std::array<juce::uint32, 8> p{0xffffffff, 0xff000000, 0xffa7d8d4,
                                             0xff3b8893, 0xffffd447, 0xffff6b5a,
                                             0xffff8fc2, 0xffb7f171};
  return p;
}

SwatchRow::SwatchRow() { setMouseCursor(juce::MouseCursor::PointingHandCursor); }

void SwatchRow::setColour(juce::uint32 argb) {
  current = argb;
  repaint();
}

juce::Rectangle<float> SwatchRow::swatch(int i) const {
  const float d = (float)juce::jmin(getHeight() - 4, 20);
  const float gap = 7.0f;
  return {2.0f + (float)i * (d + gap), ((float)getHeight() - d) * 0.5f, d, d};
}

void SwatchRow::paint(juce::Graphics &g) {
  for (int i = 0; i < (int)palette().size(); ++i) {
    const auto r = swatch(i);
    g.setColour(juce::Colour(palette()[(size_t)i]));
    g.fillEllipse(r);
    g.setColour(colours::line);
    g.drawEllipse(r, 1.0f);
    if (palette()[(size_t)i] == current) {
      g.setColour(colours::accent);
      g.drawEllipse(r.expanded(3.0f), 2.0f);
    }
  }
}

void SwatchRow::mouseDown(const juce::MouseEvent &e) {
  for (int i = 0; i < (int)palette().size(); ++i)
    if (swatch(i).expanded(3.0f).contains(e.position)) {
      current = palette()[(size_t)i];
      repaint();
      if (onChange)
        onChange(current);
      return;
    }
}

// ─── TextStylePanel ───────────────────────────────────────────────

TextStylePanel::TextStylePanel(const dawcast::TextStyle &st, const juce::String &text,
                               int w, int h)
    : style(st), sample(text.trim().isEmpty() ? juce::String("Your caption here") : text),
      outW(w), outH(h) {
  fontSelector.setFont(style.font);
  fontSelector.onChange = [this](const juce::String &f) {
    style.font = f;
    changed();
  };
  addAndMakeVisible(fontSelector);

  setupSlider(sizeSlider, 0.02, 0.14, style.size, [this](float v) { style.size = v; });
  setupSlider(trackingSlider, -0.05, 0.4, style.tracking, [this](float v) { style.tracking = v; });
  setupSlider(lineSlider, 0.8, 1.8, style.lineSpacing, [this](float v) { style.lineSpacing = v; });
  setupSlider(boxOpacitySlider, 0.0, 1.0, style.boxOpacity, [this](float v) { style.boxOpacity = v; });
  setupSlider(boxRoundSlider, 0.0, 1.0, style.boxRound, [this](float v) { style.boxRound = v; });
  setupSlider(outlineSlider, 0.0, 0.2, style.outline, [this](float v) { style.outline = v; });
  setupSlider(shadowSlider, 0.0, 1.0, style.shadow, [this](float v) { style.shadow = v; });
  setupSlider(posSlider, 0.0, 1.0, style.posY, [this](float v) { style.posY = v; });

  auto setupToggle = [this](ToggleTag &t, bool state, std::function<void(bool)> apply) {
    t.setToggleState(state, juce::dontSendNotification);
    t.onClick = [this, &t, apply] {
      apply(t.getToggleState());
      changed();
    };
    addAndMakeVisible(t);
  };
  setupToggle(boldTag, style.bold, [this](bool v) { style.bold = v; });
  setupToggle(italicTag, style.italic, [this](bool v) { style.italic = v; });
  setupToggle(capsTag, style.caps, [this](bool v) { style.caps = v; });
  setupToggle(boxTag, style.box, [this](bool v) { style.box = v; });

  alignControl.setSelectedIndex(style.align);
  alignControl.onChange = [this](int i) {
    style.align = i;
    changed();
  };
  addAndMakeVisible(alignControl);

  const bool tall = outH > outW * 3 / 2;
  posPresets.setSelectedIndex(std::abs(style.posY - dawcast::TextStyle::presetY(0, tall)) < 0.02f ? 0
                              : std::abs(style.posY - 0.5f) < 0.02f                               ? 1
                                                                                                  : 2);
  posPresets.onChange = [this, tall](int i) {
    style.posY = dawcast::TextStyle::presetY(i, tall);
    posSlider.setValue(style.posY, juce::dontSendNotification);
    changed();
  };
  addAndMakeVisible(posPresets);

  auto setupSwatches = [this](SwatchRow &row, juce::uint32 c,
                              std::function<void(juce::uint32)> apply) {
    row.setColour(c);
    row.onChange = [this, apply](juce::uint32 v) {
      apply(v);
      changed();
    };
    addAndMakeVisible(row);
  };
  setupSwatches(textSwatches, style.colour, [this](juce::uint32 v) { style.colour = v; });
  setupSwatches(boxSwatches, style.boxColour, [this](juce::uint32 v) { style.boxColour = v; });
  setupSwatches(outlineSwatches, style.outlineColour,
                [this](juce::uint32 v) { style.outlineColour = v; });

  setSize(380, 714);
}

void TextStylePanel::setupSlider(juce::Slider &s, double min, double max, double value,
                                 std::function<void(float)> apply) {
  s.setSliderStyle(juce::Slider::LinearHorizontal);
  s.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
  s.setRange(min, max, 0.0);
  s.setValue(value, juce::dontSendNotification);
  s.setDoubleClickReturnValue(true, value);
  s.onValueChange = [this, &s, apply] {
    apply((float)s.getValue());
    changed();
  };
  addAndMakeVisible(s);
}

void TextStylePanel::changed() {
  repaint(previewArea);
  if (onChange)
    onChange(style);
}

void TextStylePanel::paint(juce::Graphics &g) {
  g.fillAll(colours::paper);

  g.setColour(colours::accent);
  g.setFont(fonts::label(22.0f));
  g.drawText("TEXT STYLE", 16, 10, 200, 26, juce::Justification::centredLeft);

  // Mini preview on a dark strip, using the recorder's renderer.
  g.setColour(juce::Colour(0xff1a2226));
  g.fillRoundedRectangle(previewArea.toFloat(), kRadius);
  {
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(previewArea);
    const auto area = previewArea.toFloat();
    // Treat the strip as a horizontal slice through the middle of the frame.
    const float canvasH = area.getWidth() * (float)outH / (float)outW;
    auto st = style;
    st.posY = 0.5f;
    dawcast::drawCaption(g, area.withHeight(canvasH).withCentre(area.getCentre()), outW, outH,
                         sample, st);
  }

  for (const auto &l : labels) {
    g.setColour(colours::accent);
    g.setFont(fonts::label(15.0f));
    g.drawText(l.first, l.second, juce::Justification::centredLeft);
  }
  g.setColour(colours::line);
  g.fillRect(16, previewArea.getBottom() + 8, getWidth() - 32, 1);
}

void TextStylePanel::resized() {
  labels.clear();
  auto area = getLocalBounds().reduced(16, 0);
  area.removeFromTop(44);
  previewArea = area.removeFromTop(78);
  area.removeFromTop(16);

  constexpr int labelW = 84, rowH = 30, gap = 8;
  auto row = [&](const juce::String &label) {
    auto r = area.removeFromTop(rowH);
    labels.add({label, r.removeFromLeft(labelW)});
    area.removeFromTop(gap);
    return r;
  };

  fontSelector.setBounds(row("FONT"));
  sizeSlider.setBounds(row("SIZE"));
  {
    auto r = row("STYLE");
    boldTag.setBounds(r.removeFromLeft(44));
    r.removeFromLeft(6);
    italicTag.setBounds(r.removeFromLeft(44));
    r.removeFromLeft(6);
    capsTag.setBounds(r.removeFromLeft(70));
  }
  alignControl.setBounds(row("ALIGN"));
  textSwatches.setBounds(row("COLOUR"));
  trackingSlider.setBounds(row("SPACING"));
  lineSlider.setBounds(row("LINES"));
  {
    auto r = row("BOX");
    boxTag.setBounds(r.removeFromLeft(56));
    r.removeFromLeft(8);
    boxOpacitySlider.setBounds(r);
  }
  boxSwatches.setBounds(row(""));
  boxRoundSlider.setBounds(row("ROUNDING"));
  outlineSlider.setBounds(row("OUTLINE"));
  outlineSwatches.setBounds(row(""));
  shadowSlider.setBounds(row("SHADOW"));
  posPresets.setBounds(row("POSITION"));
  posSlider.setBounds(row(""));
}

} // namespace dawcast::ui
