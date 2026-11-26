#pragma once
// Theme.h — visual language for the plugin UI.
// Inspired by the Instagram Edits look: pure black canvas, frosted dark
// cards, a warm violet → magenta → pink → orange gradient used sparingly for
// the record ring / selection outlines, monospace display type for time.

#include <juce_gui_basics/juce_gui_basics.h>

namespace dawcast::ui {

namespace colours {
inline const juce::Colour background{0xff000000};
inline const juce::Colour card{0xff111215};
inline const juce::Colour cardRaised{0xff1a1b20};
inline const juce::Colour border{0xff26282e};
inline const juce::Colour textPrimary{0xffffffff};
inline const juce::Colour textSecondary{0xff9a9ca4};
inline const juce::Colour textMuted{0xff5c5f68};
inline const juce::Colour live{0xffff2d6f}; // recording / live indicator

// Gradient stops (violet → magenta → pink → orange)
inline const juce::Colour g0{0xff7b3cff};
inline const juce::Colour g1{0xffd61fbf};
inline const juce::Colour g2{0xffff2d6f};
inline const juce::Colour g3{0xffff8a1f};
} // namespace colours

/** 45° sunset gradient across the given bounds. */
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
