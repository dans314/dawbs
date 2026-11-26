#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <memory>

#include "Compositor.h"

/**
 * FFmpegMuxer
 *
 * 音声（PCM）と映像（H.264 / ProRes）を mux して動画ファイルに書き出す。
 * VideoToolbox によるハードウェアエンコードを使用。
 */
class FFmpegMuxer {
public:
  FFmpegMuxer();
  ~FFmpegMuxer();

  struct Settings {
    juce::File outputFile;
    int width = 1920;
    int height = 1080;
    int fps = 60;
    double sampleRate = 48000.0;
    int numChannels = 2;
    bool useProRes = false; // false = H.264

    // ── Social-format output ──────────────────────────────────
    /** How a capture with a different aspect ratio is placed on the
     *  width x height canvas (Fit = letterbox, Fill = centre crop). */
    dawcast::Framing framing = dawcast::Framing::Fit;
    /** Fill only: the user's focus box (centre + zoom) on the capture. */
    dawcast::CropBox crop;
    /** Fill only: move the focus box after the mouse (see setFollowTarget). */
    bool followMouse = false;
    /** Optional full-canvas overlay (caption text), burned into every frame.
     *  Must be width x height; ignored otherwise. */
    std::shared_ptr<const dawcast::Overlay> overlay;
    /** Camera bubble composited over the main source. */
    dawcast::PipSettings pip;
  };

  bool open(const Settings &settings);
  void close();

  /** Length of the most recently closed recording, in seconds (longest of
   *  the video and audio tracks). Valid after close(). */
  double getLastDurationSeconds() const noexcept;

  /** 映像フレームを追加する。srcWidth/srcHeight は実キャプチャ寸法。
   *  出力サイズ（Settings.width/height）と異なる場合 swscale がリサイズする。
   */
  void writeVideoFrame(const uint8_t *pixelData, int stride, int srcWidth,
                       int srcHeight, double timestampSeconds);

  /** Cursor position as a fraction of the captured source (0..1). Used when
   *  Settings::followMouse is on; call before each writeVideoFrame. */
  void setFollowTarget(double x, double y);

  /** Latest camera frame for the picture-in-picture bubble (BGRA). The
   *  bubble keeps showing it until the next one arrives. */
  void updatePipFrame(const uint8_t *pixelData, int stride, int srcWidth,
                      int srcHeight);

  /** 音声サンプルを追加する。 */
  void writeAudioSamples(const juce::AudioBuffer<float> &buffer,
                         double timestampSeconds);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FFmpegMuxer)
};
