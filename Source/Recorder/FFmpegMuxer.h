#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <memory>

#include "Compositor.h"
#include "Effects.h"
#include <functional>
#include <vector>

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
    bool useHevc = false;   ///< H.265 in MP4 (ignored with ProRes): ~35% smaller
    double videoBitrate = 0.0; ///< bits/s, 0 = 0.1 bit/pixel/frame
    int audioBitrate = 256000;

    // ── Social-format output ──────────────────────────────────
    /** How a capture with a different aspect ratio is placed on the
     *  width x height canvas (Fit = letterbox, Fill = centre crop). */
    dawcast::Framing framing = dawcast::Framing::Fit;
    /** Real crop: edges of the capture cut away before framing. */
    dawcast::SourceCrop sourceCrop;
    /** Fill only: the user's focus box (centre + zoom) on the capture. */
    dawcast::CropBox crop;
    /** Fill only: move the focus box after the mouse (see setFollowTarget). */
    bool followMouse = false;
    bool cursorHighlight = false; ///< Follow: a ring around the mouse
    bool clickRipples = false;    ///< EXTRA > CLICKS: a ring where you click (see noteClick)
    double followOmega = 8.5, followDeadZone = 0.09; ///< spring speed + dead zone (see dawcast::followParams)
    /** Optional full-canvas overlay (caption text), burned into every frame.
     *  Must be width x height; ignored otherwise. */
    std::shared_ptr<const dawcast::Overlay> overlay;
    /** Overlay feed (camera / window / screen): bubble or split layout. */
    dawcast::PipSettings pip;

    /** Per-frame hook for audio-reactive layers (visualizer):
     *  draws into the BGRA canvas for the frame at host time `t`. */
    std::function<void(uint8_t *canvas, int stride, int w, int h, double t)> frameEffects;

    /** Audio-reactive extras: `reactive` reports the music at a frame's
     *  host time (kick / drop / bass / hit count). */
    std::function<dawcast::ReactiveFrame(double hostSeconds)> reactive;
    dawcast::ReactiveFx fx;
    /** Word pop: [k] = the caption with its first k+1 words (band overlays);
     *  `overlay` then carries only the watermark. */
    std::vector<std::shared_ptr<const dawcast::Overlay>> wordOverlays;

    /** EXTRA > BRAND KIT. `brandLayer` draws over each frame (lower third) at
     *  `takeSeconds` into the take. `introCard` / `endCard` draw a full card at
     *  `t` seconds into it: the intro plays before the take (silent), the end
     *  card after it (silent). */
    std::function<void(uint8_t *canvas, int stride, int w, int h, double takeSeconds)> brandLayer;
    std::function<void(uint8_t *canvas, int stride, int w, int h, double t)> introCard, endCard;
    double introSeconds = 0.0, endSeconds = 0.0;

    /** Full-canvas title card shown for the first `titleSeconds`. */
    std::shared_ptr<const dawcast::Overlay> titleOverlay;
    double titleSeconds = 0.0;
    double fadeInSeconds = 0.0; ///< video + audio fade in at the start

    /** Replay buffer: output is split with rotateOutput(); every segment
     *  keeps the take's absolute timestamps. */
    bool segmented = false;
    /** Called with the exact audio written to the file (after fades, with
     *  paused stretches removed): WAV export + replay audio buffer. */
    std::function<void(const juce::AudioBuffer<float> &, double takeHostSeconds)> audioTap;
    /** Tests only: force a specific FFmpeg video encoder by name. */
    juce::String testVideoEncoder;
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
  /** `pixelsPerPoint`: capture pixels per screen point (sizes the mouse highlight). */
  void setFollowTarget(double x, double y, double pixelsPerPoint = 0.0);
  /** A mouse click at host time `hostSeconds`, where the cursor is now (see
   *  setFollowTarget): drawn as a ripple when Settings::clickRipples is on. */
  void noteClick(double hostSeconds);
  /** Follow: the frame is still gliding toward the mouse (needs frames). */
  bool isFollowMoving() const noexcept;

  /** Replay buffer: finish the current file and continue into `nextFile`
   *  without restarting the encoders (next video frame is a keyframe). */
  bool rotateOutput(const juce::File &nextFile);

  /** Pause / resume at host time: everything captured in between is left
   *  out and later timestamps close the gap, so the file plays straight. */
  void pause(double hostSeconds);
  void resume(double hostSeconds);
  bool isPaused() const noexcept;
  /** Seconds of pause before host time `t` (and whether t is inside one). */
  double pausedBefore(double t, bool &insidePause) const;

  /** Fade video + audio to black/silence from host time `hostSeconds`. */
  void beginFadeOut(double hostSeconds, double durationSeconds);

  /** RMS loudness per 0.5 s of the last closed take (for best-part clips). */
  std::vector<float> getLastEnergyLog() const;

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
