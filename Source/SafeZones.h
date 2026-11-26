#pragma once
// SafeZones.h — where TikTok / Instagram Reels / YouTube Shorts draw their own
// UI over a 9:16 video (profile + follow at the top, caption / sound / channel
// info at the bottom, like-comment-share buttons on the right).
//
// Text, watermark and the overlay bubble are kept inside the safe area so
// nothing important ends up under the app's buttons once it's uploaded.
// Numbers are fractions of a 1080 x 1920 frame:
//   TikTok  108 px top, 320 px bottom, 60 px left, 120 px right
//   Reels   14% top, 35% bottom, 6% each side      (Meta's Reels guide)
//   Shorts  15% top, 35% bottom, 4% left, 18% right
//   Universal = the strictest edge of all three, so one file works everywhere.
// Pure C++ (no JUCE) so the recorder, the previews and the tests share it.

#include <string>

namespace dawcast {

enum Platform { kUniversal = 0, kTikTok = 1, kReels = 2, kShorts = 3, kAllApps = 4 };

struct SafeZone {
  double top = 0.0, bottom = 0.0, left = 0.0, right = 0.0; ///< fractions of H / W
  bool active() const noexcept { return top > 0.0 || bottom > 0.0 || left > 0.0 || right > 0.0; }
};

/** 9:16-style formats are the only ones the apps cover with UI. */
inline bool isTallFormat(int w, int h) noexcept { return h > w * 3 / 2; }

inline SafeZone safeZoneFor(int platform, int w, int h) noexcept {
  if (!isTallFormat(w, h))
    return {};
  switch (platform) {
  case kTikTok:
    return {108.0 / 1920.0, 320.0 / 1920.0, 60.0 / 1080.0, 120.0 / 1080.0};
  case kReels:
    return {0.14, 0.35, 0.06, 0.06};
  case kShorts:
    return {0.15, 0.35, 0.04, 0.18};
  default: // universal (and "all apps" master): strictest edges of the three
    return {0.15, 0.35, 0.06, 0.18};
  }
}

inline int platformFromString(const std::string &s) noexcept {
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
  default: return "universal";
  }
}

/** File name suffix for per-app exports. */
inline const char *platformLabel(int p) noexcept {
  switch (p) {
  case kTikTok: return "TIKTOK";
  case kReels: return "REELS";
  case kShorts: return "SHORTS";
  default: return "UNIVERSAL";
  }
}

} // namespace dawcast
