#pragma once
// Theme.h — DawCast look: Goodhertz-style hardware-panel layout (light paper
// panels, hairline rules, bold italic condensed labels, filled/outlined tag
// buttons, a solid colour band down the middle, dark info bar) in a haint
// blue palette.

#include <array>
#include <juce_gui_basics/juce_gui_basics.h>

namespace dawcast::ui {

namespace colours {
// Mutable so a skin can be swapped at run time (see applySkin). Defaults =
// the original Haint light look.
// Paper + ink
inline juce::Colour paper{0xfff3f7f6};     // panel background
inline juce::Colour paperBright{0xffffffff};
inline juce::Colour line{0xffcddcda};      // hairline rules
inline juce::Colour ink{0xff17363b};       // primary text
inline juce::Colour inkSoft{0xff5d7a7e};   // secondary text
inline juce::Colour inkMuted{0xff9fb4b5};  // hints, disabled

// Haint blue (the highlight every skin shares)
inline juce::Colour accent{0xff3b8893};    // deep accent: filled tags, labels
inline const juce::Colour haint{0xffa7d8d4}; // classic haint blue
inline juce::Colour wash{0xffdcefed};      // pale accent fills / outlines
inline juce::Colour band{0xff3b8893};      // centre band
inline juce::Colour bandDeep{0xff2e6f78};
inline juce::Colour footer{0xff143b41};    // bottom info bar
inline juce::Colour warn{0xffb5651d};      // error text on paper
inline juce::Colour live{0xffffffff};      // recording indicator on band
} // namespace colours

/** A skin: the colours that pair with haint blue. Light + dark are derived. */
struct Skin {
  const char *name;
  juce::uint32 accent, band, footer;
};

inline const std::array<Skin, 10> &skins() {
  static const std::array<Skin, 10> list{{
      {"Haint (default)", 0xff3b8893, 0xff3b8893, 0xff143b41},
      {"Porch Coral", 0xffc4573c, 0xffd9694c, 0xff3a1f19},
      {"Magnolia Green", 0xff2f6b55, 0xff3a7d63, 0xff142a22},
      {"Indigo Dye", 0xff3f4f96, 0xff4b5ca8, 0xff181d3a},
      {"Red Clay", 0xffa85a32, 0xffb8683e, 0xff35200f},
      {"Marsh Moss", 0xff5f6e2c, 0xff6f7f36, 0xff23290f},
      {"Muscadine Plum", 0xff7a3f70, 0xff8a4c80, 0xff2c1629},
      {"Brass Bell", 0xff9a6c12, 0xffb07d18, 0xff302308},
      {"Tidewater Slate", 0xff3e5361, 0xff4a6272, 0xff161f26},
      {"Azalea Rose", 0xffad5168, 0xffbf6079, 0xff371722},
  }};
  return list;
}

inline int &currentSkin() { static int s = 0; return s; }
inline bool &currentDark() { static bool d = false; return d; }

/** Sets every palette colour for skin `index` in light or dark mode. */
inline void applySkin(int index, bool dark) {
  using juce::Colour;
  index = juce::jlimit(0, (int)skins().size() - 1, index);
  currentSkin() = index;
  currentDark() = dark;
  const auto &sk = skins()[(size_t)index];
  const Colour acc(sk.accent), bnd(sk.band), ftr(sk.footer);
  namespace c = colours;
  c::band = bnd;
  c::bandDeep = bnd.interpolatedWith(Colour(0xff000000), 0.22f);
  c::live = Colour(0xffffffff);
  if (!dark) {
    if (index == 0) { // the original look, exactly
      c::paper = Colour(0xfff3f7f6); c::paperBright = Colour(0xffffffff); c::line = Colour(0xffcddcda);
      c::ink = Colour(0xff17363b); c::inkSoft = Colour(0xff5d7a7e); c::inkMuted = Colour(0xff9fb4b5);
      c::accent = acc; c::wash = Colour(0xffdcefed); c::footer = ftr; c::warn = Colour(0xffb5651d);
      return;
    }
    c::paper = Colour(0xfffbfaf8).interpolatedWith(acc, 0.045f);
    c::paperBright = Colour(0xffffffff);
    c::line = c::paper.interpolatedWith(acc, 0.2f);
    c::ink = acc.interpolatedWith(Colour(0xff000000), 0.62f);
    c::inkSoft = c::ink.interpolatedWith(c::paper, 0.38f);
    c::inkMuted = c::ink.interpolatedWith(c::paper, 0.62f);
    c::accent = acc;
    c::wash = Colour(0xffffffff).interpolatedWith(acc, 0.14f);
    c::footer = ftr;
    c::warn = Colour(0xffb5651d);
  } else {
    c::paper = Colour(0xff121517).interpolatedWith(acc, 0.1f);
    c::paperBright = c::paper.interpolatedWith(Colour(0xffffffff), 0.07f);
    c::line = c::paper.interpolatedWith(Colour(0xffffffff), 0.15f);
    c::ink = Colour(0xffeef3f2);
    c::inkSoft = c::ink.interpolatedWith(c::paper, 0.32f);
    c::inkMuted = c::ink.interpolatedWith(c::paper, 0.58f);
    c::accent = acc.interpolatedWith(Colour(0xffffffff), 0.22f); // readable on dark paper
    c::wash = c::paper.interpolatedWith(acc, 0.32f);
    c::footer = ftr.interpolatedWith(Colour(0xff000000), 0.35f);
    c::warn = Colour(0xffe58a4a);
    c::bandDeep = bnd.interpolatedWith(Colour(0xff000000), 0.35f);
  }
}

namespace fonts {
/** First installed family from a preference list (cached). */
inline juce::String pickFamily(std::initializer_list<const char *> prefs) {
  const auto installed = juce::Font::findAllTypefaceNames();
  for (auto *p : prefs)
    if (installed.contains(p))
      return p;
  return {};
}

/** Bold italic condensed display face (Avenir Next Condensed on macOS). */
inline const juce::String &labelFamily() {
  static const juce::String fam =
      pickFamily({"Avenir Next Condensed", "Futura", "Roboto Condensed",
                  "Barlow Condensed", "Oswald", "DejaVu Sans Condensed"});
  return fam;
}

inline juce::Font label(float h, bool italic = true) {
  const int style = juce::Font::bold | (italic ? juce::Font::italic : 0);
  const auto &fam = labelFamily();
  return fam.isNotEmpty() ? juce::Font(juce::FontOptions(fam, h, style))
                          : juce::Font(juce::FontOptions(h, style));
}

inline juce::Font sans(float h, bool bold = false) {
  return juce::Font(
      juce::FontOptions(h, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font italic(float h) {
  return juce::Font(juce::FontOptions(h, juce::Font::italic));
}

/** A caption typeface by family name (bold), falling back to the default. */
inline juce::Font caption(const juce::String &family, float h) {
  return family.isNotEmpty()
             ? juce::Font(juce::FontOptions(family, h, juce::Font::bold))
             : juce::Font(juce::FontOptions(h, juce::Font::bold));
}
} // namespace fonts

/** The ten caption typefaces offered in the plugin (all ship with macOS). */
inline const juce::StringArray &captionFonts() {
  static const juce::StringArray list{
      "Helvetica Neue", "Avenir Next", "Futura",        "Impact",
      "Arial Black",    "Gill Sans",   "Didot",         "American Typewriter",
      "Marker Felt",    "Menlo"};
  return list;
}

constexpr float kRadius = 5.0f;

} // namespace dawcast::ui
