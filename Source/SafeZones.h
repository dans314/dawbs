#pragma once
// SafeZones.h — where TikTok / Instagram Reels / YouTube Shorts draw their own
// UI over a 9:16 video (profile + follow at the top, caption / sound / channel
// info at the bottom, like-comment-share buttons on the right).
//
// Text, watermark and the overlay bubble are kept inside the safe area so
// nothing important ends up under the app's buttons once it's uploaded.
// Numbers are fractions of a 1080 x 1920 frame. The sides are the same on
// both edges; the like / comment / share buttons are a separate "rail" down
// the right edge that only starts part-way down (v0.6.1: before, the whole
// right edge got the rail's margin, which put the guide off centre).
//   TikTok  108 px top, 320 px bottom, 60 px sides, rail 140 px from 44 % down
//   Reels   14% top, 35% bottom, 6% sides (Meta's Reels guide), rail 13% from 52% down
//   Shorts  15% top, 35% bottom, 48 px sides, rail 192 px from 45% down
//   Universal = the strictest edge of all three, so one file works everywhere.
//   Instagram post: the profile grid previews a centred 3:4 crop.
//   Instagram Story: ~250 px top and bottom (profile / progress, reply bar).
// Pure C++ (no JUCE) so the recorder, the previews and the tests share it.

#include <algorithm>
#include <string>

namespace dawcast {

/** Where the clip is going (decides format + the areas the app covers). */
enum Platform {
  kUniversal = 0, ///< any vertical app: strictest of TikTok / Reels / Shorts
  kTikTok = 1,
  kReels = 2,
  kShorts = 3,
  kAllApps = 4,   ///< one file each for TikTok, Reels, Shorts
  kIgPost = 5,    ///< Instagram feed post (4:5); profile grid shows a centred 3:4
  kIgStory = 6,   ///< Instagram Story (9:16); top + bottom bars
  kYouTube = 7,   ///< regular YouTube video (16:9); no overlay
  kNumPlatforms = 8
};

/** Output shape each placement wants: 0 = 9:16, 1 = 4:5, 2 = 16:9. */
inline int platformShape(int p) noexcept {
  return p == kIgPost ? 1 : p == kYouTube ? 2 : 0;
}

struct SafeZone {
  double top = 0.0, bottom = 0.0, left = 0.0, right = 0.0; ///< fractions of H / W
  /** The app's button rail on the right: `rail` wide (fraction of W), from
   *  `railTop` (fraction of H) down to the bottom. 0 = none. */
  double rail = 0.0, railTop = 1.0;
  bool active() const noexcept { return top > 0.0 || bottom > 0.0 || left > 0.0 || right > 0.0; }
  /** Right margin for something spanning y0..y1 (fractions of H). */
  double rightFor(double y0, double y1) const noexcept {
    (void)y0;
    return y1 > railTop ? std::max(right, rail) : right;
  }
};

/** 9:16-style formats are the only ones the apps cover with UI. */
inline bool isTallFormat(int w, int h) noexcept { return h > w * 3 / 2; }

inline SafeZone safeZoneFor(int platform, int w, int h) noexcept {
  if (w <= 0 || h <= 0)
    return {};
  if (platform == kYouTube)
    return {};
  if (platform == kIgPost) {
    // The profile grid shows a centred 3:4 crop of the post: keep text and
    // the bubble inside it (4:5 loses ~34 px a side, 1:1 ~135 px).
    const double side = std::max(0.0, (w - h * 0.75) * 0.5) / w;
    return {0.0, 0.0, side, side};
  }
  if (!isTallFormat(w, h))
    return {};
  if (platform == kIgStory) // ~250 px top (profile, progress bar) and bottom (reply bar)
    return {250.0 / 1920.0, 250.0 / 1920.0, 0.06, 0.06};
  switch (platform) {
  case kTikTok:
    return {108.0 / 1920.0, 320.0 / 1920.0, 60.0 / 1080.0, 60.0 / 1080.0, 140.0 / 1080.0, 0.44};
  case kReels:
    return {0.14, 0.35, 0.06, 0.06, 0.13, 0.52};
  case kShorts:
    return {0.15, 0.35, 48.0 / 1080.0, 48.0 / 1080.0, 192.0 / 1080.0, 0.45};
  default: // universal (and "all apps" master): strictest edges of the three
    return {0.15, 0.35, 0.06, 0.06, 192.0 / 1080.0, 0.44};
  }
}

inline int platformFromString(const std::string &s) noexcept {
  if (s == "igpost") return kIgPost;
  if (s == "igstory") return kIgStory;
  if (s == "youtube") return kYouTube;
  if (s == "tiktok") return kTikTok;
  if (s == "reels") return kReels;
  if (s == "shorts") return kShorts;
  if (s == "all") return kAllApps;
  return kUniversal;
}

inline const char *platformKey(int p) noexcept {
  switch (p) {
  case kTikTok: return "tiktok";
  case kReels: return "reels";
  case kShorts: return "shorts";
  case kAllApps: return "all";
  case kIgPost: return "igpost";
  case kIgStory: return "igstory";
  case kYouTube: return "youtube";
  default: return "universal";
  }
}

/** File name suffix for per-app exports. */
inline const char *platformLabel(int p) noexcept {
  switch (p) {
  case kTikTok: return "TIKTOK";
  case kReels: return "REELS";
  case kShorts: return "SHORTS";
  case kIgPost: return "IG POST";
  case kIgStory: return "IG STORY";
  case kYouTube: return "YOUTUBE";
  default: return "UNIVERSAL";
  }
}

/**
 * Camera-bubble zone. Text has to clear every line of an app's caption, but
 * a face can sit beside a short caption, so in a bottom corner the bubble
 * only has to clear the bottom bar and the first caption lines:
 *   TikTok ~320 px, Reels ~340 px (Meta's organic 20%), Shorts ~390 px,
 *   Story 250 px. Top and sides stay as for text (the right button rail).
 */
inline SafeZone bubbleZoneFor(int platform, int w, int h) noexcept {
  if (platform == kAllApps)
    platform = kUniversal;
  SafeZone z = safeZoneFor(platform, w, h);
  if (!z.active() || !isTallFormat(w, h))
    return z;
  const double cap = platform == kTikTok    ? 320.0 / 1920.0
                     : platform == kReels   ? 0.18
                     : platform == kIgStory ? 250.0 / 1920.0
                                            : 0.20; // Shorts, any app
  z.bottom = std::min(z.bottom, cap);
  return z;
}

} // namespace dawcast
