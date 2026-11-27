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
  bool cameraBubble;     ///< camera bubble on (if a camera is picked); false turns a camera bubble off
  const char *goodFor = ""; ///< shown when you hover the preset
};

// Format ids (DawCastProcessor::FormatPreset): 1 = 16:9, 3 = 9:16, 4 = 1:1, 5 = 4:5
inline const std::array<Preset, 19> &presets() {
  static const std::array<Preset, 19> list{{
      {"16:9 Follow + every export",
       "16:9 Follow with mouse highlight; saves the full screen, camera, WAV, a trimmed copy and an MKV + MP4, all in one folder.",
       1, 1080, 1, 0.6, 1, true, true, kCodecH264, kSizeHigh, 60, 2, 1, true, true, 5.0, 0.0, kVisOff, kYouTube, 0, false,
       "When you're not sure how you'll edit it: one take gives you a zoomed version, the full screen, the camera, the audio and a crash-safe original."},
      {"TikTok / Reels beat clip",
       "9:16 Follow with mouse highlight and bars, H.265, kept clear of the apps' buttons.",
       3, 1080, 1, 0.6, 1, true, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisBars, kUniversal, 0, false,
       "A quick beat or sound clip for vertical apps; H.265 keeps files small at the same quality."},
      {"All 3 apps at once",
       "9:16 Follow; one finished file each for TikTok, Reels and Shorts.",
       3, 1080, 1, 0.6, 1, true, false, kCodecH264, kSizeHigh, 60, 0, 0, false, true, 0.0, 0.0, kVisBars, kAllApps, 0, false,
       "Posting the same clip everywhere: each app gets its own file with text kept clear of its buttons."},
      {"Instagram feed post (4:5)",
       "4:5 with a box you place (Focus); text kept inside the profile-grid crop.",
       5, 1080, 0, 0.7, 1, false, false, kCodecH264, kSizeHigh, 30, 0, 0, false, false, 0.0, 0.0, kVisWave, kIgPost, 0, false,
       "Feed posts, where 4:5 takes the most screen space and the grid crops to 3:4."},
      {"YouTube tutorial (full screen)",
       "16:9 whole screen (Fit) at 1440p with your camera bubble and a WAV.",
       1, 1440, 2, 1.0, 1, false, false, kCodecH264, kSizeHigh, 60, 0, 1, true, true, 0.0, 0.0, kVisOff, kYouTube, 0, true,
       "Long-form tutorials where you talk to camera while showing the whole DAW."},
      {"Long cook-up session",
       "16:9 Fit, H.265 Small at 30 fps in crash-safe MKV; trims the silence and saves FLAC. Preview freezes while recording.",
       1, 1080, 2, 1.0, 1, false, false, kCodecHEVC, kSizeSmall, 30, 1, 2, false, true, 5.0, 0.0, kVisOff, kYouTube, 1, false,
       "Recording a whole session in the background: small files, crash-safe, silence trimmed."},
      {"Plugin / sound design close-up",
       "9:16 tight, slow Follow with mouse highlight and the Ring visual.",
       3, 1080, 1, 0.42, 0, true, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisRing, kUniversal, 0, false,
       "Showing one synth or plugin up close; slow follow keeps it from feeling jumpy."},
      {"Mixing walkthrough + face cam",
       "16:9 whole screen with your camera bubble; camera also saved on its own, plus a WAV.",
       1, 1080, 2, 1.0, 1, false, false, kCodecH264, kSizeHigh, 60, 0, 1, true, true, 0.0, 0.0, kVisOff, kYouTube, 0, true,
       "Explaining mix moves on camera, with the camera saved separately to edit later."},
      {"Jam session (instant replay 60 s)",
       "9:16 Follow; tap record to start a 60 s replay buffer, tap again to keep the moment (+ MP3).",
       3, 1080, 1, 0.6, 1, true, false, kCodecHEVC, kSizeBalanced, 60, 0, 3, false, false, 0.0, 60.0, kVisBars, kUniversal, 0, false,
       "Jamming without recording everything: keep only the moments that worked."},
      {"Light mode (older Macs)",
       "9:16 Follow at 720p / 30 fps, Small files, no visual, preview off while recording: the lightest setup.",
       3, 720, 1, 0.6, 0, false, false, kCodecH264, kSizeSmall, 30, 0, 0, false, false, 0.0, 0.0, kVisOff, kUniversal, 2, false,
       "Older or busy Macs, or a heavy session: the lightest load on CPU and memory."},
      {"Edit-ready master (ProRes)",
       "16:9 whole screen at 1440p in ProRes with a WAV, in one folder: for editing in Final Cut / Resolve.",
       1, 1440, 2, 1.0, 1, false, false, kCodecProRes, kSizeMax, 60, 0, 1, false, true, 0.0, 0.0, kVisOff, kYouTube, 0, false,
       "Heavy editing in Final Cut, Resolve or Premiere: ProRes scrubs smoothly (big files, about 35x H.264)."},
      // ── v0.5.13: no camera ──
      {"Tutorial / bug report (max zoom + everything)",
       "16:9 1440p, very tight Follow (30%) with mouse highlight; saves the full screen too, WAV, a trimmed copy and MKV + MP4 at Max quality, in one folder.",
       1, 1440, 1, 0.30, 1, true, true, kCodecH264, kSizeMax, 60, 2, 1, false, true, 5.0, 0.0, kVisOff, kYouTube, 0, false,
       "Showing exactly where you click: menus, small knobs, a plugin bug. The zoomed file shows the detail, the full-screen file shows the context, Max keeps small text sharp, MKV survives a crash."},
      {"Beat breakdown 9:16 (Spectrogram)",
       "9:16 Follow at 50% with mouse highlight and a Spectrogram visual, H.265 High 60 fps.",
       3, 1080, 1, 0.50, 1, true, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisSpectro, kUniversal, 0, false,
       "Walking through a beat part by part for TikTok / Reels / Shorts; the spectrogram shows the low end and hats as they play."},
      {"Square loop clip 1:1 (Pulse)",
       "1:1 with a box you place (Focus), Pulse visual, H.264 High 30 fps, plus a 5 s trimmed copy.",
       4, 1080, 0, 0.60, 1, false, false, kCodecH264, kSizeHigh, 30, 0, 0, false, false, 5.0, 0.0, kVisPulse, kUniversal, 0, false,
       "A loop or groove posted to a feed, X or Discord where square fits everywhere. Move the box to the part of the DAW you want."},
      {"Arrangement tour 16:9 (whole screen)",
       "16:9 whole screen (Fit) at 1440p, Mirror visual, H.265 High 60 fps, WAV in one folder.",
       1, 1440, 2, 1.0, 1, false, false, kCodecHEVC, kSizeHigh, 60, 0, 1, false, true, 0.0, 0.0, kVisMirror, kYouTube, 0, false,
       "Playing a full arrangement on YouTube so viewers see every track and the timeline move."},
      {"Ferrofluid vibe clip 9:16",
       "9:16 slow Follow at 60% with the Ferrofluid visual, H.265 High 60 fps.",
       3, 1080, 1, 0.60, 0, false, false, kCodecHEVC, kSizeHigh, 60, 0, 0, false, false, 0.0, 0.0, kVisFerro, kUniversal, 0, false,
       "A moody preview of a track: gentle camera motion and the reactive blob doing the work."},
      {"Long live set (2 min replay, FLAC)",
       "9:16 Follow, H.265 Balanced; tap record to start a 2 min replay buffer, tap again to keep the moment, with FLAC. Preview freezes while buffering.",
       3, 1080, 1, 0.60, 1, true, false, kCodecHEVC, kSizeBalanced, 60, 0, 2, false, true, 0.0, 120.0, kVisBars, kUniversal, 1, false,
       "Jamming for an hour and only keeping the best 2 minutes, without filling your drive."},
      {"Mix review 16:9 (lossless audio)",
       "16:9 whole screen (Fit) at 1080p, H.264 High 30 fps, FLAC audio, in one folder.",
       1, 1080, 2, 1.0, 1, false, false, kCodecH264, kSizeHigh, 30, 0, 2, false, true, 0.0, 0.0, kVisOff, kYouTube, 0, false,
       "Sending a mix to a client or collaborator: the screen for notes and timestamps, a lossless FLAC for actually judging the mix."},
      {"Quick share (small file)",
       "16:9 Fit at 720p / 30 fps, H.265 Small, MP3 320. About 13 MB a minute.",
       1, 720, 2, 1.0, 1, false, false, kCodecHEVC, kSizeSmall, 30, 0, 3, false, false, 0.0, 0.0, kVisOff, kYouTube, 0, false,
       "Texting or Discord-ing a quick idea when upload limits matter more than quality."},
  }};
  return list;
}

} // namespace dawcast
