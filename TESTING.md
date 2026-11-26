# DawBS v0.5 — test list

**Rebuild first:** quit your DAW, then double-click **Build DawBS.command** in `Mementos/DawBS`.

- The script removes the old DawCast plug-ins, so your DAW only shows **DawBS** after you rescan.
- Old sessions that used DawCast will show it as missing. Add DawBS to the master instead.
- macOS asks once for Screen Recording permission for **DawBSRecorder**. Allow it, wait a few seconds, then press record again.

If something breaks, double-click **Collect DawBS Logs.command** and send me the result.

## Window
1. **Scaling:** drag the bottom-right corner. Everything should scale together. Close and reopen the plugin and it should remember the size.
2. **Bigger preview:** click **BIGGER PREVIEW**. A separate window opens with a large live view and output. Drag the focus box there and the plugin window should follow. Turn **SHOW APP UI** on and off.

## RECORD
3. **Source:** it should start on **DAW**, which records only your DAW's windows. Also try Screen, Window and Camera.
4. **Crop X / Y:** with Focus framing, move the sliders. The box should move the same way, and dragging the box should move the sliders. Double-click a slider to centre it.
5. **Count in:** set 3 s, 5 s, then 10 s. The band should count down and then record. Tap during the countdown to cancel. Instant should start right away.
6. **Pause:** while recording, tap **PAUSE**, wait 5 s, then **RESUME**.
   - The timer should hold while paused.
   - The finished file should skip the paused part with no gap or desync.
7. **Auto:** press play in the DAW to start and stop to finish. This mode never counts in.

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
