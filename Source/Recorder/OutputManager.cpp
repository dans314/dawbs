#include "OutputManager.h"

OutputManager::OutputManager() {
  outputDirectory =
      juce::File::getSpecialLocation(juce::File::userMoviesDirectory)
          .getChildFile("DawBS");
  outputDirectory.createDirectory();
}

void OutputManager::setOutputDirectory(const juce::File &dir) {
  outputDirectory = dir;
  outputDirectory.createDirectory();
}

juce::File OutputManager::getOutputDirectory() const noexcept {
  return outputDirectory;
}

juce::File OutputManager::generateOutputFile(bool proRes) const {
  const juce::Time now = juce::Time::getCurrentTime();
  const juce::String timestamp = juce::String::formatted(
      "%04d-%02d-%02d_%02d%02d%02d", now.getYear(), now.getMonth() + 1,
      now.getDayOfMonth(), now.getHours(), now.getMinutes(), now.getSeconds());

  const juce::String ext = proRes ? "mov" : "mp4";
  return outputDirectory.getChildFile("DawBS_" + timestamp + "." + ext);
}

juce::File OutputManager::uniqueFile(const juce::String &base, const juce::String &ext) const {
  outputDirectory.createDirectory();
  const juce::String clean = sanitise(base).isNotEmpty() ? sanitise(base) : juce::String("DawBS");
  juce::File f = outputDirectory.getChildFile(clean + "." + ext);
  for (int n = 2; f.exists() && n < 1000; ++n)
    f = outputDirectory.getChildFile(clean + " (" + juce::String(n) + ")." + ext);
  return f;
}

juce::String OutputManager::sanitise(const juce::String &name) {
  juce::String s = name.replaceCharacters("/\\:*?\"<>|", "---------").trim();
  while (s.contains("  "))
    s = s.replace("  ", " ");
  return s.substring(0, 120).trim();
}
