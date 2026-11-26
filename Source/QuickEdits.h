#pragma once
// QuickEdits.h — the "quick edit" settings shared by plugin and recorder.

#include <juce_core/juce_core.h>

namespace dawcast {

struct QuickEdits {
  // Overlay layout
  int overlayLayout = 0;        ///< 0 bubble, 1 split
  // Visualizer
  int visStyle = 0;             ///< 0 off, 1 bars, 2 wave, 3 pulse
  int visPosition = 0;          ///< 0 bottom, 1 middle, 2 top
  juce::uint32 visColour = 0xffa7d8d4;
  // Zoom punches
  int punchMode = 0;            ///< 0 off, 1 kicks, 2 beats, 3 bars
  // Badges
  bool bpmBadge = false;
  juce::String customBadge;     ///< e.g. "F# MIN"
  // Watermark
  juce::String watermarkText;   ///< e.g. "@yourname"
  juce::String watermarkLogo;   ///< path to a PNG/JPG
  int watermarkCorner = 3;      ///< 0 TL, 1 TR, 2 BL, 3 BR
  float watermarkOpacity = 0.8f;
  // Title card + fades
  juce::String titleText;
  double titleSeconds = 0.0;    ///< 0 = off
  double fadeSeconds = 0.0;     ///< fade in at start / out at stop
  // Automation
  double bestPartSeconds = 0.0; ///< 0 off, 15 / 30 / 60
  double replaySeconds = 0.0;   ///< 0 off, 30 / 60 (instant replay buffer)
  bool followDaw = false;       ///< start / stop with the DAW transport

  juce::var toVar() const {
    auto *o = new juce::DynamicObject(); // NOSONAR - owned by juce::var
    o->setProperty("overlayLayout", overlayLayout == 1 ? "split" : "bubble");
    o->setProperty("visStyle", visStyle);
    o->setProperty("visPosition", visPosition);
    o->setProperty("visColour", juce::String::toHexString((juce::int64)visColour));
    o->setProperty("punchMode", punchMode);
    o->setProperty("bpmBadge", bpmBadge);
    o->setProperty("customBadge", customBadge);
    o->setProperty("watermarkText", watermarkText);
    o->setProperty("watermarkLogo", watermarkLogo);
    o->setProperty("watermarkCorner", watermarkCorner);
    o->setProperty("watermarkOpacity", watermarkOpacity);
    o->setProperty("titleText", titleText);
    o->setProperty("titleSeconds", titleSeconds);
    o->setProperty("fadeSeconds", fadeSeconds);
    o->setProperty("bestPartSeconds", bestPartSeconds);
    o->setProperty("replaySeconds", replaySeconds);
    o->setProperty("followDaw", followDaw);
    return juce::var(o);
  }

  static QuickEdits fromVar(const juce::var &v) {
    QuickEdits q;
    if (!v.isObject())
      return q;
    auto i = [&](const char *k, int d) { return v.hasProperty(k) ? (int)v[k] : d; };
    auto d = [&](const char *k, double def) { return v.hasProperty(k) ? (double)v[k] : def; };
    auto b = [&](const char *k, bool def) { return v.hasProperty(k) ? (bool)v[k] : def; };
    auto s = [&](const char *k) { return v[k].toString(); };
    q.overlayLayout = s("overlayLayout") == "split" ? 1 : 0;
    q.visStyle = juce::jlimit(0, 3, i("visStyle", 0));
    q.visPosition = juce::jlimit(0, 2, i("visPosition", 0));
    if (v.hasProperty("visColour"))
      q.visColour = (juce::uint32)s("visColour").getHexValue64();
    q.punchMode = juce::jlimit(0, 3, i("punchMode", 0));
    q.bpmBadge = b("bpmBadge", false);
    q.customBadge = s("customBadge");
    q.watermarkText = s("watermarkText");
    q.watermarkLogo = s("watermarkLogo");
    q.watermarkCorner = juce::jlimit(0, 3, i("watermarkCorner", 3));
    q.watermarkOpacity = (float)juce::jlimit(0.1, 1.0, d("watermarkOpacity", 0.8));
    q.titleText = s("titleText");
    q.titleSeconds = juce::jlimit(0.0, 5.0, d("titleSeconds", 0.0));
    q.fadeSeconds = juce::jlimit(0.0, 3.0, d("fadeSeconds", 0.0));
    q.bestPartSeconds = d("bestPartSeconds", 0.0);
    q.replaySeconds = d("replaySeconds", 0.0);
    q.followDaw = b("followDaw", false);
    return q;
  }
};

} // namespace dawcast
