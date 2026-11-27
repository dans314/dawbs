#pragma once
// UserPrefs.h — settings that follow you across projects (skin, saved marks).
// Stored in ~/Library/Application Support/DawBS/DawBS.settings.
#include "QuickEdits.h"
#include "Brand.h"
#include <juce_data_structures/juce_data_structures.h>

namespace dawcast {

inline juce::PropertiesFile &userPrefs() {
  static juce::PropertiesFile file([] {
    juce::PropertiesFile::Options o;
    o.applicationName = "DawBS";
    o.folderName = "DawBS";
    o.filenameSuffix = "settings";
    o.osxLibrarySubFolder = "Application Support";
    return o;
  }());
  return file;
}

// ── Saved marks (watermark text / logo / place / opacity) ──────────────
struct SavedMark {
  juce::String name, text, logo;
  int corner = 3;
  float opacity = 0.8f, x = -1.0f, y = -1.0f;

  static SavedMark fromQuick(const QuickEdits &q) {
    SavedMark m;
    m.text = q.watermarkText;
    m.logo = q.watermarkLogo;
    m.corner = q.watermarkCorner;
    m.opacity = q.watermarkOpacity;
    m.x = q.wmX;
    m.y = q.wmY;
    m.name = m.text.trim().isNotEmpty() ? m.text.trim()
             : m.logo.isNotEmpty()      ? juce::File(m.logo).getFileNameWithoutExtension()
                                        : juce::String("Mark");
    if (m.text.trim().isNotEmpty() && m.logo.isNotEmpty())
      m.name << " + logo";
    return m;
  }
  void applyTo(QuickEdits &q) const {
    q.watermarkText = text;
    q.watermarkLogo = logo;
    q.watermarkCorner = juce::jlimit(0, 3, corner);
    q.watermarkOpacity = juce::jlimit(0.1f, 1.0f, opacity);
    q.wmX = x;
    q.wmY = y;
  }
  bool sameAs(const QuickEdits &q) const {
    return text == q.watermarkText && logo == q.watermarkLogo && corner == q.watermarkCorner &&
           std::abs(x - q.wmX) < 1e-4f && std::abs(y - q.wmY) < 1e-4f;
  }
  juce::var toVar() const {
    auto *o = new juce::DynamicObject();
    o->setProperty("name", name);
    o->setProperty("text", text);
    o->setProperty("logo", logo);
    o->setProperty("corner", corner);
    o->setProperty("opacity", opacity);
    o->setProperty("x", x);
    o->setProperty("y", y);
    return juce::var(o);
  }
  static SavedMark fromVar(const juce::var &v) {
    SavedMark m;
    m.name = v["name"].toString();
    m.text = v["text"].toString();
    m.logo = v["logo"].toString();
    m.corner = juce::jlimit(0, 3, v.hasProperty("corner") ? (int)v["corner"] : 3);
    m.opacity = v.hasProperty("opacity") ? (float)(double)v["opacity"] : 0.8f;
    m.x = v.hasProperty("x") ? (float)(double)v["x"] : -1.0f;
    m.y = v.hasProperty("y") ? (float)(double)v["y"] : -1.0f;
    return m;
  }
};

inline juce::Array<SavedMark> savedMarks() {
  juce::Array<SavedMark> out;
  const auto v = juce::JSON::parse(userPrefs().getValue("savedMarks", "[]"));
  if (auto *a = v.getArray())
    for (const auto &e : *a)
      out.add(SavedMark::fromVar(e));
  return out;
}

inline void storeSavedMarks(const juce::Array<SavedMark> &marks) {
  juce::Array<juce::var> a;
  for (const auto &m : marks)
    a.add(m.toVar());
  userPrefs().setValue("savedMarks", juce::JSON::toString(juce::var(a), true));
  userPrefs().saveIfNeeded();
}

/** Saves (or replaces, by name) a mark. Returns its name. */
inline juce::String saveMark(const QuickEdits &q) {
  auto marks = savedMarks();
  const auto m = SavedMark::fromQuick(q);
  bool replaced = false;
  for (auto &e : marks)
    if (e.name == m.name) {
      e = m;
      replaced = true;
    }
  if (!replaced)
    marks.add(m);
  storeSavedMarks(marks);
  return m.name;
}

/** Name of the mark new projects start with ("" = none). */
inline juce::String defaultMarkName() { return userPrefs().getValue("defaultMark"); }
inline void setDefaultMarkName(const juce::String &n) {
  userPrefs().setValue("defaultMark", n);
  userPrefs().saveIfNeeded();
}

/** Puts the default mark (if any) on a fresh project's settings. */
inline void applyDefaultMark(QuickEdits &q) {
  const auto want = defaultMarkName();
  if (want.isEmpty())
    return;
  for (const auto &m : savedMarks())
    if (m.name == want) {
      m.applyTo(q);
      return;
    }
}

// ── Brand kits ──────────────────────────────────────────────────────────
inline juce::Array<BrandKit> brandKits() {
  juce::Array<BrandKit> out;
  const auto v = juce::JSON::parse(userPrefs().getValue("brandKits", "[]"));
  if (auto *a = v.getArray())
    for (const auto &e : *a)
      out.add(BrandKit::fromVar(e));
  return out;
}

inline void storeBrandKits(const juce::Array<BrandKit> &kits) {
  juce::Array<juce::var> a;
  for (const auto &k : kits)
    a.add(k.toVar());
  userPrefs().setValue("brandKits", juce::JSON::toString(juce::var(a), true));
  userPrefs().saveIfNeeded();
}

/** The kit called `name` (empty kit if none). */
inline BrandKit brandKitNamed(const juce::String &name) {
  for (const auto &k : brandKits())
    if (k.name == name)
      return k;
  return {};
}

/** Saves or replaces (by name) a kit. */
inline void saveBrandKit(const BrandKit &k, const juce::String &oldName = {}) {
  auto kits = brandKits();
  bool done = false;
  for (auto &e : kits)
    if (e.name == (oldName.isNotEmpty() ? oldName : k.name)) {
      e = k;
      done = true;
    }
  if (!done)
    kits.add(k);
  storeBrandKits(kits);
}

} // namespace dawcast
