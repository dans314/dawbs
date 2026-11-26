# DawBS — building on your Mac (personal use)

DawBS (a nod to OBS) is a personal fork of [DawCast](https://github.com/auditive-tokyo/DawCast) (GPLv3). It records your DAW's screen and master audio straight into social-ready clips:

- **Formats:** 9:16, 4:5, 1:1 and 16:9 at **720p / 1080p / 2K / 4K**, 60 fps
  - H.264 (bitrate scaled to size) or ProRes
- **Sources:** your DAW's windows (the default), the whole screen, any single window, or a camera
- **Framing:**
  - Focus box you can drag, with **X / Y crop sliders**
  - Follow-the-mouse
  - Fit
- **Recording controls:** **count-in** (Instant / 3 / 5 / 10 s), **pause and resume**, start and stop with the DAW
- **Overlay bubble:** camera, an **image**, or a looping **video file**
  - Circle or box, any corner, S / M / L
- **Text and layers:**
  - Captions with 10 fonts and a full style panel
  - Title card, fades, beat-synced visualizer, @handle / logo watermark
- **App templates:** TikTok, Instagram Reels and YouTube Shorts safe areas
  - Text, watermark and bubble never sit under the app's buttons
  - Or **All 3**: one finished file per app from a single take
- **Files:**
  - Named `<session> <BPM>BPM - DAWBS` automatically, or your own name
  - Optional **24-bit WAV** of the clip's audio
- **Extras:**
  - Instant replay (save the last 30 / 60 s)
  - **Trim silence**: a second copy with silent stretches cut out, keeping a 2 / 5 / 10 s lead-in
- **Window:** scalable, plus a pop-out big preview window
- **Logs:** `~/Library/Logs/DawBS`

## 1. One-time setup

```bash
xcode-select --install          # if you don't have Xcode command-line tools
brew install cmake ffmpeg       # FFmpeg 7.1 or newer is required
```

The command-line tools are enough. Easiest path: double-click **Build DawBS.command** in `Mementos/DawBS`. It creates a "DawBS Dev" signing certificate once, so your Screen Recording permission sticks between builds.

**Signing certificate (needed once).** The build script signs the recorder with a self-signed cert called **"DawBS Dev"** (it creates it for you). macOS uses it to remember your Screen Recording permission between rebuilds.

1. Open **Keychain Access**, then choose **Keychain Access → Certificate Assistant → Create a Certificate…**
2. Name: `DawBS Dev`, Identity Type: *Self Signed Root*, Certificate Type: *Code Signing*, then click **Create**.

## 2. Build and install

From the repo folder:

```bash
mkdir -p build && cd build
cmake .. -G "Unix Makefiles"    # downloads JUCE 8.0.15 automatically on first run
cd ..
make build
make install                    # asks for your password (installs to /Library/Audio/Plug-Ins)
```

If you already have JUCE checked out, pass `-DJUCE_PATH=/path/to/JUCE` to the cmake step.

Rescan plugins in your DAW, then put **DawBS** on the **master channel**.

## 3. First recording

1. Open the plugin window. On the **RECORD** tab pick a format, a quality and the framing.
2. Optionally set up layers on the **LAYERS** tab and add a caption or title on the **TEXT** tab.
3. Press the big record button. The first time, macOS asks for **Screen Recording** permission for *DawBSRecorder*. Allow it in System Settings → Privacy & Security, then press REC again.
4. Press it again to stop. The file lands in the folder you picked (default `~/Movies/DawBS`).

## Tips

- **Fill + DAW Window** on a 16:9 screen keeps the middle ~1/3 of the window in 9:16. Use **Focus** and drag the box to choose exactly which part (for example the piano roll or a plugin UI) fills the vertical frame.
- **Fit** shows everything, but small, with bars. It's good for full-mixer shots in 1:1 or 4:5.
- Overlay text is captured when you press REC; edits made while recording apply to the next take.
- If typing in the text box triggers DAW shortcuts instead, click into the box first. If your DAW still grabs the keys, paste the text in with ⌘V.
- H.264 MP4 is what TikTok / Instagram want. Use ProRes only if you plan to edit afterwards.
