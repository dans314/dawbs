# DawCast v0.4 — test list

Rebuild first: double-click **Build DawCast.command** on the Mementos drive, then rescan plugins in your DAW.
If something breaks, double-click **Collect DawCast Logs.command** and send me the file it makes.

## RECORD page
1. **Format and quality**: pick 9:16 at 1080p, record 10 s, and check the file is 1080×1920. Try 4K as well.
2. **Framing**:
   - Focus: drag the box and make sure the output matches it.
   - Follow: start recording and move the mouse around the screen. The crop should glide after it, and stay still while the mouse moves only a little.
   - Fit: the whole screen should be recorded with bars.
3. **Source**: test Screen, DAW, Window (the window picker should appear), and Camera (the camera picker should appear).
4. **Auto (start + stop with the DAW)**: turn it on, press play in your DAW, and recording should start. Press stop in the DAW and it should finish.
5. **Replay 30 s**:
   - The button should change to a rewind icon and the footer should say BUFFERING.
   - Play for about a minute, then tap the button. A clip of the last ~30 s should appear in the output folder.
   - Set Replay back to Off and the buffering should stop.
6. **Best part 15 s**: record about 1 minute with a quiet part and a loud part. You should get a second file, "… best 15s.mp4", taken from the loud section.

## LAYERS page
7. **Overlay Camera + Bubble**: the main recording is your screen and your face appears in the corner. Change the circle/box shape, the corner, and the S/M/L size.
8. **Overlay Split**: the screen should be on top and the overlay feed on the bottom. Try Overlay Window (for example a plugin window) and Overlay Screen.
9. **Visual**: test Bars, Wave, and Pulse, each at Bottom, Middle, and Top, with different colours. The visualizer should move with your track in both the preview and the file.
10. **Punch**:
    - Kicks: the picture should zoom in on each kick.
    - Beats / Bars: needs the DAW playing, and the zoom should land on the grid.
11. **Badges**: turn on BPM and type a key like "F# min". Both should appear at the top left.
12. **Mark**: type an @handle and/or pick a logo, then try each corner.

## TEXT page
13. **Caption**: test the caption text, font, STYLE panel, and place.
14. **Title**: type a title and choose 2 s. The video should open on the title card for 2 s, then fade into the recording.
15. **Fade 1 s**: the start should fade in. When you tap stop, the clip should keep going for 1 s while the picture and sound fade out.

## Known limits
- In replay mode, ProRes is turned off and H.264 is always used.
- Punch on Beats / Bars needs the DAW to report its tempo. Logic, Live, and Reaper all do.
