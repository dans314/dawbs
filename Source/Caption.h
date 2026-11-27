#pragma once
// Caption.h — caption text style + the one renderer used everywhere.
//
// The recorder renders the caption into the video with drawCaption(), and the
// plugin's previews call the very same function at a smaller scale, so what
// you see in the plugin is what gets burned into the clip.

#include "SafeZones.h"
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
  bool box = false;          ///< black box behind the text (off by default: shadowed text)
  juce::uint32 boxColour = 0xff000000;
  float boxOpacity = 0.55f;   ///< 0..1
  float boxRound = 0.35f;     ///< corner radius as a fraction of font height
  float outline = 0.0f;       ///< stroke width as a fraction of font height (0 .. 0.2)
  juce::uint32 outlineColour = 0xff000000;
  float shadow = 0.6f;        ///< drop shadow strength 0..1 (keeps box-less text readable)

  /** Vertical position presets. On 9:16 the position is measured inside
   *  the app's safe area (0 = its top edge, 1 = its bottom edge). */
  static float presetY(int preset, bool tall) {
    if (preset == 0) return tall ? 0.0f : 0.10f; // top
    if (preset == 2) return tall ? 1.0f : 0.88f; // bottom
    return 0.5f;                                 // centre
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
 * With an active safe zone the text wraps inside it, is placed inside it
 * (posY runs from its top edge to its bottom edge) and shrinks if needed,
 * so nothing ends up under the app's buttons or captions.
 */
inline void drawCaption(juce::Graphics &g, juce::Rectangle<float> area,
                        int outW, int outH, const juce::String &rawText,
                        const TextStyle &st, const SafeZone &zone = {},
                        juce::Rectangle<float> *outBox = nullptr, int visibleWords = -1) {
  const juce::String text = st.caps ? rawText.trim().toUpperCase() : rawText.trim();
  if (text.isEmpty() || outW <= 0 || outH <= 0 || area.isEmpty())
    return;

  const float W = (float)outW, H = (float)outH;
  const bool safe = zone.active();
  // Two passes: first with the side margins; if the text then reaches down
  // into the app's button rail (right edge, lower part), lay out again
  // clear of it. Centred text stays centred on the frame (same margin both sides).
  for (int railPass = 0; railPass < 2; ++railPass) {
  float leftM = safe ? W * (float)zone.left : W * 0.07f;
  float rightM = safe ? W * (float)(railPass ? std::max(zone.right, zone.rail) : zone.right) : W * 0.07f;
  if (safe && st.align == 1)
    leftM = rightM = juce::jmax(leftM, rightM);
  const float topM = safe ? H * (float)zone.top : 0.0f;
  const float bottomM = safe ? H * (float)zone.bottom : 0.0f;
  const float safeH = H - topM - bottomM;
  const int styleFlags = (st.bold ? juce::Font::bold : 0) |
                         (st.italic ? juce::Font::italic : 0);
  const auto just = st.align == 0   ? juce::Justification::left
                    : st.align == 2 ? juce::Justification::right
                                    : juce::Justification::horizontallyCentred;

  // Lay out; shrink until the block fits the safe area (or the canvas).
  float fontPx = juce::jmin(W, H) * st.size;
  float pad = 0.0f, maxTextW = 0.0f;
  juce::GlyphArrangement ga;
  juce::Rectangle<float> textBounds;
  for (int attempt = 0; attempt < 12; ++attempt) {
    juce::Font font = st.font.isNotEmpty()
                          ? juce::Font(juce::FontOptions(st.font, fontPx, styleFlags))
                          : juce::Font(juce::FontOptions(fontPx, styleFlags));
    font = font.withExtraKerningFactor(st.tracking);
    pad = fontPx * 0.45f;
    maxTextW = juce::jmax(10.0f, W - leftM - rightM - 2.0f * pad);
    ga.clear();
    ga.addJustifiedText(font, text, 0.0f, 0.0f, maxTextW, just,
                        fontPx * (st.lineSpacing - 1.0f));
    textBounds = ga.getBoundingBox(0, -1, true);
    const bool fitsW = textBounds.getWidth() <= maxTextW + 1.0f;
    const bool fitsH = textBounds.getHeight() + 2.0f * pad <= (safe ? safeH : H);
    if (fitsW && fitsH)
      break;
    fontPx *= 0.88f;
  }
  if (textBounds.isEmpty())
    return;

  // Place the text block: x by alignment, y by posY, kept inside the area.
  const float boxW = textBounds.getWidth() + 2.0f * pad;
  const float boxH = textBounds.getHeight() + 2.0f * pad;
  float boxX = st.align == 0   ? leftM
               : st.align == 2 ? W - rightM - boxW
                               : leftM + (W - leftM - rightM - boxW) * 0.5f;
  // posY is the centre of the text on the frame (0.5 = true middle); with a
  // safe zone it is then kept inside it (Top / Bottom = its edges).
  float boxY = safe ? juce::jlimit(topM, juce::jmax(topM, H - bottomM - boxH), st.posY * H - boxH * 0.5f)
                    : juce::jlimit(0.0f, juce::jmax(0.0f, H - boxH), st.posY * H - boxH * 0.5f);
  if (railPass == 0 && safe && zone.rail > zone.right && (boxY + boxH) / H > zone.railTop &&
      boxX + boxW > W * (1.0f - (float)zone.rail))
    continue; // under the buttons: again, clear of the rail
  const float dx = boxX + pad - textBounds.getX();
  const float dy = boxY + pad - textBounds.getY();
  ga.moveRangeOfGlyphs(0, -1, dx, dy);

  juce::Graphics::ScopedSaveState ss(g);
  g.addTransform(juce::AffineTransform::scale(area.getWidth() / W, area.getHeight() / H)
                     .translated(area.getX(), area.getY()));

  const juce::Rectangle<float> boxRect(boxX, boxY, boxW, boxH);
  if (outBox != nullptr) // canvas pixels (for dragging in the preview)
    *outBox = boxRect;
  if (visibleWords == 0)
    return; // word pop: nothing yet
  if (st.box && st.boxOpacity > 0.0f) {
    g.setColour(juce::Colour(st.boxColour).withAlpha(st.boxOpacity));
    g.fillRoundedRectangle(boxRect, fontPx * st.boxRound);
  }

  juce::Path glyphs;
  if (visibleWords < 0) {
    ga.createPath(glyphs);
  } else {
    // Word pop: only the first N words, in their final positions (the whole
    // caption is laid out, so words never jump as more appear).
    int word = -1;
    bool gap = true;
    float lastBaseline = -1.0e9f;
    for (int i = 0; i < ga.getNumGlyphs(); ++i) {
      const auto &gl = ga.getGlyph(i);
      if (gl.isWhitespace()) {
        gap = true;
        continue;
      }
      if (gap || std::abs(gl.getBaselineY() - lastBaseline) > 1.0f)
        ++word;
      gap = false;
      lastBaseline = gl.getBaselineY();
      if (word < visibleWords)
        gl.createPath(glyphs);
    }
    if (glyphs.isEmpty())
      return;
  }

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
  return;
  } // railPass
}

/** Words in a caption, counted the way drawCaption's word pop counts them. */
inline int captionWordCount(const juce::String &text) {
  juce::StringArray w;
  w.addTokens(text.trim(), " \t\n\r", "");
  w.removeEmptyStrings();
  return w.size();
}

// ─── Watermark, title card ──────────────────────────────

/** @handle text and/or a logo in a corner (0 TL, 1 TR, 2 BL, 3 BR). */
inline void drawWatermark(juce::Graphics &g, juce::Rectangle<float> area, int outW, int outH,
                          const juce::String &text, const juce::Image &logo, int corner,
                          float opacity, const SafeZone &zone = {}, float posX = -1.0f,
                          float posY = -1.0f, juce::Rectangle<float> *outBox = nullptr) {
  if ((text.trim().isEmpty() && !logo.isValid()) || outW <= 0 || outH <= 0)
    return;
  juce::Graphics::ScopedSaveState ss(g);
  g.addTransform(juce::AffineTransform::scale(area.getWidth() / outW, area.getHeight() / outH)
                     .translated(area.getX(), area.getY()));
  const float W = (float)outW, H = (float)outH;
  const bool tall = H > W * 1.5f;
  const float unit = juce::jmin(W, H);
  const float logoH = logo.isValid() ? unit * 0.07f : 0.0f;
  const float logoW = logo.isValid() ? logoH * logo.getWidth() / juce::jmax(1, logo.getHeight()) : 0.0f;
  const juce::Font font(juce::FontOptions(unit * 0.034f, juce::Font::bold));
  const float textW = text.isNotEmpty() ? juce::GlyphArrangement::getStringWidth(font, text) : 0.0f;
  const float gap = (logo.isValid() && text.isNotEmpty()) ? unit * 0.015f : 0.0f;
  const float totalW = logoW + gap + textW;
  const float rowH = juce::jmax(logoH, font.getHeight());
  const bool right = corner == 1 || corner == 3, low = corner == 2 || corner == 3;
  float x = right ? W - unit * 0.05f - totalW : unit * 0.05f;
  float y = low ? H * (tall ? 0.76f : 0.94f) - rowH : H * (tall ? 0.06f : 0.05f);
  if (zone.active()) { // inside the app's safe area (low right: clear of the button rail)
    x = right ? W * (1.0f - (float)(low ? zone.rightFor(1.0, 1.0) : zone.right)) - totalW : W * (float)zone.left;
    y = low ? H * (1.0f - (float)zone.bottom) - rowH : H * (float)zone.top;
  }
  if (posX >= 0.0f && posY >= 0.0f) { // dragged: centred there, kept on the frame
    x = juce::jlimit(0.0f, juce::jmax(0.0f, W - totalW), posX * W - totalW * 0.5f);
    y = juce::jlimit(0.0f, juce::jmax(0.0f, H - rowH), posY * H - rowH * 0.5f);
  }
  if (outBox != nullptr)
    *outBox = {x, y, totalW, rowH};
  g.setOpacity(juce::jlimit(0.1f, 1.0f, opacity));
  if (logo.isValid())
    g.drawImage(logo, {x, y + (rowH - logoH) * 0.5f, logoW, logoH},
                juce::RectanglePlacement::centred);
  if (text.isNotEmpty()) {
    g.setFont(font);
    g.setColour(juce::Colours::black.withAlpha(0.45f * opacity));
    g.drawText(text, juce::Rectangle<float>(x + logoW + gap + 2.0f, y + 2.0f, textW + 4.0f, rowH),
               juce::Justification::centredLeft);
    g.setColour(juce::Colours::white.withAlpha(opacity));
    g.drawText(text, juce::Rectangle<float>(x + logoW + gap, y, textW + 4.0f, rowH),
               juce::Justification::centredLeft);
  }
}

/** Opening title card: deep haint panel with big centred text. */
inline void drawTitleCard(juce::Graphics &g, juce::Rectangle<float> area, int outW, int outH,
                          const juce::String &title, const TextStyle &captionStyle,
                          const SafeZone &zone = {}) {
  if (title.trim().isEmpty())
    return;
  g.setColour(juce::Colour(0xff143b41).withAlpha(0.94f));
  g.fillRect(area);
  TextStyle st = captionStyle;
  st.size = juce::jmax(st.size * 1.6f, 0.08f);
  st.posY = 0.5f;
  st.align = 1;
  st.box = false;
  st.colour = 0xffffffff;
  drawCaption(g, area, outW, outH, title, st, zone);
}

} // namespace dawcast
