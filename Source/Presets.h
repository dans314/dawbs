#pragma once
// Presets.h — ready-made setups for common ways of recording a DAW.
#include "ExportOptions.h"
#include "QuickEdits.h"
#include "Recorder/Effects.h"
#include <array>

namespace dawcast {

struct Preset {
  const char *name;
  const char *about;     ///< one line, shown as the status after applying
  int format;            ///< DawCastProcessor format preset id
  int quality;           ///< 720 / 1080 / 1440 / 2160
  int framing;           ///< 0 Focus, 1 Follow, 2 Fit
  double zoom;           ///< Focus / Follow box size (1 = biggest)
  int followSpeed;       ///< 0 slow, 1 medium, 2 fast
  bool highlight, fullScreenFile;
  int codec, sizeMode, fps, container;
  int audio;             ///< 0 off, 1 WAV, 2 FLAC, 3 MP3
  bool cameraFile, folder;
  double trim, replay;
  int visStyle, platform, recPreview;
  bool cameraBubble;     ///< turn the camera bubble on (only if a camera is picked)
};

// Format ids (DawCastProcessor::FormatPreset): 1 = 16:9, 3 = 9:16, 4 = 1:1, 5 = 4:5
inline const std::array<Preset, 11> &presets() {
  static const std::array<Preset, 11> list{{
      {"16:9 Follow + every export",
       "16:9 Follow with mouse highlight; saves the full screen, camera, WAV, a trimmed copy and an MKV + MP4, all in one folder.",
       1, 1080, 1, 0.6, 1, true, true, kCodecH264, kSizeHigh, 60, 2, 1, true, true, 5.0, 0.0, kVisOff, kYouTube, 0, false},
      {"TikTok / Reels beat clip",
       "9:16 Follow with mouse highlight and bars, H.265, kept clear of the apps' buttons.",
       3, 1080, 1, 0.6, 1, true, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisBars, kUniversal, 0, false},
      {"All 3 apps at once",
       "9:16 Follow; one finished file each for TikTok, Reels and Shorts.",
       3, 1080, 1, 0.6, 1, true, false, kCodecH264, kSizeHigh, 60, 0, 0, false, true, 0.0, 0.0, kVisBars, kAllApps, 0, false},
      {"Instagram feed post (4:5)",
       "4:5 with a box you place (Focus); text kept inside the profile-grid crop.",
       5, 1080, 0, 0.7, 1, false, false, kCodecH264, kSizeHigh, 30, 0, 0, false, false, 0.0, 0.0, kVisWave, kIgPost, 0, false},
      {"YouTube tutorial (full screen)",
       "16:9 whole screen (Fit) at 1440p with your camera bubble and a WAV.",
       1, 1440, 2, 1.0, 1, false, false, kCodecH264, kSizeHigh, 60, 0, 1, true, true, 0.0, 0.0, kVisOff, kYouTube, 0, true},
      {"Long cook-up session",
       "16:9 Fit, H.265 Small at 30 fps in crash-safe MKV; trims the silence and saves FLAC. Preview freezes while recording.",
       1, 1080, 2, 1.0, 1, false, false, kCodecHEVC, kSizeSmall, 30, 1, 2, false, true, 5.0, 0.0, kVisOff, kYouTube, 1, false},
      {"Plugin / sound design close-up",
       "9:16 tight, slow Follow with mouse highlight and the Ring visual.",
       3, 1080, 1, 0.42, 0, true, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisRing, kUniversal, 0, false},
      {"Mixing walkthrough + face cam",
       "16:9 whole screen with your camera bubble; camera also saved on its own, plus a WAV.",
       1, 1080, 2, 1.0, 1, false, false, kCodecH264, kSizeHigh, 60, 0, 1, true, true, 0.0, 0.0, kVisOff, kYouTube, 0, true},
      {"Jam session (instant replay 60 s)",
       "9:16 Follow; tap record to start a 60 s replay buffer, tap again to keep the moment (+ MP3).",
       3, 1080, 1, 0.6, 1, true, false, kCodecHEVC, kSizeBalanced, 60, 0, 3, false, false, 0.0, 60.0, kVisBars, kUniversal, 0, false},
      {"Light mode (older Macs)",
       "9:16 Follow at 720p / 30 fps, Small files, no visual, preview off while recording: the lightest setup.",
       3, 720, 1, 0.6, 0, false, false, kCodecH264, kSizeSmall, 30, 0, 0, false, false, 0.0, 0.0, kVisOff, kUniversal, 2, false},
      {"Edit-ready master (ProRes)",
       "16:9 whole screen at 1440p in ProRes with a WAV, in one folder: for editing in Final Cut / Resolve.",
       1, 1440, 2, 1.0, 1, false, false, kCodecProRes, kSizeMax, 60, 0, 1, false, true, 0.0, 0.0, kVisOff, kYouTube, 0, false},
  }};
  return list;
}

} // namespace dawcast
