# DawBS v0.6.5 — test list

## New in v0.6.5: check first (Follow + performance)

1. **The build is now Release** (optimised). Run `Build DawBS.command` as usual, quit and reopen Bitwig, footer **v0.6.5**.
2. **Follow:** try Slow, Medium and Fast. The frame should ease into motion and ease out (no snap at the start, no shaking while you hover), and a slow drift should glide, not step. Fast should still keep up with quick mouse moves.
3. **CPU:** in a heavy session, compare Bitwig's DSP meter with DawBS on the master, window closed, before and after (close the DawBS window while you mix: it does less then).

## New in v0.6.4 / v0.6.3: check first (sound / picture sync)

0. **Quit Bitwig completely after installing, then reopen it.** Bitwig keeps the old plug-in loaded until it restarts. The footer should read **v0.6.4**. If the plug-in and recorder don't match, DawBS now says "DawBS was updated: quit and reopen your DAW".
1. Record 20–30 s while you click Bitwig's play or solo buttons on a kick (any preset). In the take, the kick should start on the frame where you click, not bars earlier.
2. Try it with a heavier setup too (camera bubble, Collect All, brand intro).
3. After a take, `~/Library/Logs/DawBS/recorder.log` has a line "audio opened … ms after record was pressed". Send it if anything is still off: it shows how long the start took (the sound is lined up either way now).

## New in v0.6.2: check first

1. **EXTRA → SAFE ZONES** (bottom of the tab). Off: the dashed guides disappear, and text, @handle and bubble move to their normal spots in the output preview and in a test take. On: back as before. The note mentions the areas are estimates.
2. **EXTRA spacing:** less empty space between BRAND KIT and COLLECT ALL.

## New in v0.6.1: check first

1. **MIC → GAIN** (Record page, under DUCK): drag it, record a few words, and check your voice is louder / quieter in the take. Double-click resets to 0 dB. Works for both a DAW track (sidechain) and an audio input.
2. **SHORTCUTS** is now at the bottom of the EXTRA tab. Pick Ctrl+Opt and check Control + Option + R still starts a take.
3. **Preview column text** is bigger: the hint under LIVE PREVIEW, OUTPUT's size / FPS / codec / POST TO lines, and the REC / BIGGER PREVIEW links. Nothing should overlap.
4. **Safe zones:** Export → POST TO → each vertical app. The dashed box should look centred, with a notch at the lower right where the buttons are. Put the camera bubble top-right: it sits as close to the right edge as a top-left bubble does to the left. Bottom-right: it stays clear of the buttons.
5. **BIGGER PREVIEW → SIZE S / M / L.** L gives the output two thirds of the window. Close and reopen: it remembers. The window should open taller than before.

## New in v0.6.0: check first

The EXTRA page (4th tab) and four new visuals. Most of this was built and tested on Linux; the macOS parts (camera background, click polling, voice file) are untested until your Mac build.

1. **CLICKS → Ripples.** Record a take and click around. A white ring should grow and fade where each click lands (0.45 s), in Focus, Follow and Fit. No permission prompt should appear.
2. **CAMERA BG** (turn on the camera bubble first).
   1. **Blur:** you stay sharp, the room goes soft, in the output preview and the take.
   2. **Remove:** the room disappears and the screen shows through the bubble.
   3. **Layers → SHAPE → Cutout:** just you, no circle or ring. Picking Cutout switches CAMERA BG to Remove.
   4. **Replace:** try a swatch colour, then IMAGE with a photo.
   5. If you have CAMERA FILE / COLLECT ALL on, the camera's own file should still show the plain room.
   6. If it's slow or glitchy, note your Mac model and send recorder.log.
3. **BRAND KIT.**
   1. Click NO KIT → New kit… Fill in name, tagline, @handle and socials. LOGO → *Use my MARK logo* or *Add a logo* (try a transparent PNG). Save.
   2. **Preview intro + end card** plays both in the output preview.
   3. Record about 10 s with LOWER THIRD, INTRO and END CARD on. The file should start with the 1.6 s intro (silent), then the take, with the lower third sliding in at 1 s and leaving at 7 s, then the 4 s end card (silent).
   4. Check the sound is in sync with the picture after the intro.
   5. Quit and reopen: the kit is still there, in a new project too.
4. **COLLECT ALL.** Off by default. Apply **Long cook-up session**: it turns on. Record with the camera bubble and MIC from an audio input. Next to the take you should get `- FULL SCREEN.mp4`, `- CAMERA.mp4`, `- VOICE.wav` and `- MOUSE.json`.
5. **New visuals** (Layers → VISUAL): Terrain, Vectorscope, Vinyl, Colour glow. Check each moves with the music. Vectorscope: a mono track is a vertical line, a wide pad spreads it out.
6. **Presets with Collect All:** YouTube tutorial, Long cook-up session, Mixing walkthrough + face cam, Tutorial / bug report. Hover them: the list says "Collect all: on".

## New in v0.5.15: check first

0. **MIC is on the RECORD page now**, between START and SHORTCUTS. The Export page no longer has it.

1. **MIC from a Bitwig track.**
   1. Record → MIC → **From a DAW track (sidechain)**.
   2. In Bitwig, on DawBS's device on the master, pick your vocal track in the sidechain chooser.
   3. The MIC button should change from NOT ROUTED to ROUTED, and to SIGNAL when you speak.
   4. Record, talk over a loop, and check the take: your voice is on top and the loop dips while you talk.
   - Keep the vocal track's own output out of the master, or the voice is ducked and doubled.
   - Your DAW's playback isn't changed, only the recording.
2. **MIC from an interface input.** Under your interface, the MIC menu now lists each input (Input 1, Input 2, ...). Pick the one your mic is on and record a take.
3. **Skin is remembered.**
   - Pick a skin, close the project, reopen it (or add DawBS to a new project): the same skin comes back on every control.
   - A first install starts as **Haint Blue** (renamed from Haint).
   - If it ever doesn't stick, send plugin.log: it now notes when the settings file can't be saved.


## New in v0.5.14: check first

1. **Follow keeps up with the mouse.**
   - **The cause:** the frame used to trail the mouse by about 1.5 s. While the screen was still, macOS sent only about 10 frames a second, and the frame moved one small step per frame.
   - **The fix:** it now moves by real time, and DawBS keeps frames coming at the full rate while the frame is catching up.
   - **Speeds:** Slow settles in about 0.75 s, Medium (the default) in about 0.3 s, and Fast in about 0.15 s.
   - **Dead zone:** the area where small mouse moves don't move the frame is also smaller.
   - **To check:** record in Follow, flick the mouse across the screen and stop. The frame should land on it right away, in the video and in the output preview.
2. **HIGHLIGHT MOUSE is cursor-sized.** The ring sits over the arrow and is just a little bigger than it, at any zoom.
3. **MIC (Export page).**
   - Pick your mic, record a take while you talk over a loud loop, and check the take: your voice should be on top, and the loop should drop while you talk (Medium is −12 dB) and come back about half a second after you stop.
   - Try DUCK Off / Light / Heavy, and Mic level +6.
   - The first take asks for Microphone permission for DawBSRecorder, and the orange mic dot should show only while recording.
   - The voice is in the video, the WAV/FLAC/MP3, the full-screen file and the trimmed copy.
   - Undo covers the mic settings too. Rebuild both parts: the recorder needs the new microphone permission.
4. **Instant replay is removed.** The REPLAY row, the BUFFERING / STOP BUFFER states and the two replay presets are gone, so there are now 17 presets. The record button always records.


## New in v0.5.13: check first

1. **Undo / redo.**
   - Change a few settings, then:
     - use your DAW's Undo (Cmd+Z with the DAW focused), or
     - press **UNDO** / **REDO** in the footer, or
     - press Cmd+Z / Shift+Cmd+Z with the DAW BS window focused.
   - Each settled change is one step. A drag or typing burst counts once.
   - DAWBS shows up in the DAW's parameter list as "Edit step (undo)". Don't automate it; automation playback of it is ignored anyway.
   - If your DAW's undo doesn't pick it up, the footer UNDO always works. Tell me which DAW and I'll adjust.
2. **SOURCE order:** Screen / DAW / Window / Camera. Screen is first because it's the default.
3. **TITLE is removed** from Layers. Old projects no longer burn in a title card.
4. **OVERLAY** has two labelled groups split by a dashed line:
   - **SOURCE** (Off / Camera / Image / Video), with the camera or file just under it.
   - **SHAPE**, **SIZE** and **CORNER**. These dim when the overlay is off.
5. **MARK → SAVED ▾:**
   - **Save this mark** stores the text, logo, corner or dragged spot, and opacity. Saving the same name again replaces it.
   - Load any saved mark in any project.
   - **New projects start with** picks the mark that new plugin instances get automatically.
   - **Remove** deletes a saved mark.
   - Marks live in ~/Library/Application Support/DawBS/DawBS.settings.
6. **PRESETS** now opens a panel instead of a plain menu.
   - Hover a preset for "Good for" plus every setting it changes: shape and pixels, framing, codec, file type, MB per minute, audio, extra files, visual, and so on.
   - Click to apply.
   - There are 8 new **NO CAMERA** presets: Tutorial / bug report (max zoom + everything), Beat breakdown 9:16 (Spectrogram), Square loop clip 1:1 (Pulse), Arrangement tour 16:9, Ferrofluid vibe clip 9:16, Long live set (2 min replay, FLAC), Mix review 16:9 (lossless audio), Quick share (small file).
   - Picking a no-camera preset turns a camera bubble off.


## New in v0.5.12: check first

1. **PRESETS ▾** (footer, left of SKIN): 11 setups. Each one sets Record + Layers + Export in one go.
   - **#1 "16:9 Follow + every export":** 16:9 Follow with the mouse highlight, plus the full-screen file, camera file, WAV, trimmed copy and MKV + MP4, all in one folder.
   - The other 10: TikTok / Reels beat clip, All 3 apps, Instagram feed post (4:5), YouTube tutorial (full screen), Long cook-up session, Plugin / sound design close-up, Mixing walkthrough + face cam, Jam session (replay 60 s), Light mode (older Macs), Edit-ready master (ProRes).
   - After you pick one, the note under the output preview says what it set.
2. **SOURCE** now starts on **Screen** for new instances. Saved projects keep their own choice.
3. **HIGHLIGHT MOUSE** (Record → Framing, shows with Follow): a soft haint-blue ring around your cursor in the video and the preview.
4. **Layers page now holds the text controls too**, so there are three tabs: Record / Layers / Export. **GRID → SNAP LAYERS TO GRID**: dragged bubble, caption, visual and watermark snap to a 12×12 grid (thirds, quarters, centre). The grid shows while you drag.
5. **FADE is removed.**
6. **Export page:**
   - **FILE TYPE:** MP4 / MKV / MKV + MP4. MKV survives a crash but Instagram, TikTok and QuickTime don't take it. "MKV + MP4" also makes an upload-ready MP4 copy. Hover each button for details.
   - **AUDIO:** Off / WAV / FLAC / MP3 320. FLAC is 24-bit lossless at about a third of WAV's size. MP3 is 320 kbps.
   - Check that one take of each plays, especially MP3; it needs FFmpeg's LAME encoder, and Homebrew's FFmpeg includes it. Without it DawBS keeps the WAV, and recorder.log says so.
7. **Audio sync fix** (nothing to click): audio that arrived before the first screen frame used to be shifted onto the start of the video, putting the whole take's sound late by that gap (usually a few tens of ms). It's now trimmed, so sound and picture line up from frame one. Clap or hit a snare on camera at the start of a take and check it lands on the hit.
8. **Bigger audio buffer** between plugin and recorder: 1.4 s → 5.5 s, so a busy Mac can stall the recorder longer without a dropout. Rebuild **both** the plugin and DawBSRecorder; the shared-memory name changed so an old recorder can't attach to the new layout.

## New in v0.5.11: check first

1. **Replay works differently now, and goes up to 2 min.** Export → REPLAY: pick 30s / 60s / 2 min.
   1. Tap the big button. That **starts** the buffer; it no longer starts by itself.
   2. The band shows "0:12 / 0:30" as it fills.
   3. Tap again whenever something good happens to **save** the last part. Saves in the first 3 s are refused instead of making a tiny file.
   - Temp disk while buffering (1080×1920 60 fps): High ≈ 95 MB (30 s), 145 MB (60 s), 240 MB (2 min). Max ≈ 430 MB at 2 min, Small ≈ 85 MB. Freed when you stop, and leftovers from a crash are cleaned on the next launch.
   4. "STOP BUFFER" under the button ends it.
   - Your earlier 0.6 s replay file came from the old auto-start: the buffer started when you picked a length, so the next tap saved instead of starting.
2. **Live preview while recording:** "REC: LIVE ▾" next to BIGGER PREVIEW gives Live / Freeze / Off.
   - Freeze keeps the last picture. Off shows nothing.
   - Both stop the recorder's preview capture for the take, saving CPU and memory, and it comes back when you stop.
3. **FOLDER** (Export): "PUT A TAKE'S FILES IN ONE FOLDER" (on by default). A take that makes several files (WAV, camera, full screen, trimmed copy, per-app versions) goes into a folder named after the take.
4. Renames: **SHORTCUTS** (was KEYS), **ADDITIONAL EXPORTS** (was EXTRAS). **POP** is removed from the Text page.
5. **Performance** (nothing to click; it should just feel lighter):
   - Screen scaling and colour conversion run on several cores. The video is identical, and it measured about 33% faster per frame here.
   - Ferrofluid and Ring draw 2-4x faster.
   - The output preview caches the screen picture and text, so redraws take about half the time.
   - The window no longer redraws everything once a second while recording.
   - The caption and title layers use a fraction of the memory.

## New in v0.5.10: check first

1. **File names use your project's name, including in Bitwig.** Open a **saved** project, open DawBS and wait about 5 s. The NAME field's grey placeholder should read "<Project> <BPM>BPM - DAWBS". Record a short take and check the file name.
   - The recorder tries the DAW's window title first, then the files the DAW has open inside its project folder, then the newest project file of that DAW type saved since the DAW was launched.
   - A project that has never been saved is still "Untitled Session".
   - If the name is wrong or missing, run "Collect DawBS Logs.command". recorder.log has a "session name ... from ..." line that shows what was found and where.

## New in v0.5.9: check first

1. **Follow + full screen:** with FRAMING on Follow, "ALSO SAVE THE FULL SCREEN" (on by default) saves a second file, "<name> - FULL SCREEN.mp4". It's the whole screen (Fit, no text or bubble) with the same audio, lined up with the Follow version for editing in post. Pausing pauses both files.
2. **POSITION** is the old CROP X/Y (where the frame sits). **CROP** is new: L / R / T / B trim the captured picture's edges, e.g. Bitwig's toolbar. The live preview, Follow, the video and the full-screen file all use the trimmed picture. Double-click a slider to reset it.
3. **Watermark drag:** drag the @handle / logo anywhere on the output preview. Picking a corner snaps it back.
4. **REACT is gone** (Bounce, Punch, Tint, Sparks removed). Word pop (Text → POP) and Spectrogram stay.
5. **Bigger output preview**, with smaller text in a column beside it.
6. **SKIN** (footer): 10 skins with a light and a dark mode each, haint blue kept as the highlight everywhere. Your pick is remembered for every project.
7. **Meter:** turns red while the signal clips (and stays red about 1.5 s).
8. **FILE** is ordered smallest → largest: H.265 MP4 (= HEVC), H.264 MP4, ProRes MOV. Hover any FILE, FPS or SIZE button for a short explanation.
10. **Camera logo** under the DAW BS wordmark. Button labels shrink to fit instead of showing "...".
9. **START** row = count-in (Now / 3s / 5s / 10s) + DAW SYNC (was AUTO).

## New in v0.5.8: audio-reactive extras (check first)

All of these follow your track live in the OUTPUT preview, and land on the beat in the video. They use the VISUAL colour.

1. **Layers → REACT:**
   - **BOUNCE:** the camera bubble swells about 12% on every kick. It needs the camera, image or video overlay on.
   - **PUNCH:** the screen zooms in about 4.5% on kicks and about 16% when the track drops (a quiet part going loud). Captions and the bubble don't zoom. The old Punch crashed, so please give this one a long take. It passed a memory-checker stress run here.
   - **TINT:** the screen washes towards the colour with the bass.
   - **SPARKS:** a burst of particles on every hit.
2. **Layers → VISUAL → Spectrogram:** a scrolling waterfall of the spectrum.
3. **Text → POP → WORDS POP IN ON THE BEAT:** the caption appears one word per hit, words already in their final spots. The preview loops it so you can see it. It isn't available with POST TO: All 3 (those versions get the full caption).

## New in v0.5.7: check first

1. **Record button colours:** red and blinking while recording, yellow and pulsing while paused, white the rest of the time (including the count-in).
2. **GAIN knob** under the meter: a big white knob. Drag up/down; double-click resets it to 0 dB. LIMIT sits next to it.
3. **SPEED** (Record → Framing) only appears when Follow is selected.
4. **Export → FILE:** H.264 MP4 / HEVC MP4 / ProRes MOV. **FPS:** 60 or 30. **SIZE:** Small / Medium / High / Max, with a per-minute file-size estimate under it (at 1080×1920 60 fps H.264: Small ~34, Medium ~58, High ~95, Max ~170 MB/min). HEVC is about a third smaller at the same look. 30 fps halves the size.
   - Try one HEVC take and check that it plays in QuickTime and on your phone. If HEVC can't start, DawBS falls back to H.264 on its own.
5. **Camera bubble in a bottom corner** now sits just above the app's bottom bar, not 35% up the screen. Captions still keep the full safe area. Dragging the bubble puts it exactly where you drop it.
6. **VISUAL** is now a menu: Bars, Mirror, Wave, Pulse, Ring, Ferrofluid.
   - Pulse: the frame edge glows with the level and flares on every hit, including synth stabs and snares, not just kicks.
   - Ferrofluid: Bottom = a liquid mound with spikes; Middle/Top = a floating blob.
7. **Bigger output preview** on the left, with shorter hint text.
8. **Font menu** (Text page) and the other menus are light with dark text now.
9. **Captions default to no black box** (soft shadow instead). Turn the box back on in STYLE if you want it.

## New in v0.5.6: check first

1. **Count-in from the shortcut keys.** With COUNT IN set to 3/5/10 s, press the record shortcut with the plug-in minimised. You should hear a tick each second before it starts. Press it again during the count to cancel.
2. **KEYS in plain text.** Record page → KEYS: the hint under each preset spells the keys out (e.g. "Control + Option + R = record / stop").
3. **Drag things on the preview.** Drag the camera bubble, the bar graph and the caption around the preview. They stay where you drop them in the recording. Picking a CORNER again snaps the bubble back to that corner.
4. **GAIN + LIMIT** (meter band). If the meter shows CLIP, turn GAIN down or leave LIMIT on. LIMIT keeps peaks under -0.5 dB. Your last take peaked at about +2.5 dB over full scale, which is where the distortion came from.
5. **Follow mouse with the camera on.** The preview should glide smoothly now, not jump.
6. **Follow SPEED** (Record → Framing): Slow / Medium / Fast.
7. **POST TO** (Export page): pick where the clip goes. The shape follows automatically:
   - TikTok, Reels, Shorts, Story, Any vertical app, All 3 → 9:16.
   - Instagram post → 4:5. Text and the bubble stay inside the 3:4 profile-grid crop.
   - YouTube video → 16:9.
   Picking a format tile also switches POST TO to a matching place.

## New: global shortcuts (work with the plug-in window minimised)
- **⌃⌥R** (Control + Option + R) starts and stops recording. If Replay is on, it saves the replay instead.
- **⌃⌥P** pauses and resumes.
- You'll hear "Tink" on start or resume, "Pop" on stop, and "Morse" on pause.
- Change the keys in Record > KEYS: ⌘⌥ R/P, F13/F14, or Off.
- Test: minimise the DawBS window, press ⌃⌥R, play, press ⌃⌥P, wait, press ⌃⌥P again, then ⌃⌥R.

## Audio
- Audio is now encoded with Apple's AAC encoder at 256 kb/s (it was FFmpeg's built-in one at 192).
- The whole audio path is tested bit-exact under heavy video load, with stalls and with pause.

## Fixed in this build: check first
- **Audio:** record a simple lead for 30+ s (with the camera bubble on too). It should sound exactly like Bitwig, with no garble. This was a bug in the last build, now tested bit-exact under heavy load.
- **Camera + Follow together:** the take should be smooth.
- **Free format:** tap FREE, type 1600 × 1000, record. Then tap DRAW › and drag a box on the live preview. The output takes that shape and crops exactly to it.
- **Centring:** on 9:16 with Place = Center, the caption should sit at the true middle of the frame.
- **Camera file:** turn on Export > Camera, use the camera bubble, and record. You should also get `… - CAMERA.mp4`: the plain camera with the same audio, for editing.
- **Size menu:** pick sizes from SIZE in the footer.


**Rebuild first:** quit your DAW, then double-click **Build DawBS.command** in `Mementos/DawBS`.

- The script removes the old DawCast plug-ins, so your DAW only shows **DawBS** after you rescan.
- Old sessions that used DawCast will show it as missing. Add DawBS to the master instead.
- macOS asks once for Screen Recording permission for **DawBSRecorder**. Allow it, wait a few seconds, then press record again.

If something breaks, double-click **Collect DawBS Logs.command** and send me the result.

## Window
1. **Scaling:** drag the bottom-right corner. Everything should scale together. Close and reopen the plugin and it should remember the size.
2. **Bigger preview:** click **BIGGER PREVIEW**. The window has the normal red / yellow / green buttons (close, minimise, zoom) plus a CLOSE link. Drag the focus box there and the plugin window should follow.

## RECORD
3. **Two screens (laptop + external):** put Bitwig on the external monitor.
   - **DAW** should record Bitwig there, not the laptop screen.
   - **Screen:** tap it again, or the line under it, and pick a screen. "The screen your DAW is on" is the default.
   - **Window:** pick Bitwig's main window, then leave it still (nothing playing) for 10 s. The take should still record at full length.
4. **Follow:** choose Follow. The box zooms in to 60% by itself.
   - Move the mouse around the screen Bitwig is on. The box should follow up, down, left and right, in the preview and in the file.
   - Move the mouse to the other screen. The frame should hold where it was.
   - Scroll on the preview to change the zoom. Smaller means more room to move.
5. **Snap:** with Focus, turn on SNAP. A grid appears, and the box and sliders jump to eighths and thirds of the screen. Zoom moves in 5% steps.
6. **Crop X / Y:** move the sliders and the box should move. Double-click a slider to centre it.
7. **Count in:** try 3, 5 and 10 s, and tap during the countdown to cancel.
8. **Pause / Resume:** the timer should hold, and the file should skip the paused part.
9. **Camera:** pick Camera.
   - If macOS asks for camera access, the panel says so and the prompt comes to the front. Click Allow.
   - The FaceTime preview should appear within a few seconds. If it doesn't, run **Collect DawBS Logs.command**.

## LAYERS
8. **Overlay Camera:** test the shape, corner and S/M/L size.
9. **Overlay Image:** pick a PNG or JPG. It should show in the preview and in the file.
10. **Overlay Video:** pick a short MP4 or MOV. It should loop in the bubble, without sound.
11. **Visual and Mark:** same tests as before.

## TEXT
12. **Long caption:** type 3+ lines on a 9:16 output. It should wrap and shrink to stay inside the dashed safe area. Try Top, Center and Bottom.

## EXPORT
13. **Apps:** pick TikTok, then Reels, then Shorts. The dashed safe area and the shaded app UI in the output preview should change, and the text and bubble should move to stay clear.
14. **All 3:** record about 20 s on 9:16 with a caption.
    - The panel should say it's making the app versions.
    - You should get `… - TIKTOK.mp4`, `… - REELS.mp4` and `… - SHORTS.mp4`. Each has its own text placement but the same picture and sound.
15. **Name:**
    - Leave it empty. Files should be named like `My Session 140BPM - DAWBS.mp4`, taken from your project name and the DAW tempo.
    - Type your own name. Files should use exactly that name.
    - A second take with the same name should get ` (2)` added.
16. **Audio WAV:** turn it on and record. A `.wav` with the same name should appear. It should be 24-bit and the same length as the video, with paused parts left out.
17. **Replay 30 s:** with WAV on, tap to save. You should get `… - REPLAY.mp4` plus a `.wav`.
18. **Trim 5 s:** record about 2 minutes. Play for a bit, stay silent for 30+ s, then play again.
    - After you stop, you should also get `… - TRIMMED.mp4`, plus a `.wav` if WAV is on. The long silence should be gone, except 5 s before the music comes back in. The full take is still there untouched.
    - The panel should say how much silence was cut.
    - A take with no long silences should say "nothing cut".

## Known limits
- Trim cuts on video keyframes (every 2 s), so a cut can keep up to 2 s more than the setting.
- Trim counts anything quieter than about -50 dB as silence.
- Pause isn't available in replay mode, because replay already records continuously.
- All 3 always saves H.264 MP4 (no ProRes).
- A video overlay has no sound in the clip.
- Session names come from the DAW's window title or project file. If the name comes out wrong, type your own in Name.
