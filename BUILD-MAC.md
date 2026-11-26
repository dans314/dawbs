# Building this fork on your Mac (personal use)

This is a fork of [DawCast](https://github.com/auditive-tokyo/DawCast) (GPLv3) with:

- **Social format presets**: 16:9 HD, 16:9 4K, 9:16 (TikTok / Reels / Shorts, 1080×1920), 1:1 (1080×1080), 4:5 (Instagram feed, 1080×1350)
- **Framing**: *Fill* crops the centre of the capture to fill the frame; *Fit* shows the whole capture with black bars
- **Text overlay editor**: type a title or caption in the plugin; it's burned into the video with a dark backing box, placed Top / Center / Bottom so it stays clear of TikTok / Reels UI
- Capture modes from upstream: Full Screen, DAW Window, Custom Region, at 60 fps
- **New UI** inspired by Instagram Edits: black canvas, gradient record ring, aspect-ratio format tiles, pill toggles, and a live frame preview showing crop, caption position and the Reels / TikTok button zones

## 1. One-time setup

```bash
xcode-select --install          # if you don't have Xcode command-line tools
brew install cmake ffmpeg       # FFmpeg 7.1 or newer is required
```

You also need full **Xcode** (from the App Store), because the build uses the Xcode generator.

**Signing certificate (needed once).** `make install` signs the recorder with a self-signed cert called **"DawCast Dev"**. macOS uses it to remember your Screen Recording permission between rebuilds.

1. Open **Keychain Access**, then choose **Keychain Access → Certificate Assistant → Create a Certificate…**
2. Name: `DawCast Dev`, Identity Type: *Self Signed Root*, Certificate Type: *Code Signing*, then click **Create**.

## 2. Build and install

From the repo folder:

```bash
mkdir -p build && cd build
cmake .. -G Xcode               # downloads JUCE 8.0.15 automatically on first run
cd ..
make build
make install                    # asks for your password (installs to /Library/Audio/Plug-Ins)
```

If you already have JUCE checked out, pass `-DJUCE_PATH=/path/to/JUCE` to the cmake step.

Rescan plugins in your DAW, then put **DawCast** on the **master channel**.

## 3. First recording

1. Open the plugin window and pick a format (e.g. *9:16 TikTok / Reels / Shorts*) and *Fill frame*.
2. Optionally type a caption in **Text overlay**, then choose position and size.
3. Press **● REC**. The first time, macOS asks for **Screen Recording** permission for *DawCastRecorder*. Allow it in System Settings → Privacy & Security, then press REC again.
4. Press **■ STOP**. The file lands in the folder you picked (default `~/Movies/DawCast`).

## Tips

- **Fill + DAW Window** on a 16:9 screen keeps the middle ~1/3 of the window in 9:16. Use **Custom Region** to choose exactly which part (for example the piano roll or a plugin UI) fills the vertical frame.
- **Fit** shows everything, but small, with bars. It's good for full-mixer shots in 1:1 or 4:5.
- Overlay text is captured when you press REC; edits made while recording apply to the next take.
- If typing in the text box triggers DAW shortcuts instead, click into the box first. If your DAW still grabs the keys, paste the text in with ⌘V.
- H.264 MP4 is what TikTok / Instagram want. Use ProRes only if you plan to edit afterwards.
