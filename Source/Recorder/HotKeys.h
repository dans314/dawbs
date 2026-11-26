#pragma once
// HotKeys — system-wide shortcuts for record/stop and pause/resume, so they
// work while the plug-in window is minimised or closed. Uses Carbon
// RegisterEventHotKey: no Accessibility permission needed.
#include <functional>
#include <juce_core/juce_core.h>

class HotKeys {
public:
  /** Presets: 0 off, 1 Ctrl+Option+R / P, 2 Cmd+Option+R / P, 3 F13 / F14. */
  static void setPreset(int preset);
  /** Called on the main thread with "record" or "pause". */
  static void setCallback(std::function<void(const juce::String &)> cb);
  static juce::String describe(int preset);
  /** Short macOS system sound as feedback ("Tink", "Pop", "Morse"...). */
  static void playSound(const char *name);
};
