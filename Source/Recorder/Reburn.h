#pragma once
// Reburn — per-app exports from one clean recording.
//
// With "one file per app" the recorder captures a master without text, then
// this pass decodes it once and writes one finished file per app in
// parallel (TikTok / Reels / Shorts), each with its caption, title card and
// watermark placed inside that app's safe area. Audio is copied untouched.

#include "Compositor.h"
#include <functional>
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace Reburn {

struct Variant {
  juce::File output;
  std::shared_ptr<const dawcast::Overlay> overlay;      ///< caption + watermark
  std::shared_ptr<const dawcast::Overlay> titleOverlay; ///< opening title card
  double titleSeconds = 0.0;
  double fadeInSeconds = 0.0, fadeOutSeconds = 0.0; ///< text fades with the video
};

/**
 * Writes every variant from `master`. `encoderName` empty = VideoToolbox
 * H.264, "hevc" = VideoToolbox HEVC (then libx265) (falls back to any H.264 encoder, then MPEG-4). `progress` gets
 * 0..1 now and then. Returns false if the master can't be read or no
 * variant could be written (failed variants are deleted).
 */
bool burnVariants(const juce::File &master, const std::vector<Variant> &variants,
                  const juce::String &encoderName = {},
                  const std::function<void(float)> &progress = {},
                  double videoBitrate = 0.0 /* bits/s, 0 = 0.1 bit/pixel/frame */);

} // namespace Reburn
