#pragma once
// Export codec / file-size presets shared by the plug-in UI and the recorder.
#include <algorithm>
#include <cmath>

namespace dawcast {

enum Codec { kCodecH264 = 0, kCodecHEVC = 1, kCodecProRes = 2 };
/** File size: 0 Small, 1 Balanced, 2 High (default), 3 Max. */
enum SizeMode { kSizeSmall = 0, kSizeBalanced = 1, kSizeHigh = 2, kSizeMax = 3 };

/** Video bits per pixel per frame for H.264 (HEVC needs ~35% less for the same look). */
inline double bitsPerPixel(int size) {
  static const double bpp[] = {0.035, 0.06, 0.10, 0.18};
  return bpp[std::clamp(size, 0, 3)];
}

/** Target video bitrate in bits/s. */
inline double videoBitrate(int codec, int size, int w, int h, int fps) {
  double bps = (double)w * h * fps * bitsPerPixel(size);
  if (codec == kCodecHEVC)
    bps *= 0.65;
  const double lo = size == kSizeSmall ? 1.5e6 : size == kSizeBalanced ? 2.5e6 : 4.0e6;
  return std::clamp(bps, lo, 100.0e6);
}

inline int audioBitrate(int size) {
  static const int kbps[] = {192000, 256000, 256000, 320000};
  return kbps[std::clamp(size, 0, 3)];
}

/** Rough MB per minute (for the UI hint). ProRes 422 HQ ~ 3.5 bits/px/frame (440 Mbps at 1080p60). */
inline double megabytesPerMinute(int codec, int size, int w, int h, int fps) {
  const double v = codec == kCodecProRes ? (double)w * h * fps * 3.5
                                         : videoBitrate(codec, size, w, h, fps);
  return (v + (codec == kCodecProRes ? 2304000.0 : audioBitrate(size))) * 60.0 / 8.0 / 1.0e6;
}

/** Per-frame easing tuned at 60 fps -> the same speed at another frame rate. */
inline double easeForFps(double ease60, int fps) {
  return 1.0 - std::pow(1.0 - ease60, 60.0 / std::max(1, fps));
}

} // namespace dawcast
