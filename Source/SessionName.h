#pragma once
// SessionName.h — turns a DAW's window title or project path into the
// session name used for file names ("Night Drive 140BPM - DAWBS").

#include <juce_core/juce_core.h>

namespace dawcast {

/** "Night Drive [Night Drive Project] - Ableton Live 12 Suite" -> "Night Drive",
 *  "Night Drive.flp - FL Studio 2024" -> "Night Drive", "*beat 3 - REAPER v7"
 *  -> "beat 3", "Bitwig Studio - Night Drive" -> "Night Drive". */
inline juce::String sessionNameFromTitle(juce::String title) {
  static const char *appWords[] = {"ableton", "logic pro", "fl studio", "reaper",
                                   "bitwig",  "studio one", "cubase", "pro tools", "nuendo",
                                   "digital performer", "renoise", "reason", "garageband",
                                   "audition", "dawbs", "dawcast", "luna", "tracktion",
                                   "waveform", "ardour", "maschine"};
  static const char *viewWords[] = {"tracks", "mixer", "arrange", "arrangement", "edit", "mix",
                                    "playlist", "piano roll", "channel rack", "session", "window",
                                    "main window", "project", "untitled project"};
  static const char *exts[] = {".als", ".flp", ".rpp", ".logicx", ".bwproject", ".song",
                               ".cpr", ".ptx", ".aup3", ".reason", ".band", ".dawproject"};

  title = title.trim();
  while (title.startsWithChar('*') || title.startsWith(juce::String::fromUTF8("\xe2\x80\xa2")))
    title = title.substring(1).trim();
  // Ableton: "Name [Name Project]" — drop bracketed paths / project folders.
  while (title.contains("[") && title.fromFirstOccurrenceOf("[", false, false).contains("]"))
    title = (title.upToFirstOccurrenceOf("[", false, false) +
             title.fromFirstOccurrenceOf("]", false, false))
                .trim();
  title = title.replace(juce::String::fromUTF8(" \xe2\x80\x94 "), " - ")
              .replace(juce::String::fromUTF8(" \xe2\x80\x93 "), " - ")
              .replace(" | ", " - ");

  juce::StringArray parts;
  for (juce::String rest = title; rest.isNotEmpty();) {
    const int at = rest.indexOf(" - ");
    parts.add(at < 0 ? rest : rest.substring(0, at));
    rest = at < 0 ? juce::String() : rest.substring(at + 3);
  }
  parts.trim();
  parts.removeEmptyStrings();

  for (auto part : parts) {
    const juce::String lower = part.toLowerCase();
    bool isApp = false;
    for (const char *w : appWords)
      if (lower.startsWith(w))
        isApp = true;
    for (const char *w : viewWords)
      if (lower == w)
        isApp = true;
    if (isApp)
      continue;
    for (const char *e : exts)
      if (lower.endsWith(e))
        part = part.dropLastCharacters((int)strlen(e));
    if (part.endsWith(" *"))
      part = part.dropLastCharacters(2);
    part = part.replace("(Edited)", "").trim();
    if (part.isNotEmpty() && !part.equalsIgnoreCase("untitled"))
      return part;
  }
  return {};
}

/** Project path -> name ("…/Night Drive Project/Night Drive.als" -> "Night Drive"). */
inline juce::String sessionNameFromPath(const juce::String &path) {
  if (path.isEmpty())
    return {};
  return sessionNameFromTitle(juce::File(path).getFileName());
}

/** "<session> <bpm>BPM - DAWBS" (BPM left out when unknown). */
inline juce::String defaultFileBase(const juce::String &session, double bpm) {
  juce::String name = session.trim().isNotEmpty() ? session.trim() : juce::String("Untitled Session");
  if (bpm > 0.0)
    name << " " << juce::String(bpm, std::abs(bpm - std::round(bpm)) < 0.01 ? 0 : 1) << "BPM";
  return name + " - DAWBS";
}

} // namespace dawcast
