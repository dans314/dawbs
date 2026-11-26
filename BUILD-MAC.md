# Building this fork on your Mac (personal use)

This is a personal fork of [DawCast](https://github.com/auditive-tokyo/DawCast) (GPLv3) with:

- **Formats** 9:16, 4:5, 1:1, 16:9 at **720p / 1080p / 2K / 4K**, 60 fps, H.264 (bitrate scaled to size) or ProRes
- **Live preview** of the source with a focus box: **Focus** (you place it), **Follow** (glides after your mouse), or **Fit** (whole source with bars)
- **Sources**: whole screen, the DAW's windows, **any single window**, or a **camera / capture device**
- **Camera bubble** (picture-in-picture): circle or rounded, any corner, S/M/L, kept clear of TikTok/Reels UI
- **Captions** with 10 fonts and a **Style** panel: size, bold/italic/caps, colour, alignment, letter & line spacing, background box (colour, opacity, rounding), outline, drop shadow, position
- Level meter, clear error messages, logs in `~/Library/Logs/DawCast`
- UI: haint blue, laid out like a hardware panel (Goodhertz-inspired)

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
