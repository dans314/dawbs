#pragma once
// Brand.h — brand kits: a lower third, an intro sting and an end card, drawn
// the same way in the plugin's preview and in the recorder's video.
#include "SafeZones.h"
#include <juce_graphics/juce_graphics.h>

namespace dawcast {

struct BrandKit {
  juce::String name;     ///< kit name, and the lower third's first line ("Otis Kanno")
  juce::String tagline;  ///< second line ("Producer · Bitwig")
  juce::String handle;   ///< "@otiskanno" (end card)
  juce::String socials;  ///< "YouTube · TikTok · Instagram" (end card)
  juce::String font;     ///< family; empty = the built-in condensed bold
  juce::String logo;     ///< image path (intro + end card); empty = none
  juce::uint32 accent = 0xff4f8f8e; ///< bar / highlight colour
  juce::uint32 panel = 0xff10201f;  ///< card background

  bool isEmpty() const { return name.trim().isEmpty() && handle.trim().isEmpty(); }

  juce::var toVar() const {
    auto *o = new juce::DynamicObject();
    o->setProperty("name", name);
    o->setProperty("tagline", tagline);
    o->setProperty("handle", handle);
    o->setProperty("socials", socials);
    o->setProperty("font", font);
    o->setProperty("logo", logo);
    o->setProperty("accent", juce::String::toHexString((juce::int64)accent));
    o->setProperty("panel", juce::String::toHexString((juce::int64)panel));
    return juce::var(o);
  }
  static BrandKit fromVar(const juce::var &v) {
    BrandKit k;
    k.name = v["name"].toString();
    k.tagline = v["tagline"].toString();
    k.handle = v["handle"].toString();
    k.socials = v["socials"].toString();
    k.font = v["font"].toString();
    k.logo = v["logo"].toString();
    if (v.hasProperty("accent"))
      k.accent = (juce::uint32)v["accent"].toString().getHexValue64();
    if (v.hasProperty("panel"))
      k.panel = (juce::uint32)v["panel"].toString().getHexValue64();
    return k;
  }
};

namespace brand {

constexpr double kLowerThirdIn = 1.0, kLowerThirdHold = 6.0; ///< appears 1 s in, stays 6 s
constexpr double kIntroSeconds = 1.6, kEndSeconds = 4.0;

inline float ease(float t) { // smoothstep
  t = juce::jlimit(0.0f, 1.0f, t);
  return t * t * (3.0f - 2.0f * t);
}

inline juce::Font kitFont(const BrandKit &k, float px, bool bold = true) {
  const int flags = bold ? juce::Font::bold : juce::Font::plain;
  return k.font.isNotEmpty() ? juce::Font(juce::FontOptions(k.font, px, flags))
                             : juce::Font(juce::FontOptions(px, flags | juce::Font::italic))
                                   .withHorizontalScale(0.86f);
}

/** Visibility 0..1 of the lower third `t` seconds into a take. */
inline float lowerThirdAmount(double t) {
  const double a = t - kLowerThirdIn, end = kLowerThirdHold;
  if (a < 0.0 || a > end)
    return 0.0f;
  return ease((float)juce::jmin(a / 0.35, (end - a) / 0.35));
}

/** Name + tagline over a panel with an accent bar, bottom-left inside the safe
 *  area. `amount` 0..1 slides it in from the left. */
inline void drawLowerThird(juce::Graphics &g, juce::Rectangle<float> area, int outW, int outH,
                           const BrandKit &k, const SafeZone &zone, float amount) {
  if (amount <= 0.0f || k.name.trim().isEmpty())
    return;
  const float sx = area.getWidth() / (float)outW;
  const float unit = (float)juce::jmin(outW, outH) * sx;
  const float x0 = area.getX() + area.getWidth() * (float)juce::jmax(0.05, zone.left + 0.02);
  const float bottom = area.getBottom() - area.getHeight() * (float)juce::jmax(0.07, zone.bottom + 0.03);
  const auto f1 = kitFont(k, unit * 0.062f), f2 = kitFont(k, unit * 0.036f, false);
  const float w1 = juce::GlyphArrangement::getStringWidth(f1, k.name.toUpperCase());
  const float w2 = k.tagline.isEmpty() ? 0.0f : juce::GlyphArrangement::getStringWidth(f2, k.tagline);
  const float padX = unit * 0.03f, bar = unit * 0.012f;
  const float h = unit * (k.tagline.isEmpty() ? 0.095f : 0.14f);
  const float w = juce::jmin(area.getWidth() * 0.86f, juce::jmax(w1, w2) + padX * 2.0f + bar);
  const float slide = (1.0f - amount) * (w + unit * 0.06f);
  juce::Rectangle<float> r(x0 - slide, bottom - h, w, h);
  juce::Graphics::ScopedSaveState ss(g);
  g.reduceClipRegion(area.toNearestInt());
  g.setColour(juce::Colour(k.panel).withAlpha(0.82f * amount));
  g.fillRoundedRectangle(r, unit * 0.012f);
  g.setColour(juce::Colour(k.accent).withAlpha(amount));
  g.fillRect(r.removeFromLeft(bar));
  r.removeFromLeft(padX);
  g.setColour(juce::Colours::white.withAlpha(amount));
  g.setFont(f1);
  auto top = k.tagline.isEmpty() ? r : r.removeFromTop(r.getHeight() * 0.58f);
  g.drawText(k.name.toUpperCase(), top, k.tagline.isEmpty() ? juce::Justification::centredLeft
                                                              : juce::Justification::bottomLeft, true);
  if (k.tagline.isNotEmpty()) {
    g.setColour(juce::Colours::white.withAlpha(0.82f * amount));
    g.setFont(f2);
    g.drawText(k.tagline, r.withTrimmedTop(unit * 0.004f), juce::Justification::topLeft, true);
  }
}

/** Full-frame intro sting: logo scales in, the name wipes in under it. */
inline void drawIntroCard(juce::Graphics &g, juce::Rectangle<float> area, int outW, int outH,
                          const BrandKit &k, const juce::Image &logo, double t) {
  const float p = (float)juce::jlimit(0.0, 1.0, t / kIntroSeconds);
  const float sx = area.getWidth() / (float)outW;
  const float unit = (float)juce::jmin(outW, outH) * sx;
  g.setColour(juce::Colour(k.panel));
  g.fillRect(area);
  const float in = ease(p / 0.45f), out = 1.0f - ease((p - 0.82f) / 0.18f);
  const float a = in * out;
  auto c = area.getCentre();
  float y = c.y;
  if (logo.isValid()) {
    const float lh = unit * 0.28f * (0.86f + 0.14f * in);
    const float lw = lh * (float)logo.getWidth() / (float)juce::jmax(1, logo.getHeight());
    g.setOpacity(a);
    g.drawImage(logo, {c.x - lw * 0.5f, c.y - lh * 0.75f, lw, lh}, juce::RectanglePlacement::centred);
    g.setOpacity(1.0f);
    y = c.y + lh * 0.38f;
  }
  const auto title = (k.name.isNotEmpty() ? k.name : k.handle).toUpperCase();
  const auto f = kitFont(k, unit * 0.085f);
  const float tw = juce::GlyphArrangement::getStringWidth(f, title);
  const float wipe = ease((p - 0.18f) / 0.4f);
  juce::Rectangle<float> tr(c.x - tw * 0.5f, y, tw, unit * 0.11f);
  {
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(tr.withWidth(tr.getWidth() * wipe).toNearestInt().expanded(2, 2));
    g.setColour(juce::Colours::white.withAlpha(out));
    g.setFont(f);
    g.drawText(title, tr, juce::Justification::centred, false);
  }
  g.setColour(juce::Colour(k.accent).withAlpha(out));
  const float bw = tw * wipe;
  g.fillRect(juce::Rectangle<float>(c.x - bw * 0.5f, tr.getBottom() + unit * 0.012f, bw, unit * 0.008f));
}

/** End card: "FOLLOW" + handle, socials, logo. */
inline void drawEndCard(juce::Graphics &g, juce::Rectangle<float> area, int outW, int outH,
                        const BrandKit &k, const juce::Image &logo, double t) {
  const float p = (float)juce::jlimit(0.0, 1.0, t / kEndSeconds);
  const float sx = area.getWidth() / (float)outW;
  const float unit = (float)juce::jmin(outW, outH) * sx;
  g.setColour(juce::Colour(k.panel));
  g.fillRect(area);
  const float a = ease(p / 0.15f) * (1.0f - ease((p - 0.9f) / 0.1f));
  auto c = area.getCentre();
  float y = c.y - unit * 0.18f;
  if (logo.isValid()) {
    const float lh = unit * 0.16f;
    const float lw = lh * (float)logo.getWidth() / (float)juce::jmax(1, logo.getHeight());
    g.setOpacity(a);
    g.drawImage(logo, {c.x - lw * 0.5f, y - lh, lw, lh}, juce::RectanglePlacement::centred);
    g.setOpacity(1.0f);
    y += unit * 0.03f;
  }
  g.setColour(juce::Colour(k.accent).withAlpha(a));
  g.setFont(kitFont(k, unit * 0.05f));
  g.drawText("FOLLOW", juce::Rectangle<float>(area.getX(), y, area.getWidth(), unit * 0.07f),
             juce::Justification::centred, false);
  y += unit * 0.07f;
  g.setColour(juce::Colours::white.withAlpha(a));
  g.setFont(kitFont(k, unit * 0.1f));
  const auto handle = k.handle.isNotEmpty() ? k.handle : k.name;
  g.drawFittedText(handle, juce::Rectangle<float>(area.getX() + unit * 0.04f, y, area.getWidth() - unit * 0.08f,
                                                  unit * 0.13f).toNearestInt(),
                   juce::Justification::centred, 1, 0.6f);
  y += unit * 0.15f;
  if (k.socials.isNotEmpty()) {
    g.setColour(juce::Colours::white.withAlpha(0.8f * a));
    g.setFont(kitFont(k, unit * 0.04f, false));
    g.drawFittedText(k.socials, juce::Rectangle<float>(area.getX() + unit * 0.04f, y,
                                                       area.getWidth() - unit * 0.08f, unit * 0.06f).toNearestInt(),
                     juce::Justification::centred, 1, 0.7f);
  }
}

/** Click ripple: an expanding ring `age` seconds after the click (0.45 s life). */
inline void drawRipple(juce::Graphics &g, float cx, float cy, float radius, double age, juce::Colour c) {
  const float p = (float)(age / 0.45);
  if (p < 0.0f || p > 1.0f)
    return;
  const float r = radius * (0.5f + 1.6f * ease(p));
  g.setColour(c.withMultipliedAlpha(1.0f - p));
  g.drawEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f, juce::jmax(1.5f, radius * 0.18f * (1.0f - 0.5f * p)));
}

} // namespace brand
} // namespace dawcast
