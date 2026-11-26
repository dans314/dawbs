#pragma once
// Theme.h — visual language for the plugin UI.
// Layout inspired by the Instagram Edits look (dark canvas, rounded cards,
// pill toggles, monospace time), coloured in haint blue: a deep teal → haint
// blue → pale sky gradient used sparingly for the record ring / selections.

#include <juce_gui_basics/juce_gui_basics.h>

namespace dawcast::ui {

namespace colours {
// Haint blue theme — the pale blue-green of Southern porch ceilings, on a
// near-black blue canvas.
inline const juce::Colour background{0xff05090b};
inline const juce::Colour card{0xff0d1417};
inline const juce::Colour cardRaised{0xff142024};
inline const juce::Colour border{0xff22343a};
inline const juce::Colour textPrimary{0xffeef8f6};
inline const juce::Colour textSecondary{0xff92aaae};
inline const juce::Colour textMuted{0xff55696e};
inline const juce::Colour accent{0xffa7d8d4};    // haint blue
inline const juce::Colour accentInk{0xff06191b}; // text on haint blue
inline const juce::Colour live{0xff8fe6de};      // recording indicator

// Gradient stops: deep porch-shadow teal → haint blue → pale sky
inline const juce::Colour g0{0xff2b6f7b};
inline const juce::Colour g1{0xff5aa9b4};
inline const juce::Colour g2{0xff9fd6d3};
inline const juce::Colour g3{0xffdaf3ee};
} // namespace colours

/** 45° haint-blue gradient across the given bounds. */
inline juce::ColourGradient brandGradient(juce::Rectangle<float> r) {
  juce::ColourGradient g(colours::g0, r.getBottomLeft(), colours::g3,
                         r.getTopRight(), false);
  g.addColour(0.38, colours::g1);
  g.addColour(0.66, colours::g2);
  return g;
}

namespace fonts {
inline juce::Font sans(float h, bool bold = false) {
  return juce::Font(
      juce::FontOptions(h, bold ? juce::Font::bold : juce::Font::plain));
}
inline juce::Font mono(float h, bool bold = false) {
  return juce::Font(juce::FontOptions(
      juce::Font::getDefaultMonospacedFontName(), h,
      bold ? juce::Font::bold : juce::Font::plain));
}
/** Small uppercase section label ("FORMAT", "CAPTURE" …). */
inline juce::Font eyebrow() {
  return sans(10.5f, true).withExtraKerningFactor(0.12f);
}
} // namespace fonts

constexpr float kCardRadius = 14.0f;

} // namespace dawcast::ui
