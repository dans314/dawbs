# Development test rig (Linux)

This is everything used to test DawBS without a Mac. Claude rebuilds it here in a fresh cloud session. Paths below assume this layout:

- `~/juce` — JUCE 8 (`git clone --depth 1 https://github.com/juce-framework/JUCE ~/juce`)
- `~/ffbuild` — FFmpeg 7.1, static, minimal:
  `./configure --disable-everything --disable-programs --disable-doc --disable-x86asm --enable-encoder='mpeg4,aac' --enable-decoder='mpeg4,aac' --enable-muxer='mp4,mov,mpegts' --enable-demuxer='mov,mpegts' --enable-parser='mpeg4video,aac' --enable-protocol=file --enable-bsf=aac_adtstoasc && make -j`
- `~/ffmkv` — the same, plus MKV / ADTS (for `fmt.cpp`, `cursor.cpp`):
  add `matroska,adts` to the muxers and `matroska,aac` to the demuxers.
- `stub/` — fake macOS headers (CoreFoundation, CoreMedia, CoreVideo, mach, ApplicationServices) so the plug-in's sources compile on Linux.

## UI harness (`uiharness/`)

- `harness.cpp` builds the real plug-in processor and editor, with `#define private public` and stubbed shared memory, launcher and session name.
- `mock.inc`, `mock13.inc` and `perf.inc` hold the scenes.
- Compile flags are in `flags.txt`. `config.h` sets the JUCE module options; fix the paths in `flags.txt` and `config.h` for your checkout.

```bash
F="$(cat flags.txt) -g"   # add -fsanitize=address,undefined for the ASan build
# JUCE modules once: juce_core, juce_events, juce_data_structures, juce_graphics (+ _Harfbuzz),
# juce_gui_basics (+ _2.._5), juce_audio_basics, juce_audio_formats, juce_audio_processors (+ _headless),
# and SheenBidi (sheenbidi.o), each:  g++ $F -c ~/juce/modules/<m>/<m>.cpp -o <m>.o
g++ $F -c ../../../Source/PluginEditor.cpp -o editor.o
g++ $F -c ../../../Source/PluginProcessor.cpp -o processor.o
g++ $F -c ../../../Source/UI/Widgets.cpp -o widgets.o
g++ $F -c ../../../Source/UI/TextStylePanel.cpp -o stylepanel.o
g++ $F -c ../../../Source/DSP/IPCClient.cpp -o ipc.o
g++ $F -include ../../../Source/UserPrefs.h -c harness.cpp -o harness.o
g++ -o harness *.o -lfreetype -lfontconfig -lpng -lz -lpthread -ldl -lrt
```

**Rebuild every non-JUCE object after any header change.** Stale objects caused fake crashes twice.

| Run | Does |
|---|---|
| `./harness` | default scenes |
| `./harness mock` | full mockup set → /tmp/mock |
| `./harness m13` | v0.5.13+ mockups + the undo self-test → /tmp/m13 |
| `./harness site` | GitHub-page screenshots → /tmp/site (convert to JPG into docs/images) |
| `./harness sidechain` | MIC from a DAW track: ducking, voice level, DAW output untouched |
| `./harness skinpref` | the saved skin applies on open |
| `./harness perf` | paint timings |

## Audio / muxer tests (`audio/`)

These are standalone programs, linked against the recorder sources and the static FFmpeg, for example:

```bash
S=../../../Source; FF=~/ffbuild; U=../uiharness   # (JUCE .o files from the harness build)
g++ -std=c++17 -O1 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -include $U/config.h -I ~/juce/modules -I $S -I ../stub -I $FF \
  stress.cpp $S/DSP/AudioRingBuffer.cpp $S/Recorder/AudioReceiver.cpp $S/Recorder/FFmpegMuxer.cpp $S/Recorder/EffectsEngine.cpp \
  $U/juce_core.o $U/juce_core_CompilationTime.o $U/juce_audio_basics.o $U/juce_events.o $U/juce_data_structures.o \
  $U/juce_graphics.o $U/juce_graphics_Harfbuzz.o $U/sheenbidi.o \
  $FF/libavformat/libavformat.a $FF/libavcodec/libavcodec.a $FF/libswscale/libswscale.a $FF/libswresample/libswresample.a $FF/libavutil/libavutil.a \
  -lfreetype -lfontconfig -lpng -lz -l:libbz2.so.1.0 -llzma -lpthread -ldl -lrt -o stress
```

- Add `$S/Recorder/ClipTools.cpp` (and `juce_audio_formats.o`) for `replay`, `fmt`, `cursor` and `reburn`.
- `mic_duck_test.cpp` needs `$S/Recorder/MicInput.cpp` and `juce_audio_devices` compiled with `-DJUCE_ALSA=0 -DJUCE_JACK=0` (no ALSA headers), plus the gui_basics objects.
- `lag.cpp` compares the old and new Follow easing, and `ring.cpp` draws the mouse-highlight ring against an arrow (PPM output). Both need only `Source/`.

Expected results: AUDIO STRESS PASS, CURSOR PASS, MIC DUCK PASS, SIDECHAIN PASS, and a replay duration of about 30 s.
