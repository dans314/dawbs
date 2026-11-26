#pragma once
// Theme.h — DawCast look: Goodhertz-style hardware-panel layout (light paper
// panels, hairline rules, bold italic condensed labels, filled/outlined tag
// buttons, a solid colour band down the middle, dark info bar) in a haint
// blue palette.

#include <juce_gui_basics/juce_gui_basics.h>

namespace dawcast::ui {

namespace colours {
// Paper + ink
inline const juce::Colour paper{0xfff3f7f6};     // panel background
inline const juce::Colour paperBright{0xffffffff};
inline const juce::Colour line{0xffcddcda};      // hairline rules
inline const juce::Colour ink{0xff17363b};       // primary text
inline const juce::Colour inkSoft{0xff5d7a7e};   // secondary text
inline const juce::Colour inkMuted{0xff9fb4b5};  // hints, disabled

// Haint blue
inline const juce::Colour accent{0xff3b8893};    // deep haint: filled tags, labels
inline const juce::Colour haint{0xffa7d8d4};     // classic haint blue
inline const juce::Colour wash{0xffdcefed};      // pale haint fills / outlines
inline const juce::Colour band{0xff3b8893};      // centre band
inline const juce::Colour bandDeep{0xff2e6f78};
inline const juce::Colour footer{0xff143b41};    // bottom info bar
inline const juce::Colour warn{0xffb5651d};      // error text on paper
inline const juce::Colour live{0xffffffff};      // recording indicator on band
} // namespace colours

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
