<p align="center"><img src="docs/images/camera-logo-dark.png" width="140" alt=""></p>

# DawBS

**Record your DAW. Post the clip.**

DawBS is a free macOS plug-in (VST3 / AU / CLAP) for your master channel. Press record and it captures your DAW's screen and master audio straight into a finished clip for TikTok, Instagram Reels and posts, YouTube Shorts or YouTube, with the sound sample for sample. You don't need a screen recorder, a virtual audio device or any routing.

**Website:** https://dans314.github.io/dawbs/ · **Manual:** [MANUAL.md](MANUAL.md) / [PDF](docs/DawBS-Manual.pdf) · **Build:** [BUILD-MAC.md](BUILD-MAC.md)

![The DawBS window](docs/images/window.jpg)

## Features

- **Formats:** 9:16, 4:5, 1:1, 16:9 or any size you type or draw, from 720p to 4K, at 60 or 30 fps. Text, the watermark and the camera bubble stay clear of each app's buttons. "All 3" makes one file each for TikTok, Reels and Shorts.
- **Framing:** a Focus box you place, Follow (the frame glides after your mouse, with an optional mouse highlight and a full-screen second file), or Fit. There's also a crop on all four edges.
- **Sources:** the whole screen (the default), your DAW's windows, one window, or a camera.
- **Layers:**
  - A camera, image or looping-video bubble.
  - Seven audio-reactive visuals (Bars, Mirror, Wave, Pulse, Ring, Ferrofluid, Spectrogram).
  - Captions in 10 fonts with a full style panel.
  - An @handle or logo watermark, with saved marks.
  - You drag layers on the output preview, with snap to grid.
- **Voice:** your vocal track from the DAW (through DawBS's sidechain input) or any audio-interface input, mixed over the track with sidechain ducking (the master dips while you talk).
- **Export:**
  - H.265, H.264 or ProRes.
  - MP4, crash-safe MKV, or MKV + MP4.
  - Sizes from Small to Max, with a MB-per-minute estimate.
  - Audio as WAV, FLAC or MP3 320.
  - A silence-trimmed copy and one folder per take.
  - Files named after your project and BPM.
- **Workflow:**
  - 17 presets, each with a hover breakdown.
  - Undo and redo from your DAW.
  - Count-in, DAW sync and global shortcuts.
  - Pause and resume.
  - 10 skins, light and dark (Haint Blue by default, and DawBS remembers your choice).

## Quick start

```bash
xcode-select --install
brew install cmake ffmpeg     # FFmpeg 7.1+
```

1. Double-click **`mac/Build DawBS.command`**, or follow [BUILD-MAC.md](BUILD-MAC.md).
2. Rescan plug-ins and put **DawBS** last on your **master** channel.
3. Pick a preset (footer → PRESETS ▾) and press record. Allow Screen Recording for *DawBSRecorder* the first time.

Requires macOS 12.3+ on Apple Silicon.

## For contributors

- [PROJECT_LOG.md](PROJECT_LOG.md): architecture, history and how everything is tested. Start here.
- [TESTING.md](TESTING.md): what to check in each version.
- [Tests/README.md](Tests/README.md): the test programs.

## Built on

DawBS started as a fork of **[DawCast](https://github.com/auditive-tokyo/DawCast)** by auditive-tokyo, a GPL v3 plug-in that records a DAW's master audio and screen from inside the DAW. DawCast contributed the foundation:

- the two-process design (plug-in plus a separate recorder app);
- the shared-memory audio link;
- ScreenCaptureKit capture;
- the FFmpeg / VideoToolbox muxer.

DawBS adds everything for posting:
- social formats and app safe areas;
- Focus / Follow / Fit framing;
- layers (bubble, visuals, captions, watermark);
- export options, presets and undo;
- the redesigned interface.

It's also built with [JUCE](https://juce.com), [FFmpeg](https://ffmpeg.org) and [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions). Some internal names (such as the CMake targets `DawCastPlugin` / `DawCastRecorder`) still carry the original name.

## Licence

GNU GPL v3, the same as DawCast. Made by Otis Kanno.
