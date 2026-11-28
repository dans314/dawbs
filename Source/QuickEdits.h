#pragma once
// QuickEdits.h — the "quick edit" + export settings shared by plugin and recorder.

#include "ReactiveFx.h"
#include "SafeZones.h"
#include <juce_core/juce_core.h>

namespace dawcast {

/** Follow-mouse easing per 60 fps frame + dead zone, for slow / medium / fast. */
/** Follow speed -> easing per 1/60 s and dead zone (fraction of the half box).
 *  Settles (95 %) in about 0.75 s slow, 0.3 s medium, 0.15 s fast; applied per
 *  second of real time (see followEaseFor), not per frame. */
/** Follow speed (0 slow, 1 normal, 2 fast) → spring stiffness `omega` (rad/s:
 *  higher = faster; the frame settles in about 4.7 / omega s) and dead zone.
 *  v0.6.5: a critically damped spring (dawcast::followSpring) replaced the
 *  plain ease, so the frame speeds up and slows down smoothly instead of
 *  jumping into motion. */
inline void followParams(int speed, double &omega, double &deadZone) {
  omega = speed == 0 ? 5.0 : speed == 2 ? 13.0 : 8.5;
  deadZone = speed == 0 ? 0.16 : speed == 2 ? 0.05 : 0.09;
}

struct QuickEdits {
  // Visualizer
  int visStyle = 0;             ///< dawcast::VisStyle: 0 off, 1 bars, 2 wave, 3 pulse, 4 ferro, 5 ring, 6 mirror, 7 spectro, 8 scope, 9 terrain, 10 vinyl, 11 glow
  int visPosition = 0;          ///< 0 bottom, 1 middle, 2 top
  juce::uint32 visColour = 0xffa7d8d4;
  float visY = -1.0f;           ///< dragged vertical centre (fraction); < 0 = visPosition preset
  // Watermark
  juce::String watermarkText;   ///< e.g. "@yourname"
  juce::String watermarkLogo;   ///< path to a PNG/JPG
  int watermarkCorner = 3;      ///< 0 TL, 1 TR, 2 BL, 3 BR
  float watermarkOpacity = 0.8f;
  // Title card + fades
  juce::String titleText;
  double titleSeconds = 0.0;    ///< 0 = off
  double fadeSeconds = 0.0;     ///< fade in at start / out at stop
  // Automation
  double trimLeadSeconds = 0.0; ///< trim silence: 0 off, else seconds kept before sound returns
  double replaySeconds = 0.0;   ///< always 0: instant replay was removed (the recorder still understands it)
  bool followDaw = false;       ///< start / stop with the DAW transport
  int countdown = 0;            ///< seconds before recording starts (0 = instant)
  int followSpeed = 1;          ///< follow-mouse speed: 0 slow, 1 medium, 2 fast
  int codec = 0;                ///< dawcast::Codec: 0 H.264 MP4, 1 HEVC MP4, 2 ProRes MOV
  int sizeMode = 2;             ///< dawcast::SizeMode: 0 small .. 3 max
  int fps = 60;                 ///< 60 or 30
  bool fxWordPop = false;       ///< caption words appear one per hit
  bool exportFullScreen = true; ///< Follow mode: also save the whole screen (Fit) as its own file
  int recPreview = 0;           ///< live preview while recording: 0 live, 1 freeze, 2 off (saves CPU)
  bool groupFolder = true;      ///< a take with several files goes into its own folder
  float wmX = -1.0f, wmY = -1.0f; ///< dragged watermark centre (fractions; < 0 = corner)
  float cropL = 0, cropT = 0, cropR = 0, cropB = 0; ///< real crop: capture edges cut away (0..0.45)
  dawcast::ReactiveFx reactiveFx() const {
    dawcast::ReactiveFx f;
    f.wordPop = fxWordPop;
    return f;
  }
  int hotkeys = 1;              ///< global shortcuts: 0 off, 1 ⌃⌥R/P, 2 ⌘⌥R/P, 3 F13/F14
  // Export
  int platform = kUniversal;    ///< safe-area template, or kAllApps = one file per app
  juce::String fileName;        ///< custom file name; empty = "<session> <bpm>BPM - DAWBS"
  bool exportWav = false;       ///< also save the recorded audio (format: audioFormat)
  int audioFormat = 1;          ///< 1 WAV (24-bit), 2 FLAC (24-bit), 3 MP3 320 kbps
  int container = 0;            ///< 0 MP4, 1 MKV (crash-safe), 2 MKV + an MP4 copy
  bool layerSnap = false;       ///< dragged layers (bubble, text, visual, mark) snap to a grid
  bool cursorHighlight = false; ///< Follow: a ring around the mouse in the video
  bool exportCamera = false;    ///< also save the camera feed as its own video
  // Voice mic (recorded by the recorder app) + ducking of the master under it
  int micSource = 0;            ///< 0 off, 1 an audio input (micDevice / micChannel), 2 a DAW track (sidechain)
  juce::String micDevice;       ///< Core Audio input name
  int micChannel = -1;          ///< input on that device (0-based); -1 = its default inputs mixed
  int micDuck = 2;              ///< 0 off, 1 light (-6 dB), 2 medium (-12), 3 heavy (-18)
  float micGainDb = 0.0f;       ///< voice level, -24..+24 dB (RECORD > MIC > GAIN)
  // ── EXTRA tab ──
  bool clickRipples = false;    ///< a ring wherever you click
  int camBg = 0;                ///< camera background: 0 off, 1 blur, 2 remove, 3 replace
  juce::String camBgImage;      ///< replace: an image (empty = camBgColour)
  int camBgColour = 0;          ///< replace: index into the brand colours
  bool pipCutout = false;       ///< bubble shape: just you (needs camBg = remove)
  /** CAMERA BG > Replace colour as ARGB (same 8 colours as the swatch rows). */
  juce::uint32 camBgArgb() const {
    static const juce::uint32 p[8] = {0xffffffff, 0xff000000, 0xffa7d8d4, 0xff3b8893,
                                      0xffffd447, 0xffff6b5a, 0xffff8fc2, 0xffb7f171};
    return p[juce::jlimit(0, 7, camBgColour)];
  }
  juce::String brandKit;        ///< saved kit name; empty = none
  bool lowerThird = true, brandIntro = false, brandOutro = true; ///< used when a kit is picked
  bool keepMaster = false;      ///< EXTRA > COLLECT ALL: keep the full screen, camera, voice, mouse path to reframe later
  bool safeZones = true;        ///< EXTRA > SAFE ZONES: keep text / bubble / @handle clear of the app's UI (estimates)

  juce::var toVar() const {
    auto *o = new juce::DynamicObject(); // NOSONAR - owned by juce::var
    o->setProperty("visStyle", visStyle);
    o->setProperty("visPosition", visPosition);
    o->setProperty("visColour", juce::String::toHexString((juce::int64)visColour));
    o->setProperty("visY", visY);
    o->setProperty("watermarkText", watermarkText);
    o->setProperty("watermarkLogo", watermarkLogo);
    o->setProperty("watermarkCorner", watermarkCorner);
    o->setProperty("watermarkOpacity", watermarkOpacity);
    o->setProperty("titleText", titleText);
    o->setProperty("titleSeconds", titleSeconds);
    o->setProperty("fadeSeconds", fadeSeconds);
    o->setProperty("trimLeadSeconds", trimLeadSeconds);
    o->setProperty("replaySeconds", replaySeconds);
    o->setProperty("followDaw", followDaw);
    o->setProperty("countdown", countdown);
    o->setProperty("hotkeys", hotkeys);
    o->setProperty("followSpeed", followSpeed);
    o->setProperty("codec", codec);
    o->setProperty("sizeMode", sizeMode);
    o->setProperty("fps", fps);
    o->setProperty("fxWordPop", fxWordPop);
    o->setProperty("exportFullScreen", exportFullScreen);
    o->setProperty("recPreview", recPreview);
    o->setProperty("groupFolder", groupFolder);
    o->setProperty("wmX", wmX);
    o->setProperty("wmY", wmY);
    o->setProperty("cropL", cropL);
    o->setProperty("cropT", cropT);
    o->setProperty("cropR", cropR);
    o->setProperty("cropB", cropB);
    o->setProperty("platform", juce::String(platformKey(platform)));
    o->setProperty("fileName", fileName);
    o->setProperty("exportWav", exportWav);
    o->setProperty("audioFormat", audioFormat);
    o->setProperty("container", container);
    o->setProperty("layerSnap", layerSnap);
    o->setProperty("cursorHighlight", cursorHighlight);
    o->setProperty("exportCamera", exportCamera);
    o->setProperty("micSource", micSource);
    o->setProperty("micDevice", micDevice);
    o->setProperty("micChannel", micChannel);
    o->setProperty("micDuck", micDuck);
    o->setProperty("micGainDb", micGainDb);
    o->setProperty("clickRipples", clickRipples);
    o->setProperty("camBg", camBg);
    o->setProperty("camBgImage", camBgImage);
    o->setProperty("camBgColour", camBgColour);
    o->setProperty("pipCutout", pipCutout);
    o->setProperty("brandKit", brandKit);
    o->setProperty("lowerThird", lowerThird);
    o->setProperty("brandIntro", brandIntro);
    o->setProperty("brandOutro", brandOutro);
    o->setProperty("keepMaster", keepMaster);
    o->setProperty("safeZones", safeZones);
    return juce::var(o);
  }

  static QuickEdits fromVar(const juce::var &v) {
    QuickEdits q;
    if (!v.isObject())
      return q;
    auto i = [&](const char *k, int d) { return v.hasProperty(k) ? (int)v[k] : d; };
    auto d = [&](const char *k, double def) { return v.hasProperty(k) ? (double)v[k] : def; };
    auto b = [&](const char *k, bool def) { return v.hasProperty(k) ? (bool)v[k] : def; };
    auto s = [&](const char *k) { return v[k].toString(); };
    q.visStyle = juce::jlimit(0, 11, i("visStyle", 0)); // up to kVisGlow
    q.visPosition = juce::jlimit(0, 2, i("visPosition", 0));
    q.visY = (float)juce::jlimit(-1.0, 1.0, d("visY", -1.0));
    if (v.hasProperty("visColour"))
      q.visColour = (juce::uint32)s("visColour").getHexValue64();
    q.watermarkText = s("watermarkText");
    q.watermarkLogo = s("watermarkLogo");
    q.watermarkCorner = juce::jlimit(0, 3, i("watermarkCorner", 3));
    q.watermarkOpacity = (float)juce::jlimit(0.1, 1.0, d("watermarkOpacity", 0.8));
    q.titleText = s("titleText");
    q.titleSeconds = 0.0; // the title card was removed in v0.5.13 (old projects don't burn one in)
    q.fadeSeconds = 0.0; // fade in / out was removed (v0.5.12)
    q.trimLeadSeconds = juce::jlimit(0.0, 30.0, d("trimLeadSeconds", 0.0));
    q.replaySeconds = 0.0; // instant replay was removed (v0.5.14)
    q.followDaw = b("followDaw", false);
    q.countdown = juce::jlimit(0, 10, i("countdown", 0));
    q.hotkeys = juce::jlimit(0, 3, i("hotkeys", 1));
    q.followSpeed = juce::jlimit(0, 2, i("followSpeed", 1));
    q.codec = juce::jlimit(0, 2, i("codec", 0));
    q.sizeMode = juce::jlimit(0, 3, i("sizeMode", 2));
    q.fps = i("fps", 60) == 30 ? 30 : 60;
    q.fxWordPop = false; // word pop was removed from the Text page (v0.5.11)
    q.exportFullScreen = b("exportFullScreen", true);
    q.recPreview = juce::jlimit(0, 2, i("recPreview", 0));
    q.groupFolder = b("groupFolder", true);
    q.wmX = v.hasProperty("wmX") ? (float)(double)v["wmX"] : -1.0f;
    q.wmY = v.hasProperty("wmY") ? (float)(double)v["wmY"] : -1.0f;
    q.cropL = (float)juce::jlimit(0.0, 0.45, d("cropL", 0.0));
    q.cropT = (float)juce::jlimit(0.0, 0.45, d("cropT", 0.0));
    q.cropR = (float)juce::jlimit(0.0, 0.45, d("cropR", 0.0));
    q.cropB = (float)juce::jlimit(0.0, 0.45, d("cropB", 0.0));
    q.platform = platformFromString(s("platform").toStdString());
    q.fileName = s("fileName");
    q.exportWav = b("exportWav", false);
    q.audioFormat = juce::jlimit(1, 3, i("audioFormat", 1));
    q.container = juce::jlimit(0, 2, i("container", 0));
    q.layerSnap = b("layerSnap", false);
    q.cursorHighlight = b("cursorHighlight", false);
    q.exportCamera = b("exportCamera", false);
    q.micDevice = s("micDevice");
    q.micChannel = juce::jlimit(-1, 63, i("micChannel", -1));
    q.micSource = juce::jlimit(0, 2, i("micSource", q.micDevice.isNotEmpty() ? 1 : 0));
    q.micDuck = juce::jlimit(0, 3, i("micDuck", 2));
    q.micGainDb = (float)juce::jlimit(-24.0, 24.0, d("micGainDb", 0.0));
    q.clickRipples = b("clickRipples", false);
    q.camBg = juce::jlimit(0, 3, i("camBg", 0));
    q.camBgImage = s("camBgImage");
    q.camBgColour = juce::jlimit(0, 7, i("camBgColour", 0));
    q.pipCutout = b("pipCutout", false);
    q.brandKit = s("brandKit");
    q.lowerThird = b("lowerThird", true);
    q.brandIntro = b("brandIntro", false);
    q.brandOutro = b("brandOutro", true);
    q.keepMaster = b("keepMaster", false);
    q.safeZones = b("safeZones", true);
    return q;
  }
};

} // namespace dawcast
