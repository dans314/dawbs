# DawBS Manual

**Version 0.6.5** · macOS 12.3+ on Apple Silicon · VST3 / AU / CLAP

DawBS records your DAW's screen, master audio and (if you want) your voice straight into clips that are ready to post: TikTok, Instagram Reels and posts, YouTube Shorts and regular YouTube. Put it on your master channel, press record, and you get a finished video, with no screen recorder, virtual audio device or routing.

It's a free, open-source fork of [DawCast](https://github.com/auditive-tokyo/DawCast) (GPL v3).

---

## Contents

1. [How it works](#1-how-it-works)
2. [Install](#2-install)
3. [Your first clip in one minute](#3-your-first-clip-in-one-minute)
4. [The window](#4-the-window)
5. [RECORD page](#5-record-page)
6. [LAYERS page](#6-layers-page)
7. [EXPORT page](#7-export-page)
8. [EXTRA page](#8-extra-page)
9. [Presets](#9-presets)
10. [Undo and redo](#10-undo-and-redo)
11. [Saved marks](#11-saved-marks)
12. [Shortcuts and starting with the DAW](#12-shortcuts-and-starting-with-the-daw)
13. [Files: names, folders, types and sizes](#13-files-names-folders-types-and-sizes)
14. [Keeping it light](#14-keeping-it-light)
15. [Troubleshooting](#15-troubleshooting)
16. [Credits and licence](#16-credits-and-licence)

---

## 1. How it works

DawBS comes in two parts:

- **The plug-in** sits on your master channel. It hears exactly what your DAW plays, and its window is where you set everything up.
- **DawBSRecorder** is a small helper app that the plug-in starts for you. It captures the screen with Apple's ScreenCaptureKit, adds the layers (camera bubble, visualizer, text, watermark), and encodes the video with your Mac's hardware encoder.

Because recording happens in a separate app, a problem while recording can't crash your DAW. The audio passes between the two through shared memory, sample for sample, so the sound in the video is exactly your master output.

Your DAW's own output is never changed. GAIN and LIMIT only affect the recording.

## 2. Install

DawBS is built from source on your Mac.

**One-time setup**

```bash
xcode-select --install       # Apple's command-line tools
brew install cmake ffmpeg    # FFmpeg 7.1 or newer
```

**Build:**
- Double-click **`mac/Build DawBS.command`** in the source folder. It builds the plug-in and recorder and installs them into `/Library/Audio/Plug-Ins`; it asks for your password.
- The first time, it creates a "DawBS Dev" signing certificate so macOS remembers your Screen Recording permission between builds.
- To build by hand instead, see `BUILD-MAC.md`.

**Then:**

1. Rescan plug-ins in your DAW.
2. Put **DawBS** on the **master channel**, as the last plug-in.
3. Open its window. The footer should read **v0.6.5** and the dot on the right turns to **READY** once the recorder is running.
4. The first time you record, macOS asks for **Screen Recording** permission for *DawBSRecorder*. Allow it in System Settings → Privacy & Security → Screen Recording, then press record again.

## 3. Your first clip in one minute

1. **PRESETS ▾** (footer) → hover the list to read what each preset does, then click one. "TikTok / Reels beat clip" is a good start.
2. Look at the **LIVE PREVIEW** (top left). Drag the box over the part of the screen you want, and scroll to zoom.
3. The **OUTPUT** preview (bottom left) shows exactly what the video will look like.
4. Press the big **record button**, play your track, and press it again to stop.
5. Click **SHOW IN FINDER** under the output preview to find the file. By default it's in `~/Movies/DawBS`.

## 4. The window

![The DawBS window: previews on the left, the record band in the middle, settings on the right](docs/images/window.jpg)


**Left side: previews**
- **LIVE PREVIEW** shows what DawBS sees.
  - In Focus framing, drag the box to choose the part that fills the video, and scroll to zoom.
  - In Follow framing, you see the box gliding after your mouse.
- **REC: LIVE ▾** sets what the live preview does while you record:
  - *Live* keeps it moving.
  - *Freeze* keeps the last picture.
  - *Off* hides it.
  - Freeze and Off stop the preview capture during the take, which saves CPU and memory.
- **BIGGER PREVIEW** opens both previews in a big window you can resize. **SIZE S / M / L** at the top gives the output a third, half or two thirds of the window (DawBS remembers it). For a 9:16 output, make the window taller too: its height is what limits it.
- **OUTPUT** is the finished frame: crop, camera bubble, visualizer, text and watermark. You can **drag the bubble, the text, the visual and the watermark** right on it. Next to it are the size, fps, codec and bitrate, where the clip is going, and status notes.

**Middle band**
- **The timer.**
- **The record button.** It shows a dot when ready, a **red flashing square** while recording, and a **yellow pulse** while paused.
- **PAUSE / RESUME.** Paused stretches are left out of the video.
- **The level meter.** It turns **red when the recording clips**.
- **GAIN** sets the recording level, from −24 to +12 dB. Double-click to reset to 0.
- **LIMIT** is a safety limiter that keeps the recording under −0.5 dB.

**Footer**
- **Version, sample rate and tempo.**
- **↶ UNDO / REDO ↷** (see [Undo](#10-undo-and-redo)).
- **PRESETS ▾**: ready-made setups.
- **SKIN ▾**: 10 colour skins, each in light and dark. It starts as **Haint Blue**, light. DawBS remembers your last choice in every project and every new instance.
- **SIZE ▾**: window size from 50% to 200%.
- **The status dot:** STARTING, READY, COUNTDOWN, REC, PAUSED or FINISHING.

Hover over almost any control for a short explanation.

## 5. RECORD page

![The RECORD page in Follow mode with SPEED, FULL SCREEN FILE and HIGHLIGHT MOUSE](docs/images/record.jpg)


**FORMAT:** the shape of the video.

| Tile | Size at 1080p | For |
|---|---|---|
| 9:16 Vertical | 1080 × 1920 | TikTok, Reels, Shorts, Stories |
| 4:5 Feed | 1080 × 1350 | Instagram feed posts |
| 1:1 Square | 1080 × 1080 | Feeds, X, Discord |
| 16:9 YouTube | 1920 × 1080 | YouTube, tutorials |

**FREE** lets you type any width × height, from 128 to 4096 px. You can also click **DRAW ›** and drag a box on the live preview: that box becomes the frame and its shape.

**QUALITY:** 720p, 1080p, 2K (1440p) or 4K (2160p), measured on the short side. 1080p is right for phones. Use 2K or 4K when small DAW text has to stay readable on a big screen.

**FRAMING:** how the screen fits into the frame.
- **Focus.** You place a box (drag it on the live preview, scroll to zoom). Use it for one part of the screen, such as a synth or the piano roll.
- **Follow.** The box glides after your mouse while you record, like a camera operator. It adds three more options:
  - **SPEED** (slow, medium, fast) sets how quickly it catches up with the mouse: it settles in about 0.9 s, 0.5 s or 0.35 s. The frame eases into motion and eases out again, so even Fast stays smooth. Slow feels calmer.
  - **FULL SCREEN FILE** also saves the whole screen as a second video, so in editing you have both the zoomed take and the overview.
  - **HIGHLIGHT MOUSE** draws a soft ring around your cursor, just a little bigger than the arrow, so viewers can follow it.
- **Fit.** The whole screen, with bars if the shapes differ.

**POSITION:** X and Y sliders that move the Focus box precisely (double-click to centre). **SNAP** snaps the box to eighths and thirds of the screen and zooms in 5% steps.

**CROP:** cuts edges away before anything else: **L**eft, **R**ight, **T**op (for example the DAW's toolbar) and **B**ottom. Double-click a slider to reset it.

**SOURCE:** what gets recorded.
- **Screen** (the default) records the whole display your DAW is on. Click it again, or the line under it, to pick another screen.
- **DAW** records only your DAW's windows.
- **Window** records one window you pick.
- **Camera** records a webcam or capture card.

**START**
- **Now / 3s / 5s / 10s** is a count-in after you press record, so you can get your hands on the keys.
- **DAW SYNC** starts recording when you press play in your DAW and stops when you stop.

**MIC:** talk over your track. Click the mic button and choose where your voice comes from.

- **From a DAW track (sidechain).** Best when your mic already has a track in your DAW, with your own EQ or compression on it.
  1. Choose **From a DAW track (sidechain)**.
  2. In your DAW, route the vocal track into DawBS's sidechain input. In **Bitwig**, open DawBS on the master and use the **sidechain chooser** in its device header to pick your vocal track. Most DAWs with VST3 or AU sidechain inputs have a similar chooser.
  3. The button shows **NOT ROUTED**, **ROUTED** or **SIGNAL** (sound is coming in), so you can check before you record.
  4. Keep the vocal track out of the master itself, for example by sending its output to an unused output. Otherwise your voice is in the master too, gets ducked along with the music, and is heard twice in the take.
- **An audio input.** For a mic that's plugged in but has no track. Pick your audio interface, then the exact input your mic is on, for example *Input 2*. Devices with one input show no submenu. *Inputs 1 + 2 mixed* sums the first two. The mic opens only while you record, and the first time macOS asks for **Microphone** permission for *DawBSRecorder*.
- **Off.**
- **DUCK** is sidechain ducking. While you talk, the master drops so your voice is clear. When you stop, it comes back within about half a second. A short pause between words doesn't bring it back.
  - **Off:** no ducking.
  - **Light:** −6 dB.
  - **Medium:** −12 dB (the default).
  - **Heavy:** −18 dB, for talking over loud mixes.
- **GAIN** sets your voice's level in the recording, from −24 to +24 dB. Turn it up for a quiet mic, down if your voice is too loud over the track. Double-click for 0 dB.
- Your voice is in every file the take makes, and only the recording is ducked. What you hear in your DAW doesn't change, and quiet room noise doesn't trigger the ducking.
- Wear headphones, or the mic picks up your speakers.

## 6. LAYERS page

![The LAYERS page in the Indigo Dye dark skin, with a Spectrogram visual](docs/images/layers-dark.jpg)


Everything here is burned into the video.

**OVERLAY:** a bubble on top of the recording. It has two groups.
- **SOURCE:**
  - *Off.*
  - *Camera*: pick which one from the line underneath.
  - *Image*: a PNG, JPG, GIF or HEIC.
  - *Video*: an MP4 or MOV that loops.
  - Click the same button again to choose a different file or camera.
- **SHAPE:** circle, box or **cutout** (just you, no bubble around you; it turns on EXTRA → CAMERA BG → Remove).
- **SIZE:** S, M or L.
- **CORNER:** TL, TR, BL or BR. You can also drag the bubble anywhere on the output preview.

The bubble always stays clear of the app buttons for the platform picked in POST TO.

**VISUAL:** an audio-reactive layer that moves in sync with your track.
- **Styles:**
  - Bars (spectrum).
  - Mirror (bars from the centre).
  - Wave (oscilloscope).
  - Pulse (an edge glow on hits).
  - Ring (circular spectrum).
  - Ferrofluid (liquid spikes).
  - Spectrogram (waterfall).
  - Terrain (the spectrogram as 3D ridges scrolling back, bass on the left).
  - Vectorscope (your stereo picture: a line when it's mono, a wide cloud when it's wide).
  - Vinyl (a spinning record with the waveform wrapped round it).
  - Colour glow (an edge glow coloured by the sound: red for bass, teal for mids, white for highs).
- **Position:** bottom, middle or top. You can also drag it on the output preview.
- **Colour:** eight swatches.

**MARK:** your watermark.
- Type your @handle and/or pick a **LOGO** image. Cancel the picker to remove the logo.
- **TL / TR / BL / BR** put it in a corner, or drag it anywhere on the output preview.
- **SAVED ▾** saves and loads marks (see [Saved marks](#11-saved-marks)).

**TEXT:** a caption, such as "new beat in progress". Text you change during a take applies to the next take.

**FONT:** use the arrows to flip through 10 fonts. **STYLE** opens the full style panel: size, colour, box, outline, shadow, letter spacing, alignment and more. By default, text has a soft shadow and no box.

**PLACE:** top, center or bottom. On vertical formats the text always stays inside the app's safe area. You can also drag it.

**GRID:** **SNAP LAYERS TO GRID** makes the bubble, text, visual and watermark snap to a 12 × 12 grid (thirds, quarters, centre) while you drag. The grid shows while you drag.

## 7. EXPORT page

![The EXPORT page](docs/images/export.jpg)


**POST TO:** where the clip is going.
- The choices are TikTok, Instagram Reel, YouTube Shorts, Instagram Story, Instagram post (4:5), YouTube video (16:9), Any vertical app, or **All 3**. All 3 gives one finished file each for TikTok, Reels and Shorts from a single take.
- Your pick sets the right shape and keeps text, the watermark and the bubble out from under the app's buttons and captions.
- The dashed line in the output preview is the safe area (an estimate; turn it off in EXTRA → SAFE ZONES). The sides are the same on the left and right; the notch in its lower right is the app's like / comment / share buttons. Centred text stays centred and narrows where it would reach the buttons. A bubble in a top corner sits as close to the edge on the right as on the left; in a bottom-right corner it stays clear of the buttons.

**NAME:**
- Leave it empty and files are named after your DAW project and tempo, for example `Night Drive 140BPM - DAWBS.mp4`. DawBS reads the project name from the DAW's window title, the files it has open, or Spotlight.
- Type a name to use your own.

**SAVE TO:** the folder for your takes. By default it's `~/Movies/DawBS`.

**VIDEO:** the codec, ordered from smallest to largest file.
- **H.265 (HEVC):** the same look as H.264 at about two thirds of the size. Every app accepts it.
- **H.264:** the most compatible.
- **ProRes:** huge, edit-friendly files (about 35× H.264). Use it only for heavy editing.

**FILE TYPE**
- **MP4:** uploads everywhere.
- **MKV:** survives a crash or power cut, the way OBS does it. But Instagram, TikTok, X, QuickTime and Premiere don't take it.
- **MKV + MP4:** records crash-safe MKV and also gives you an upload-ready MP4 copy. The copy isn't re-encoded, so there's no quality loss.

**SIZE**
- **Small** is fine on phones.
- **Medium** is in between.
- **High** keeps DAW text sharp.
- **Max** is for archiving or detailed tutorials.

The line under it estimates MB per minute for your settings.

**FPS:** 60 is smoother for fast scrolling; 30 makes files about half the size.

**AUDIO:** also saves the clip's audio as its own file.
- **Off.**
- **WAV:** 24-bit.
- **FLAC:** lossless, about a third of WAV's size.
- **MP3 320:** small. This needs FFmpeg's LAME encoder, which Homebrew's FFmpeg includes. If it's missing, DawBS keeps the WAV.

**ADDITIONAL EXPORTS**
- **CAMERA FILE:** when the camera bubble is on, also saves the plain camera video with audio, for re-editing.
- **ONE FOLDER PER TAKE:** a take that makes several files goes into its own folder.

**TRIM:** also saves a copy with the silence at the start cut, keeping 2, 5 or 10 s of lead-in. The copy isn't re-encoded, and its WAV is trimmed to match.

## 8. EXTRA page

![The EXTRA page: CLICKS, CAMERA BG, BRAND KIT and COLLECT ALL](docs/images/extra.jpg)

**CLICKS:** *Ripples* draws a white ring wherever you click, in the video and in the output preview. DawBS checks the mouse button with each frame, so no extra permission is needed. Keyboard shortcuts are not shown.

**CAMERA BG:** what's behind you in the camera bubble.
- *Off.*
- *Blur*: you stay sharp, the room goes soft.
- *Remove*: the background disappears and the screen shows through. With Layers → SHAPE → **Cutout** you float over the screen with no bubble at all.
- *Replace*: a colour from the swatches, or an **IMAGE** of your own.
- It works on the camera bubble (not when the camera is the main source). The camera's own file (CAMERA FILE / COLLECT ALL) stays untouched, so you can redo it later.
- It needs macOS 12+ and runs on the Mac's Neural Engine; on older Intel Macs it can cost frames.

**BRAND KIT:** your name and look, saved once and used in every project.
- Click the kit button: pick a kit, **New kit…**, **Edit**, or **Delete**.
- A kit has a name, a tagline, your @handle, your socials, an accent colour and a logo.
- **LOGO:** *Use my MARK logo* (the one you already added under Layers → MARK), *Add a logo* (PNG or JPG; a transparent PNG works best), or *No logo*.
- **LOWER THIRD:** your name and tagline slide in at the bottom left 1 s into the take and leave after 6 s. It stays inside the app's safe area.
- **INTRO:** a 1.6 s card before the take: your logo, then your name. It's silent.
- **END CARD:** a 4 s card after the take: logo, "FOLLOW", your @handle and socials. It's silent.
- **PREVIEW INTRO + END CARD** plays both in the output preview.
- With an intro, the take starts about a second later after you press record while the card is made. TRIM (silence trim) is skipped for takes with an intro or end card.

**COLLECT ALL:** keeps what you need to reframe the take later in DawBSRecorder. It's off by default; the presets for long takes and tutorials turn it on.
- Saves the full screen, the camera (if the bubble is on), your voice (if MIC is an audio input) and the mouse path, next to the take. See [Files](#13-files-names-folders-types-and-sizes).
- Costs about 20–55 MB a minute more, depending on size and quality.

**SHORTCUTS:** global keys that work in any app, even with the DawBS window closed.
- **Ctrl+Opt:** R records or stops, P pauses.
- **Cmd+Opt:** R records or stops, P pauses.
- **F13/F14:** F13 records or stops, F14 pauses.

**SAFE ZONES:** on by default.
- *On:* text, your @handle and the camera bubble stay clear of the buttons and captions of the app picked in Export → POST TO, and the output preview shows where those are.
- *Off:* no safe areas. Layers sit at their normal places, even where an app's buttons would cover them, and the guides are hidden.
- The safe areas are **estimates**. The apps move their buttons now and then, so check your clip in the app before you post.

## 9. Presets

![The PRESETS panel: hover a preset to see everything it sets](docs/images/presets.jpg)


Click **PRESETS ▾** in the footer. Hover a preset to see what it's good for and every setting it changes, including the file size per minute. Click to apply it.

A preset changes the Record, Layers and Export settings together and sets the source to Screen. Presets marked "no camera" turn a camera bubble off. Presets made for long takes and tutorials also turn on **COLLECT ALL** (marked ✱ below). You can undo a preset.

| Preset | What it sets |
|---|---|
| **16:9 Follow + every export** | 16:9 Follow with the mouse highlight. Saves the full screen, camera, WAV, a trimmed copy, and MKV + MP4, all in one folder. |
| TikTok / Reels beat clip | 9:16 Follow, mouse highlight, Bars, H.265. |
| All 3 apps at once | 9:16 Follow; one file each for TikTok, Reels and Shorts. |
| Instagram feed post (4:5) | 4:5 Focus box, Wave, kept inside the profile-grid crop. |
| YouTube tutorial (full screen) ✱ | 16:9 Fit at 1440p, camera bubble, WAV. |
| Long cook-up session ✱ | 16:9 Fit, H.265 Small at 30 fps in MKV, silence trim, FLAC, preview frozen. |
| Plugin / sound design close-up | 9:16 tight slow Follow, mouse highlight, Ring. |
| Mixing walkthrough + face cam ✱ | 16:9 Fit, camera bubble, camera file, WAV. |
| Light mode (older Macs) | 9:16 Follow at 720p / 30 fps, Small, no visual, preview off. |
| Edit-ready master (ProRes) | 16:9 Fit at 1440p, ProRes, WAV, one folder. |
| **No camera:** | |
| **Tutorial / bug report (max zoom + everything)** ✱ | 16:9 1440p, very tight Follow (30%), mouse highlight, full-screen file, WAV, trimmed copy, MKV + MP4 at Max. |
| Beat breakdown 9:16 (Spectrogram) | 9:16 Follow at 50%, mouse highlight, Spectrogram, H.265. |
| Square loop clip 1:1 (Pulse) | 1:1 Focus box, Pulse, 30 fps, trimmed copy. |
| Arrangement tour 16:9 (whole screen) | 16:9 Fit at 1440p, Mirror, H.265, WAV. |
| Ferrofluid vibe clip 9:16 | 9:16 slow Follow, Ferrofluid, H.265. |
| Mix review 16:9 (lossless audio) | 16:9 Fit, 30 fps, FLAC, one folder. |
| Quick share (small file) | 16:9 Fit 720p / 30 fps, H.265 Small, MP3 (about 13 MB a minute). |

## 10. Undo and redo

Every settings change can be undone, including a whole preset. There are three ways:

- **Your DAW's own Undo and Redo.** DawBS tells your DAW about each change through a parameter called **"Edit step (undo)"**, so the change lands on the DAW's undo list. Don't automate that parameter; automation of it is ignored anyway.
- **↶ UNDO / REDO ↷** in the footer.
- **Cmd+Z / Shift+Cmd+Z** while the DawBS window is focused. A text box you're typing in keeps Cmd+Z for its own text.

Each settled change is one step. A drag or a burst of typing counts once. DawBS keeps the last 300 steps for the session.

## 11. Saved marks

**LAYERS → MARK → SAVED ▾**

- **Save this mark** stores the text, logo, corner or dragged spot, and opacity. It's named after the text or the logo, and saving the same name again replaces it.
- **Saved marks** load one into the current project.
- **New projects start with** picks a mark that every new DawBS instance gets automatically. Projects you saved earlier keep their own mark.
- **Remove** deletes a saved mark.

Saved marks and your skin live in `~/Library/Application Support/DawBS/DawBS.settings`.

## 12. Shortcuts and starting with the DAW

- **Global shortcuts** (EXTRA → SHORTCUTS) work in any app, even with DawBS minimised. The count-in applies to them too.
- **DAW SYNC** (RECORD → START) starts a take when you press play and stops it when you stop.
- Pressing record during a count-in cancels it.

## 13. Files: names, folders, types and sizes

**What a take can make:**

| File | When |
|---|---|
| `Name.mp4` (or `.mkv`, or `.mov` for ProRes) | always |
| `Name - FULL SCREEN.mp4` | Follow + FULL SCREEN FILE |
| `Name - CAMERA.mp4` | camera bubble + CAMERA FILE |
| `Name.wav` / `.flac` / `.mp3` | AUDIO is on |
| `Name - TRIMMED.mp4` (+ matching audio) | TRIM is on |
| one file per app | POST TO → All 3 |
| `Name - FULL SCREEN.mp4` | COLLECT ALL (also without Follow) |
| `Name - CAMERA.mp4` | COLLECT ALL + camera bubble (the plain camera, background not changed) |
| `Name - VOICE.wav` | COLLECT ALL + MIC from an audio input (the dry voice, mono) |
| `Name - MOUSE.json` | COLLECT ALL: the mouse path, clicks, and which files belong to the take |

With **ONE FOLDER PER TAKE** on, they all go into a folder named after the take.

**Approximate size per minute** at 1080 × 1920:

| | Small | Medium | High | Max |
|---|---|---|---|---|
| H.265 60 fps | 23 MB | 38 MB | 63 MB | 112 MB |
| H.264 60 fps | 34 MB | 58 MB | 95 MB | 170 MB |
| H.265 30 fps | 13 MB | 21 MB | 32 MB | 57 MB |
| H.264 30 fps | 18 MB | 30 MB | 49 MB | 86 MB |

ProRes is about 3.3 GB a minute at 60 fps.

**Which to choose**
- **Posting straight to an app:** H.265 High, MP4.
- **Long sessions:** H.265 Small or Medium at 30 fps, in MKV or MKV + MP4.
- **Editing later:** H.264 Max, or ProRes if your editor likes it.
- **Tutorials with small text:** 2K, High or Max.

## 14. Keeping it light

DawBS uses the Mac's hardware encoder and spreads scaling across cores, but these settings help on a busy or older Mac:

- **REC: LIVE ▾ → Freeze or Off** stops the preview capture during takes.
- **30 fps** and **720p or 1080p.**
- **Visual Off.** Ferrofluid and Ring are the heaviest styles.
- **Light mode (older Macs)** preset.
- The audio link holds about 5 seconds, so a brief stall on a busy Mac doesn't drop sound.

## 15. Troubleshooting

**The footer says STARTING and never READY.**
The recorder isn't running. Check `~/Library/Logs/DawBS/recorder.log`. Reopen the plug-in window; DawBS restarts the recorder automatically.

**The recording is black, or I get a permission message.**
Allow **DawBSRecorder** in System Settings → Privacy & Security → **Screen Recording**, then press record again. DawBS restarts the recorder to re-check the permission.

**There's no sound, or the wrong sound.**
DawBS has to be on the **master** channel, as the last plug-in. GAIN changes only the recording; check the meter while you play.

**My voice isn't in the take.**
- **With From a DAW track:** the MIC button must say ROUTED or SIGNAL, not NOT ROUTED. Route the vocal track into DawBS's sidechain (see RECORD → MIC), and check the track is actually getting signal: arm or monitor it.
- **With an audio input:** check you picked the right input on your interface. If the note under the output preview says the mic couldn't open, allow **DawBSRecorder** in System Settings → Privacy & Security → **Microphone**, then record again. A mic shown as "not connected" was unplugged; pick it again once it's back.

**My voice gets quieter along with the music.**
The vocal track is also playing through the master, so DawBS ducks it with the music. Send the vocal track's output somewhere other than the master and let it reach DawBS only through the sidechain.

**I hear my track twice, or an echo, in the voice.**
The mic is picking up your speakers. Use headphones, or set DUCK to Heavy.

**The meter turns red.**
The recording is clipping. Turn GAIN down or keep LIMIT on.

**The file name says "Untitled Session".**
Save your DAW project first, or type a name in EXPORT → NAME.

**MP3 didn't appear.**
Your FFmpeg has no LAME encoder. Run `brew reinstall ffmpeg`. DawBS kept the WAV instead.

**My DAW's Undo doesn't touch DawBS settings.**
Use the footer UNDO / REDO or Cmd+Z in the DawBS window.

**Typing in a text box triggers DAW shortcuts.**
Click into the box first. If your DAW still grabs the keys, paste the text with Cmd+V.

**The camera background flickers or lags.**
Background removal works best with even light in front of you and some distance from the wall. On older Macs, use Blur instead of Remove, or a smaller camera bubble.

**The cutout shows a box around me.**
SHAPE → Cutout needs CAMERA BG → Remove. Picking Cutout turns it on; if you changed CAMERA BG afterwards, set it back to Remove.

**There's a short wait before the take starts.**
That's the intro card being made. Turn BRAND KIT → INTRO off to start instantly.

**The sound and picture are out of sync, or "DawBS was updated: quit and reopen your DAW".**
After installing a new build, quit your DAW completely and reopen it: until then it keeps running the old plug-in. Since v0.6.4 DawBS warns you when the plug-in and DawBSRecorder are different versions.

**Where are the logs?**
`~/Library/Logs/DawBS/plugin.log` and `recorder.log`. Send them along with a description when something goes wrong.

## 16. Credits and licence

DawBS is free software under the **GNU GPL v3**. It's built on:
- [DawCast](https://github.com/auditive-tokyo/DawCast) by auditive-tokyo.
- [JUCE](https://juce.com).
- [FFmpeg](https://ffmpeg.org).
- [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions).
- Apple's ScreenCaptureKit and VideoToolbox.

Made by Otis Kanno ([@otiskanno](https://github.com/dans314)). Source: <https://github.com/dans314/dawbs>
