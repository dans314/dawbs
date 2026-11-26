#pragma once
// Caption.h — caption text style + the one renderer used everywhere.
//
// The recorder renders the caption into the video with drawCaption(), and the
// plugin's previews call the very same function at a smaller scale, so what
// you see in the plugin is what gets burned into the clip.

#include <juce_graphics/juce_graphics.h>

namespace dawcast {

struct TextStyle {
  juce::String font{"Helvetica Neue"};
  float size = 0.055f;        ///< font height as a fraction of the short side
  bool bold = true, italic = false, caps = false;
  int align = 1;              ///< 0 left, 1 centre, 2 right
  float posY = 0.16f;         ///< vertical centre of the caption (0 top .. 1 bottom)
  juce::uint32 colour = 0xffffffff;
  float tracking = 0.0f;      ///< extra letter spacing (-0.05 .. 0.4)
  float lineSpacing = 1.1f;   ///< line height multiple (0.8 .. 1.8)
  bool box = true;
  juce::uint32 boxColour = 0xff000000;
  float boxOpacity = 0.55f;   ///< 0..1
  float boxRound = 0.35f;     ///< corner radius as a fraction of font height
  float outline = 0.0f;       ///< stroke width as a fraction of font height (0 .. 0.2)
  juce::uint32 outlineColour = 0xff000000;
  float shadow = 0.0f;        ///< drop shadow strength 0..1

  /** Vertical position presets that stay clear of TikTok / Reels UI. */
  static float presetY(int preset, bool tall) {
    if (preset == 0) return tall ? 0.16f : 0.10f; // top
    if (preset == 2) return tall ? 0.68f : 0.88f; // bottom
    return 0.5f;                                  // centre
  }

  juce::var toVar() const {
    auto *o = new juce::DynamicObject(); // NOSONAR - owned by juce::var
    o->setProperty("font", font);
    o->setProperty("size", size);
    o->setProperty("bold", bold);
    o->setProperty("italic", italic);
    o->setProperty("caps", caps);
    o->setProperty("align", align);
    o->setProperty("posY", posY);
    o->setProperty("colour", juce::String::toHexString((juce::int64)colour));
    o->setProperty("tracking", tracking);
    o->setProperty("lineSpacing", lineSpacing);
    o->setProperty("box", box);
    o->setProperty("boxColour", juce::String::toHexString((juce::int64)boxColour));
    o->setProperty("boxOpacity", boxOpacity);
    o->setProperty("boxRound", boxRound);
    o->setProperty("outline", outline);
    o->setProperty("outlineColour", juce::String::toHexString((juce::int64)outlineColour));
    o->setProperty("shadow", shadow);
    return juce::var(o);
  }

  static TextStyle fromVar(const juce::var &v) {
    TextStyle s;
    if (!v.isObject())
      return s;
    auto num = [&](const char *k, float def) {
      return v.hasProperty(k) ? (float)(double)v[k] : def;
    };
    auto flag = [&](const char *k, bool def) {
      return v.hasProperty(k) ? (bool)v[k] : def;
    };
    auto col = [&](const char *k, juce::uint32 def) {
      return v.hasProperty(k)
                 ? (juce::uint32)v[k].toString().getHexValue64()
                 : def;
    };
    if (v.hasProperty("font"))
      s.font = v["font"].toString();
    s.size = juce::jlimit(0.02f, 0.14f, num("size", s.size));
    s.bold = flag("bold", s.bold);
    s.italic = flag("italic", s.italic);
    s.caps = flag("caps", s.caps);
    s.align = juce::jlimit(0, 2, (int)num("align", (float)s.align));
    s.posY = juce::jlimit(0.0f, 1.0f, num("posY", s.posY));
    s.colour = col("colour", s.colour);
    s.tracking = juce::jlimit(-0.05f, 0.4f, num("tracking", s.tracking));
    s.lineSpacing = juce::jlimit(0.8f, 1.8f, num("lineSpacing", s.lineSpacing));
    s.box = flag("box", s.box);
    s.boxColour = col("boxColour", s.boxColour);
    s.boxOpacity = juce::jlimit(0.0f, 1.0f, num("boxOpacity", s.boxOpacity));
    s.boxRound = juce::jlimit(0.0f, 1.0f, num("boxRound", s.boxRound));
    s.outline = juce::jlimit(0.0f, 0.2f, num("outline", s.outline));
    s.outlineColour = col("outlineColour", s.outlineColour);
    s.shadow = juce::jlimit(0.0f, 1.0f, num("shadow", s.shadow));
    return s;
  }
};

/**
 * Draws `text` styled by `st` onto an output canvas of outW x outH pixels
 * that is displayed at `area` (so previews can draw it scaled down).
 */
inline void drawCaption(juce::Graphics &g, juce::Rectangle<float> area,
                        int outW, int outH, const juce::String &rawText,
                        const TextStyle &st) {
  const juce::String text = st.caps ? rawText.trim().toUpperCase() : rawText.trim();
  if (text.isEmpty() || outW <= 0 || outH <= 0 || area.isEmpty())
    return;

  const float W = (float)outW, H = (float)outH;
  const float fontPx = juce::jmin(W, H) * st.size;
  const int styleFlags = (st.bold ? juce::Font::bold : 0) |
                         (st.italic ? juce::Font::italic : 0);
  juce::Font font = st.font.isNotEmpty()
                        ? juce::Font(juce::FontOptions(st.font, fontPx, styleFlags))
                        : juce::Font(juce::FontOptions(fontPx, styleFlags));
  font = font.withExtraKerningFactor(st.tracking);

  const float pad = fontPx * 0.45f;
  const float margin = W * 0.07f;
  const float maxTextW = W - 2.0f * margin - 2.0f * pad;
  const auto just = st.align == 0   ? juce::Justification::left
                    : st.align == 2 ? juce::Justification::right
                                    : juce::Justification::horizontallyCentred;

  juce::GlyphArrangement ga;
  ga.addJustifiedText(font, text, 0.0f, 0.0f, maxTextW, just,
                      fontPx * (st.lineSpacing - 1.0f));
  auto textBounds = ga.getBoundingBox(0, -1, true);
  if (textBounds.isEmpty())
    return;

  // Place the text block: x by alignment, y centred on posY, kept on canvas.
  const float boxW = textBounds.getWidth() + 2.0f * pad;
  const float boxH = textBounds.getHeight() + 2.0f * pad;
  float boxX = st.align == 0   ? margin
               : st.align == 2 ? W - margin - boxW
                               : (W - boxW) * 0.5f;
  float boxY = juce::jlimit(0.0f, juce::jmax(0.0f, H - boxH), st.posY * H - boxH * 0.5f);
  const float dx = boxX + pad - textBounds.getX();
  const float dy = boxY + pad - textBounds.getY();
  // Justification inside the arrangement is relative to maxTextW; shift so
  // the text's own bounds start at the box padding.
  ga.moveRangeOfGlyphs(0, -1, dx, dy);

  juce::Graphics::ScopedSaveState ss(g);
  g.addTransform(juce::AffineTransform::scale(area.getWidth() / W, area.getHeight() / H)
                     .translated(area.getX(), area.getY()));

  const juce::Rectangle<float> boxRect(boxX, boxY, boxW, boxH);
  if (st.box && st.boxOpacity > 0.0f) {
    g.setColour(juce::Colour(st.boxColour).withAlpha(st.boxOpacity));
    g.fillRoundedRectangle(boxRect, fontPx * st.boxRound);
  }

  juce::Path glyphs;
  ga.createPath(glyphs);

  if (st.shadow > 0.0f) {
    juce::DropShadow ds(juce::Colours::black.withAlpha(0.75f * st.shadow),
                        juce::jmax(1, juce::roundToInt(fontPx * 0.12f)),
                        {0, juce::roundToInt(fontPx * 0.06f)});
    ds.drawForPath(g, glyphs);
  }
  if (st.outline > 0.0f) {
    g.setColour(juce::Colour(st.outlineColour));
    g.strokePath(glyphs, juce::PathStrokeType(fontPx * st.outline * 2.0f,
                                              juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));
  }
  g.setColour(juce::Colour(st.colour));
  g.fillPath(glyphs);
}

} // namespace dawcast
