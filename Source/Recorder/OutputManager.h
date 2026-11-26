#pragma once
#include <juce_core/juce_core.h>

/**
 * OutputManager
 *
 * 録画ファイルの保存先・命名規則を管理する。
 * デフォルト保存先: ~/Movies/DawBS/
 */
class OutputManager {
public:
  OutputManager();

  /** 録画ファイルの保存先ディレクトリを設定する。 */
  void setOutputDirectory(const juce::File &dir);

  juce::File getOutputDirectory() const noexcept;

  /**
   * 次の録画ファイルパスを生成して返す。
   * 例: ~/Movies/DawBS/DawCast_2026-05-01_143022.mp4
   */
  juce::File generateOutputFile(bool proRes = false) const;

  /** `<dir>/<base>.<ext>`, or `<base> (2).<ext>` etc. if that exists. */
  juce::File uniqueFile(const juce::String &base, const juce::String &ext) const;

  /** Removes characters macOS / apps choke on in file names. */
  static juce::String sanitise(const juce::String &name);

private:
  juce::File outputDirectory;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(OutputManager)
};
