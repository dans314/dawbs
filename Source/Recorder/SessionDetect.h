#pragma once
// SessionDetect — finds the DAW's open project name for file names.
//
// Some DAWs don't show the project in a window title (Bitwig draws its own
// tabs) and run plug-ins in a helper process, so the plug-in alone can't see
// it. The recorder tries, in order:
//   1. the DAW's main window title (Ableton, FL Studio, Reaper, Logic ...)
//   2. files the DAW (and its engine / helper processes) has open: a project
//      file, or a file inside a folder that holds one
//   3. Spotlight: the newest project file of the DAW's type saved since the
//      DAW was launched (so an older project is never picked)
#include <juce_core/juce_core.h>
#include <string>

namespace SessionDetect {

struct Result {
  juce::String name;   ///< "Night Drive" (empty = not found)
  juce::String source; ///< "title" / "open files" / "spotlight"
  juce::String path;   ///< project file, when known
};

/** `slowSources` = allow the Spotlight step (~0.1-1 s). Thread-safe. */
Result detect(const std::string &bundleId, bool slowSources);

/** Project-file extensions for a DAW bundle id (all known ones if unknown). */
juce::StringArray extensionsFor(const juce::String &bundleId);

/** Which project, if any, sits at / above `path` (pure logic; for tests). */
juce::String projectNameForPath(const juce::String &path, const juce::StringArray &exts);

} // namespace SessionDetect
