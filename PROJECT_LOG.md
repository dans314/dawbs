# DawBS — Project Log & Context

Read this first in a new chat. It holds everything needed to keep working on DawBS without the old conversations.

_Last updated: 2026-11-27 · version v0.6.5 (smoother Follow, Release build, lighter on the master; v0.6.0–0.6.2 built and working on the Mac; GitHub after the user runs the push script)_

---

## 0. Picking this up in a new chat

**Paste this to start:**

> I'm continuing work on DawBS, my macOS plug-in that records my DAW screen + master audio into social clips. The repo is https://github.com/dans314/dawbs. Read `PROJECT_LOG.md` there first; it has everything, including how I work and how to test. My Mac's external drive "Mementos" has the build copy at /Volumes/Mementos/DawBS/dawbs. Next I want: ...

**What Claude should do at the start of the next session:**
1. Clone https://github.com/dans314/dawbs. It's the source of truth and has the full history, including upstream DawCast.
2. Read this file, then `TESTING.md` (top section = latest changes).
3. Rebuild the Linux test rig from `Tests/dev/README.md`: JUCE, a minimal static FFmpeg, the UI harness, and the audio tests. A fresh cloud session has none of it.
4. Ship as before (section 2, "Shipping a version"). Afterwards the user pushes to GitHub with `Mementos/DawBS/Push DawBS to GitHub.command`, because Claude's GitHub app has no push access to dans314/dawbs.

**Status when this was written:**
- v0.5.13 was built and tested by the user.
- v0.5.14 (Follow lag fix, cursor-sized highlight, replay removed, mic + ducking) and v0.5.15 (mic from a DAW track via sidechain, choosing the exact interface input, skin remembered, Haint Blue) are shipped. The user said "everything else is solid" after v0.5.14, but v0.5.15 isn't built or tested on the Mac yet.
- v0.6.0 adds the EXTRA page (click ripples, camera background, brand kit, Collect All) and four visuals. Not built on the Mac yet. Drop 2 (REFRAME + auto captions) is next, after the user tests v0.6.0.
- The recorder-side changes in v0.5.14 / v0.5.15 (`MicInput` per-input open, the `RecorderApp` pump mix, FrameRepeater gliding) were checked on Linux only as far as those parts compile there. If the Mac build fails, ask for `Mementos/DawBS/build-log.txt`.

**Backups:**
- GitHub: https://github.com/dans314/dawbs (main).
- Drive: the newest `Mementos/DawBS/dawbs-src-v*.tgz`. The tarball includes `.git`, so the full history is inside.
- Drive: `Mementos/DawBS/backups/dawbs-v0512-before-v0513`.
- Loose copies of this file, `TESTING.md` and the manual PDF next to them in `Mementos/DawBS`.

---

## 1. What DawBS is

DawBS ("DAW BS") is a macOS plug-in (VST3 / AU / CLAP) plus a companion app, **DawBSRecorder**. It records your DAW screen and the master audio into clips ready for social media: TikTok, Reels, Shorts, YouTube and Instagram posts.

- It is a fork of **DawCast** by auditive-tokyo (GPLv3). The upstream remote is https://github.com/auditive-tokyo/dawcast.
- The owner is Daniel Sanders (artist name **Otis Kanno**, @otiskanno). It's for personal use on his Mac.
- **The user builds it himself.** He runs `Build DawBS.command` from `/Volumes/Mementos/DawBS/dawbs`.
  - The drive also has its own copy of the build script; the repo version is `mac/Build DawBS.command`, which builds whatever repo it sits in.
- He declined computer use. Claude edits code in the cloud workspace, tests it on Linux with a JUCE harness, and ships a source tarball to the drive.
- **His working style:**
  - Asks in batches.
  - Wants a **full mockup and a bug test before every build**.
  - Wants short, plain reports.
  - Prefers features that are *simple to use*, and labels that never truncate.

## 2. Where things live

| What | Where |
|---|---|
| Source of truth (dev) | cloud workspace `/home/claude/auditive-tokyo/dawcast` (git, local commits) |
| User's copy (builds from it) | `/Volumes/Mementos/DawBS/dawbs/` (Mac external drive "Mementos") |
| Shipped tarballs | `/Volumes/Mementos/DawBS/dawbs-src-v0XYZ.tgz` |
| Test checklist for the user | `TESTING.md` (repo root, also copied to `/Volumes/Mementos/DawBS/TESTING.md`) |
| Build notes | `BUILD-MAC.md` |
| Build / log scripts (in the repo) | `mac/Build DawBS.command`, `mac/Collect DawBS Logs.command` |
| Logs on the Mac | `~/Library/Logs/DawBS/plugin.log`, `recorder.log` |
| User prefs (skin, saved marks) | `~/Library/Application Support/DawBS/DawBS.settings` |
| Default output folder | `~/Movies/DawBS` |

### Shipping a version
1. Run the tests (section 7). Send the user mockups first.
2. `git commit`, bump `kVersion` in `PluginEditor.cpp`, and add a "New in vX" section at the top of `TESTING.md`.
3. Make the tarball: `tar czf /mnt/user-data/outputs/dawbs-src-v0XYZ.tgz --exclude=.git --exclude=build dawcast`.
4. Copy it to the drive with `device_commit_files` to `/Volumes/Mementos/DawBS/`.
   - If a file name is reused, the md5 can be stale, so use a new name each time.
5. On the device: check the md5, then extract to `/tmp/x` and run `cp -R /tmp/x/dawcast/. $HOME/mnt/Mementos/DawBS/dawbs/`. Also copy `TESTING.md` beside it.

## 3. Architecture

**Two processes:**
- **Plug-in** (`Source/PluginProcessor.*`, `PluginEditor.*`):
  - The UI and settings.
  - Writes the master audio into a POSIX shared-memory ring (`SharedAudio.h`; name `dawbs_audio_shm_v2`, 262144 samples ≈ 5.5 s at 48 kHz).
  - Talks to the recorder over TCP IPC: JSON commands plus preview frames (`DSP/IPCClient`, `PreviewProtocol.h`).
  - Launches and watches the recorder (`DSP/RecorderAppLauncher`).
- **Recorder app** (`Source/Recorder/`):
  - ScreenCaptureKit capture (`ScreenRecorder.mm`) and the camera (`CameraRecorder.mm`).
  - Audio comes from shared memory (`AudioReceiver`) and the pump thread in `RecorderApp`.
  - Encoding goes through `FFmpegMuxer` (FFmpeg plus VideoToolbox H.264/HEVC, or ProRes), and it composites everything.
  - Global hotkeys (`HotKeys.mm`), and session-name detection (`SessionDetect.mm`: DAW window title → open files via libproc → Spotlight).
  - Post-processing (`ClipTools`: trim silence, join, MKV→MP4 remux, MP3/AAC encode), per-app reburns (`Reburn`), and audio export (`AudioExport`: WAV→FLAC/MP3).

**Settings model:**
- `QuickEdits` (`QuickEdits.h`) is one struct for the export and layer settings. It's serialised with `toVar`/`fromVar` and merged into the IPC start JSON.
- Other settings are fields on the processor: format, quality, framing, crop, overlay, text style.
- State is saved as XML in `getStateInformation`.

**Compositing order in FFmpegMuxer, per frame:**
1. Source crop/scale (threaded swscale).
2. Bubble (PiP: camera, image or video).
3. Visualizer.
4. Cursor ring.
5. Band overlays (caption).
6. Word overlays.
7. Title (unused since v0.5.13).
8. Fades (unused).
9. BGRA→YUV.

**A/V sync:**
- Audio PTS comes from samples counted since the recording start (mach time).
- Video PTS comes from capture timestamps.
- Audio that arrives before the first video frame is **dropped** (since v0.5.12), not shifted.

**Other key headers:**
- `ExportOptions.h`: codecs, size modes, bitrates, MB/min estimate.
- `SafeZones.h`: per-app safe areas.
- `Caption.h`: TextStyle and the caption/watermark drawing.
- `Recorder/Effects.h`: visualizer styles.
- `Recorder/Compositor.h`: SourceCrop and cursor ring.
- `Presets.h`: the presets.
- `UserPrefs.h`: skin and saved marks.
- `UI/Theme.h`: skins.
- `UI/Widgets.*`: the controls.
- `UI/LogoData.h`: the embedded camera logo.

## 4. The UI today (v0.5.13; later changes are in section 5)

**Window:** 960×640 base, scalable (SIZE ▾, 125% default). It has three areas:
- **Left:** LIVE PREVIEW (drag the focus box, scroll to zoom), a "REC: LIVE ▾" menu (Live / Freeze / Off while recording), and BIGGER PREVIEW (pop-out). Below them, the OUTPUT preview with its size, fps, codec and status notes.
- **Band (middle):** the DAW BS wordmark, camera logo, timer, record button (red blink when recording, yellow pulse when paused), pause link, level meter (red on clip), GAIN knob and LIMIT.
- **Right, three tabs:**
  - **RECORD:**
    - FORMAT (9:16 / 4:5 / 1:1 / 16:9, plus FREE W×H or draw).
    - QUALITY (720p / 1080p / 2K / 4K).
    - FRAMING (Focus / Follow / Fit). With Follow on, it adds SPEED, FULL SCREEN FILE and HIGHLIGHT MOUSE.
    - POSITION (X / Y and SNAP).
    - CROP (L / R / T / B).
    - SOURCE (**Screen** / DAW / Window / Camera).
    - START (Now / 3s / 5s / 10s and DAW SYNC).
    - MIC (From a DAW track (sidechain) or an audio input + input channel, voice level; DUCK Off / Light / Medium / Heavy). Moved here from Export in v0.5.15; the Record rows were tightened a few px each to fit with Follow on.
    - SHORTCUTS (Off / Ctrl+Opt / Cmd+Opt / F13/F14).
  - **LAYERS:**
    - OVERLAY (SOURCE group; then SHAPE / SIZE / CORNER).
    - VISUAL (style ▾: Off, Bars, Mirror, Wave, Pulse, Ring, Ferrofluid, Spectrogram; position; colours).
    - MARK (text, LOGO, corner, SAVED ▾; it's draggable on the output preview).
    - TEXT (the caption).
    - FONT (and STYLE panel).
    - PLACE (Top / Center / Bottom).
    - GRID (snap layers to a 12×12 grid).
  - **EXPORT:**
    - POST TO (app safe areas, All 3 apps).
    - NAME (empty = session name + BPM).
    - SAVE TO.
    - VIDEO (H.265 / H.264 / ProRes).
    - FILE TYPE (MP4 / MKV / MKV + MP4).
    - SIZE (Small / Medium / High / Max, with MB/min).
    - FPS (60 / 30).
    - AUDIO (Off / WAV / FLAC / MP3 320).
    - ADDITIONAL EXPORTS (camera file, one folder per take).
    - TRIM (silence trim copy: Off / 2 / 5 / 10 s).
- **Footer:** version | kHz | BPM, ↶ UNDO, REDO ↷, PRESETS ▾ (hover panel), SKIN ▾ (10 skins × light/dark), SIZE ▾, state dot.

**Things removed on purpose (don't bring back unless asked):**
- Title card and fade in/out.
- The REACT section (bounce, punch, tint), Sparks, and Word pop.
- Window/screen as an overlay source.
- The Resolve/Premiere project export, and "Best Part".

## 5. Version history (what was asked → what was done)

- **v0.5:** Renamed DawCast → DawBS. Scalable UI, pop-out preview, Export tab (app safe areas, per-app files, session names, WAV), pause/resume, count-in, X/Y crop, image/video overlay.
- **Multi-display capture,** follow fixes, snap to grid. Records the DAW app rather than its plug-in host (Bitwig). Fixed garbled audio, FREE format, and camera as its own file.
- **Global shortcuts** (Carbon, work minimised), Apple AAC 256k, and the first audio stress test.
- **v0.5.6:** Shortcut count-in, draggable layers, input gain + limiter, follow speed, POST TO placements.
- **v0.5.7:**
  - Record button states and a rotary gain knob; SPEED shows only with Follow.
  - HEVC, size and fps export options; bubble safe zone.
  - Pulse rework, plus Mirror, Ring and Ferrofluid visuals.
  - Bigger output preview, light popup menus, captions without a box (shadow instead).
- **v0.5.8:** Audio-reactive extras (bounce, punch, tint, sparks, word pop) and the spectrogram. Most of these were later removed.
- **v0.5.9:**
  - Full-screen second file in Follow mode; real CROP (the old one renamed POSITION); draggable watermark.
  - REACT and Sparks removed; output preview as big as the live preview.
  - 10 skins with light/dark; red clip meter; file types ordered small→large with H.265; hover tooltips on file types.
  - Camera logo under the wordmark.
- **Session name detection** (fixes Bitwig "Untitled Session").
- **v0.5.11:**
  - Replay made to work: tap to start, fill indicator, up to 2 min, 3 s minimum, stale temp dirs cleaned on launch.
  - Live preview Live/Freeze/Off while recording; one folder per take.
  - KEYS → SHORTCUTS, EXTRAS → ADDITIONAL EXPORTS; Pop removed.
  - Performance pass: threaded swscale ≈33% faster, Ferro/Ring 2–4× faster, cached output preview, smaller caches.
- **v0.5.12:**
  - 11 presets; Screen as the default source; mouse highlight in Follow; snap layers to grid; Text merged into Layers; fade removed.
  - MKV and MKV+MP4. MKV is crash-safe, but IG, TikTok, X, QuickTime and Premiere don't take it natively, hence the MP4 copy.
  - FLAC (24-bit) and MP3 320 audio export.
  - A/V fix: lead-in audio before the first frame is trimmed; FIFO-head timestamp. Shared-memory ring grown to 5.5 s, with a new name.
- **v0.5.13 (this version):**
  - Title section removed.
  - Undo/redo that works from the DAW, plus footer buttons and Cmd+Z.
  - OVERLAY split into labelled SOURCE vs SHAPE/SIZE/CORNER groups.
  - Saved marks (save / load / default for new projects / remove).
  - 8 new no-camera presets (19 total, now 17), including "Tutorial / bug report (max zoom + everything)".
  - PRESETS hover panel with full details.
  - SOURCE order is Screen first.

- **v0.5.14:**
  - **Follow lag fixed.** Easing was applied per captured frame, but ScreenCaptureKit sends about 10 frames a second when the screen is still. So the frame trailed the mouse by roughly 1.5 to 2 s at Medium.
    - Easing is now per real time: `dawcast::followEaseFor(ease60, dt)` in `Compositor.h`, using frame timestamps in `FFmpegMuxer`.
    - `FrameRepeater` repeats frames at the full fps while `FFmpegMuxer::isFollowMoving()`.
    - Speeds are tighter (`followParams`: ease per 1/60 s of 0.065 / 0.15 / 0.30, dead zone 0.16 / 0.08 / 0.04). They settle in about 0.75 / 0.3 / 0.15 s.
    - The editor's preview uses the same time-based easing.
  - **Mouse highlight sized to the arrow.** `cursorRingGeometry`: radius 13.5 pt, centred 4.5 / 8.5 pt from the tip. It's converted with capture pixels per point, passed through `setFollowTarget(x, y, pxPerPt)`, and the preview matches.
  - **Voice mic + sidechain ducking (Export → MIC):**
    - The recorder opens a Core Audio input with a JUCE `AudioDeviceManager` (`Recorder/MicInput.*`), only during a take.
    - The mic signal is mono-summed into a lock-free FIFO and resampled to the master rate with `LagrangeInterpolator`. A slow ratio correction (at most 0.5 %) keeps about 50 ms queued, so it stays in sync across clock drift for hours. Simulated: ±120 ppm for 10 min, fill stays at 20–50 ms.
    - `Recorder/VoiceDuck.h` (`VoiceDucker`) mixes it in the audio pump, after the visualizer has seen the music.
      - Ducking: envelope follower → 250 ms hold → gain smoothing (40 ms down, 450 ms up), at −6/−12/−18 dB, with a −38 dBFS voice threshold.
      - A soft clip above about −1 dBFS stops the mix from clipping.
    - Settings are `QuickEdits::micDevice`, `micDuck` and `micGainDb`. The mic list arrives with `list_sources` (`"mics"`).
    - CMake has `NSMicrophoneUsageDescription` and the `audio-input` hardened-runtime option.
    - Test: `Tests/mic_duck_test.cpp`.
  - **Instant replay removed, by request.**
    - Gone from the plug-in: UI row, processor logic, record-button replay mode, the two replay presets (now 17), and the docs and site.
    - `QuickEdits::replaySeconds` is always 0. The recorder's replay code (`RecorderApp` ReplayTimer / `replay_save`, `FFmpegMuxer::rotateOutput`) is still there but nothing reaches it; delete it once a Mac compile can verify.

- **v0.5.15:**
  - **MIC from a DAW track:** the plug-in has a second input bus, "Voice (sidechain)", which is off until routed; `isBusesLayoutSupported` allows it off, mono or stereo.
    - With `micSource == 2`, `processBlock` copies the master (×gain) into `recordMix`, mixes the mono sidechain over it with a `VoiceDucker`, and writes that to the ring. The DAW's output is untouched.
    - The audio thread reads `micSourceRt`, `duckDbRt` and `micGainRt` atomics, which `setQuickEdits` and `setStateInformation` mirror.
    - The UI shows NOT ROUTED / ROUTED / SIGNAL (`isSidechainConnected`, `isVoiceSignal`).
    - Harness test: `./harness sidechain`. It checks −12.0 dB ducking, the voice level, an untouched DAW output, and plain master when not routed.
  - **MIC from a specific interface input:** `MicInput::listInputs()` returns devices with their input channel names, and the sources JSON carries `"mics": [{name, inputs[]}]`. `MicInput::open(name, channel)` opens just that input. Settings: `QuickEdits::micSource` (0 off / 1 input / 2 sidechain) and `micChannel`. The recorder only opens a device when `micSource == 1`.
  - **Ducker release** is faster: 150 ms after a 250 ms hold, so it's back within about 0.6 s.
  - **Skin:**
    - `applyTheme()` now runs at the end of the editor constructor.
    - The skin is also saved in the project state (fallback when DawBS.settings has no "skin" key), and is left out of undo snapshots.
    - A settings save failure is logged.
    - "Haint" is renamed "Haint Blue" (index 0, the first-install default).
- **v0.6.0 — EXTRA page (drop 1) + four visuals:**
  - **Asked:** an Extra section with click ripples, auto captions, record-once-reframe-later, a brand kit, and camera background blur / removal. Decisions: ripples by polling the mouse (no Input Monitoring; on-screen keyboard shortcuts skipped); captions with the whisper "Fast" model (drop 2); "Collect All" (was MASTER) off by default, on in long-take / tutorial presets; REFRAME lives in DawBSRecorder (drop 2). Later: rename MASTER → COLLECT ALL; kit logo from the MARK logo or a new one (transparent PNG); visuals 1, 4, 5, 8 from the list (Vectorscope, Terrain, Vinyl, Colour glow; Chromagram tried and dropped by request); more spacing on the EXTRA page.
  - **UI:** 4th tab EXTRA (`kExtraPage`): CLICKS (Off/Ripples), CAMERA BG (Off/Blur/Remove/Replace + swatches + IMAGE), BRAND KIT (kit menu, LOWER THIRD / INTRO / END CARD toggles, preview link), COLLECT ALL (Off/On). Layers → SHAPE gained CUTOUT. `KitEditor` callout (`DawCastEditor::makeKitEditor`): name, tagline, handle, socials, accent, LOGO menu (MARK logo / add / none) with a thumbnail on the card colour.
  - **Data:** `QuickEdits` fields `clickRipples, camBg, camBgImage, camBgColour, pipCutout, brandKit, lowerThird, brandIntro, brandOutro, keepMaster` (+ `camBgArgb()`). Brand kits live in `DawBS.settings` (`UserPrefs::brandKits/saveBrandKit`); `Source/Brand.h` holds `BrandKit` and the drawing shared by preview and recorder. Start JSON adds `brandKitData` and `camBgArgb`; `preview_start` carries `camBg*`, and changing them re-sends it.
  - **Recorder:**
    - Ripples: `writeScreenFrame` polls `CGEventSourceButtonState` + cursor; a rising edge calls `FFmpegMuxer::noteClick`; the muxer draws `dawcast::drawRippleRing` (Compositor.h) in any framing.
    - Brand: `Settings::brandLayer` (lower third, drawn with juce::Graphics into the bottom 60 % band), `introCard` / `endCard`. The intro is encoded in `open()` (PTS 0..N-1), take video is offset by `introFrames`, and the audio gets the intro's length of silence prepended in the FIFO (so A/V stays exact). The end card is encoded in `close()` with silence padded under it. Trim is skipped for takes with cards.
    - Camera BG: `Recorder/CameraBackground.mm` (Vision `VNGeneratePersonSegmentationRequest`, Balanced, + CoreImage blend). Output is premultiplied BGRA; Remove keeps alpha. `PipSettings::srcAlpha` / `cutout`; `blendPipMasked` has a premultiplied path, and `buildPipMask(..., cutout)` covers everything with no ring. The camera file keeps the plain frames. Remove previews go to the plugin as PNG (alpha).
    - Collect All: forces FULL SCREEN (even without Follow) + CAMERA files, writes `- VOICE.wav` (dry mic, mono, pauses skipped) and `- MOUSE.json` (`[t, x, y, down]` at ~30 Hz on the take timeline, + file names and voice offset) for REFRAME.
  - **Visuals:** `kVisScope, kVisTerrain, kVisVinyl, kVisGlow` (8–11) in `Recorder/Effects.h`. `analyse()` takes an optional side signal `(L−R)/2`; the plugin preview ring and the recorder's `EffectsEngine` now keep it. Render costs at 1080×1920: Scope ~2.7 ms, Terrain ~3.2 ms, Vinyl ~4.8 ms, Glow ~1.3 ms.
  - **Tests:** `Tests/brand_mux_test.cpp` (BRAND PASS: frame counts, silent intro/end, tone onset = 1.600 s, lower third, ripple, cutout alpha), `Tests/visualizer_new_styles_test.cpp` (NEW VISUALS PASS, guard bands, ASan/UBSan clean), harness scenes `extra` and `vis` (mockups), all earlier scenes + ASan clean, AUDIO STRESS PASS, CURSOR PASS.
  - **Not compiled here:** `CameraBackground.mm` (Objective-C++). `RecorderApp.cpp` passes a syntax check with the stubs.

- **v0.6.1 (user: "the build is working nice so far, just these minor tweaks"):**
  - MIC → GAIN slider on the Record page (`micGainSlider`, −24..+24 dB, `QuickEdits::micGainDb` now clamped to ±24); the "Voice level" submenu and the dB note on the MIC button were removed.
  - SHORTCUTS moved to the bottom of EXTRA; Record rows back to their v0.5.15 heights (MIC row 86).
  - Preview column text bigger: hint 11→15.5, output details 11→15.5, resolution 17→22, headers 18→21, links 15→17 (`TextLink::setFontSize`); header links are measured so they never overlap.
  - Safe zones: `SafeZone` gained `rail` / `railTop` (the button column, lower right) and `rightFor(y0, y1)`. Side margins are now equal (TikTok 60 px, Reels 6 %, Shorts 48 px, Any 6 %); rails: TikTok 140 px from 44 %, Reels 13 % from 52 %, Shorts 192 px from 45 %, Any 192 px from 44 %. `drawCaption` lays out twice and narrows (centred) only if the text reaches the rail; watermark and bubble use the rail only in bottom-right corners. The guide draws the notched outline. Before, the rail width applied to the whole right edge, which made the guide look off centre.
  - BIGGER PREVIEW: SIZE S / M / L (output gets 1/3, 1/2, 2/3; `popoutOutputSize` in DawBS.settings); the window opens up to 1000 px tall.
  - Tests: layout_test rail checks, harness `v061` scene + `harness_pop popout` (Tests/dev/uiharness/pop_tu.cpp), all scenes + ASan clean.

- **v0.6.2:** EXTRA → SAFE ZONES Off/On (`QuickEdits::safeZones`, default on; start JSON `safeZones`). Off = `SafeZone{}` everywhere: `FramePreview::setSafeZones` (no layout zone, no guides), RecorderApp text / bubble / per-app layers and the lower third. The hint says the areas are estimates. BRAND KIT row 170 → 138. Harness scene `safe`.

- **v0.6.3 — sound ran ~4 bars ahead of the picture (user report, every preset):**
  - **Cause:** the plugin writes the shared audio ring from the moment you press record and stamps that moment (`recordingStartMachTime`). The recorder opened the ring later (after handling `start`: session name, muxers, …) and began reading at the *current* write position, but `AudioPumpThread` stamped the first sample it read as "record pressed". Everything in between was skipped, so the sound was early by however long the recorder took to start (seconds on a busy Mac).
  - **Fix:** `SharedAudio.h` v3 (`dawbs_audio_shm_v3`): `totalWritten` and `recordingStartTotal` counters; ring 262144 → 1048576 samples (~21.8 s @ 48 kHz, 8 MB). `AudioReceiver::open` starts at the record press; if that's older than the ring holds, `samplesSkippedAtOpen()` counts the lost part and the pump starts its sample count there, so timestamps stay true. The muxer already drops audio from before the first video frame.
  - **Test:** `Tests/late_start_sync_test.cpp` (LATE START PASS: ring opened 0 s, 3 s and 25 s late, the click lands on the flash frame). The v0.6.2 receiver fails it (click 3.000 s early). AUDIO STRESS, BRAND, SIDECHAIN still pass.
  - The recorder now logs "audio opened N ms after record was pressed" to show how slow the start is.

- **v0.6.4 — "still buggy" after v0.6.3, deep bug test:**
  - The logs showed no take recorded with v0.6.3: the build finished at 11:54 and Bitwig still had the 11:20 plug-in loaded (2 MB v2 ring). Bitwig keeps the old plug-in until it restarts.
  - Added `Source/Version.h` (`DAWBS_VERSION`, shared by plug-in and recorder). The recorder's `ready` message carries it; the plug-in logs a mismatch and shows "DawBS was updated: quit and reopen your DAW so the new version runs."
  - Deep sync tests, all passing: `Tests/late_start_sync_test.cpp` (on time, 3 s, 7 s, 25 s late; 7 s late + brand intro; 7 s late + pause; a 10-minute take with intro + pause: 118 click/flash pairs, worst offset 0.0 ms) and `Tests/clip_sync_test.cpp` (the files made after a take: MKV take, its MP4 copy, the silence-trimmed copy and an "All apps" per-app re-encode, all within one frame). The v0.6.2 receiver fails the late-start test (sound 3.000 s early per 3 s of slow start). AUDIO STRESS, BRAND, SIDECHAIN, layout, harness + ASan all pass.

- **v0.6.5 — Follow "fast but smoother", tuned for heavy sessions:**
  - **Motion:** `dawcast::followSpring` (Compositor.h), a critically damped spring with velocity (`FollowState`), exact solution so any frame timing gives the same path. Speeds (`followParams` now returns omega, rad/s): Slow 5 (settles ~0.9 s), Medium 8.5 (~0.5 s), Fast 13 (~0.35 s); dead zones 0.16 / 0.09 / 0.05. Eases in and out, no overshoot; the frame stops at the screen edge. Used by the muxer (`Settings::followOmega`) and the editor preview (`followState`). `followStep` / `followEaseFor` remain for older tests.
  - **Sub-pixel crop:** with Follow on, the muxer scales a slightly bigger window (crop + 13 px × 3 px, 4-px aligned, same size while the zoom stays so the scaler is reused) into `followBuf` and copies the frame out at the fractional offset. Before, the crop moved in whole 4-pixel source steps: a slow glide stood still for about half the frames and then jumped ~10 output px. Test `Tests/follow_smooth_test.cpp`: judder 9.72 → 0.46 px/frame, still frames 83 → 0 of 175. Cost: one frame copy (~0.2–0.7 ms).
  - **Performance:** `Build DawBS.command` builds **Release** (was Debug: unoptimised and with JUCE debug checks, several times the CPU in the plug-in and recorder). Install path `artefacts/Release`, CLAP looked up inside it. Plug-in `processBlock`: the preview mid/side copy runs only while an editor is open (`editorsOpen`), raw-pointer loop without per-sample modulo, `pow()` only when the gain changes.
  - All harness scenes + ASan, layout, compositor, effects, BRAND, LATE START, AUDIO STRESS, CURSOR, SIDECHAIN pass.

## 6. How the trickier features work

**DAW undo (v0.5.13)** lives in `PluginProcessor`: `pollEditHistory`, `undo`, `redo`, `parameterValueChanged`.
- There's one hidden-ish host parameter, `editStep` ("Edit step (undo)", int 0..100000).
- The editor calls `pollEditHistory()` about 10× a second.
  - When the saved state (minus `editorWidth`) has changed and then stayed the same for 400 ms, a snapshot is pushed. The step parameter then moves inside a begin/end gesture, so the DAW records an undoable parameter change.
- When the DAW undoes, it sets the parameter back on the message thread. The listener stores the requested step, and the next poll restores that snapshot via `setStateInformation`. The editor sees `restoreSerial` change and calls `syncAllFromProcessor()`.
- Changes on the audio thread (automation playback) are ignored.
- An unknown step (a reopened project) is adopted as the new base.
- History holds up to 300 snapshots; new edits after an undo drop the redo branch.
- Footer UNDO/REDO and Cmd+Z use the same history.
- **Unverified on real hosts.** If a DAW doesn't add plug-in parameter changes to its undo list, the footer buttons still work.

**Saved marks** (`UserPrefs.h`): a JSON list `savedMarks` and a name `defaultMark` in DawBS.settings. The processor constructor applies the default mark to fresh instances; a saved project's state replaces it.

**Presets** (`Presets.h`): `Preset{name, about, format, quality, framing, zoom, followSpeed, highlight, fullScreenFile, codec, sizeMode, fps, container, audio, cameraFile, folder, trim, replay, visStyle, platform, recPreview, cameraBubble, goodFor}`.
- `DawCastEditor::applyPreset` sets the capture mode to display, then applies everything.
- A camera bubble turns off when the preset has `cameraBubble=false`.
- The picker is `PresetPicker` in `PluginEditor.cpp`, opened via a CallOutBox. Its detail text comes from `presetDetails()`.

**Replay (removed in v0.5.14):** it used 10 s MPEG-TS segments via `FFmpegMuxer::rotateOutput`, keeping ceil(L/10)+2 of them. The recorder code is still there but nothing reaches it.

**Follow mode:** the recorder eases the crop box toward the mouse by real time (`followEaseFor` with frame timestamps), and repeats frames at the full rate while it's still moving. The cursor ring is drawn by `drawCursorRing`. The second file is the full-screen Fit render from `fullMuxer`.

## 7. Testing (Linux harness, in the cloud workspace)

Everything needed to rebuild the rig is in the repo: `Tests/dev/` holds the harness sources, scenes, stub macOS headers, audio tests, fake screenshots, and a README with the exact build commands. The paths below are the ones used in the original sessions.


- **UI harness:** `/home/claude/uiharness`. ASan build in `/home/claude/uiasan`.
  - `harness.cpp` uses `#define private public` and stubs the macOS bits.
  - `./harness` renders the default scenes; `./harness mock` renders the full mockup set to `/tmp/mock`; `./harness m13` renders the v0.5.13 mockups to `/tmp/m13` and runs the undo self-test; `./harness perf` runs the performance checks.
  - Flags: `uiharness/flags.txt`.
  - **After any header change, rebuild every non-JUCE object:** editor, processor, harness, widgets, stylepanel, ipc. Stale .o files have caused fake crashes twice.
  - Link: `g++ -o harness *.o -lfreetype -lfontconfig -lpng -lz -lpthread -ldl -lrt`.
- **Audio/muxer tests:** `/home/claude/audiotest`, linked against the static FFmpeg in `/home/claude/ffbuild`. Copies are in `Tests/`.
  - `stress`: audio bit-exact under load and pause, plus the late-video case.
  - `replay`, `reburn`, `fmt` (MKV / FLAC / MP3), `cursor`, `soak` (memory), `bench`, `thr`.
  - Example build: `g++ -std=c++17 -O1 <flags> test.cpp Source/DSP/AudioRingBuffer.cpp Source/Recorder/{AudioReceiver,FFmpegMuxer,EffectsEngine,ClipTools}.cpp uiharness/{juce_*.o,sheenbidi.o} ffbuild/lib*/lib*.a -lfreetype -lfontconfig -lpng -lz -l:libbz2.so.1.0 -llzma -lpthread -ldl -lrt`.
- **Unit tests:** `Tests/layout_test`, `compositor_test`, `effects_test`, `reactive_fx_test`, `session_detect_test`, `visualizer_render_test`.

## 8. Open items / ideas

- **Test v0.6.3 on the Mac** (TESTING.md "New in v0.6.3": A/V sync), then v0.6.2 / v0.6.1 items. If the log shows the start takes seconds, find out why (could be worth making the start faster too). v0.6.0 builds and runs on the Mac; the user saw the EXTRA features working (lower third, Vinyl, camera bubble).
- **EXTRA drop 2 (next):** REFRAME window in DawBSRecorder (reads `- MOUSE.json`, re-crops `- FULL SCREEN.mp4` into any shape, adds camera + voice), and auto captions (whisper.cpp "Fast" model, SRT + burn-in at reframe export, a review list to fix words).
- **Test v0.5.15 on the Mac:**
  - MIC from a Bitwig track (sidechain chooser on DawBS's device; NOT ROUTED / ROUTED / SIGNAL).
  - MIC from a specific interface input.
  - The skin is remembered.
  - The Follow lag fix and the cursor-sized highlight (v0.5.14).
- **Dead code to delete once there's a Mac compile to check against:**
  - the recorder's instant-replay code (ReplayTimer, `replay_save`, `rotateOutput` users);
  - `RegionSelectorWindow` (region capture is no longer offered);
  - `ReactiveFx` word pop (always off);
  - the title card and fades in the muxer.
- **Ideas the user has seen but not asked for:**
  - a live mic level meter;
  - a Windows port (plan in the chat: swap ScreenCaptureKit → Windows.Graphics.Capture, VideoToolbox → FFmpeg NVENC/QSV/AMF/MF, shm → CreateFileMapping, Carbon hotkeys → RegisterHotKey, AVFoundation → Media Foundation; VST3 + CLAP; CI build on GitHub Actions like Gullay's). The user said "DON'T BUILD IT" for now.
- Confirm DAW undo in Bitwig and Ableton, the user's DAWs (he also has FL Studio projects).
- MP3 export depends on Homebrew FFmpeg having LAME. Not tested on the Mac yet.
- Possible next steps: rename the "Edit step" parameter if a host shows it oddly; allow naming saved marks; let the user save their own presets.

## 9. GitHub, website and manual

**Repo:** https://github.com/dans314/dawbs. It has the full history, including the original DawCast commits.
- The Claude GitHub app has **no push access** to it, so the user pushes himself by double-clicking `Mementos/DawBS/Push DawBS to GitHub.command`. That script fetches any missing early history (`--unshallow`) first, then runs `git push -u dawbs main`.
- To ship a new version there: update the drive copy (section 2), then have the user run the script.

**Website:** https://dans314.github.io/dawbs/
- It's a single page, `docs/index.html`, styled as a sibling of the Gullay page (dans314.github.io/gullay): haint palette, Barlow Condensed italic caps like the plug-in's labels, Atkinson Hyperlegible body text, and the window shown inside a camera viewfinder with a live REC badge.
- It's served by GitHub Pages from `main` → `/docs` (`docs/.nojekyll`). The user turns this on once under Settings → Pages.
- The screenshots in `docs/images/` are rendered by the UI harness (`./harness site` → `/tmp/site`, then converted to JPG). The skins montage uses ImageMagick `montage`.

**Manual:** `MANUAL.md` is the source, and `docs/DawBS-Manual.pdf` is rendered from it.
- To rebuild the PDF: run `pandoc -f gfm` → HTML with the print CSS (cover, haint headings, Inter body), then `google-chrome --headless --print-to-pdf`. The build steps are in the session notes. Update the manual whenever features change.
- `README.md` is DawBS's own, with a "Built on" section that credits DawCast. The upstream-only files (AGENT.md, the old README, Makefile, Sonar/CI configs, docs/compatibility.md, and the unused Catch2 test target in CMake) were removed on 2026-11-26; they're still in the git history.
