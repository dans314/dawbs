# Tests

These are standalone test programs used during development. They aren't part of the CMake build: each one is compiled by hand against the sources, JUCE and a static FFmpeg, on Linux or macOS. [PROJECT_LOG.md](../PROJECT_LOG.md), section 7, has the build commands.

| File | Checks |
|---|---|
| `audio_stress_test.cpp` | Audio through the shared-memory ring and muxer stays bit-exact under CPU load, video stalls, pause/resume, and late first video |
| `memory_soak_test.cpp` | Memory stays flat over long takes |
| `replay.cpp` | Segment rotation in the muxer (for the removed instant replay; the recorder code is still there) |
| `reburn.cpp` | Per-app re-renders |
| `fmt.cpp` | MKV / MP4 containers, FLAC and MP3 export |
| `cursor.cpp` | Follow mode with the mouse highlight |
| `compositor_test.cpp`, `effects_test.cpp`, `reactive_fx_test.cpp`, `visualizer_render_test.cpp` | Crop, layers and visualizer drawing |
| `reactive_mux_asan_test.cpp` | The full compositing pipeline under AddressSanitizer |
| `mic_duck_test.cpp` | Mic resampling + clock-drift correction (10 min at ±120 ppm), pump stalls, tone quality, ducking depth and recovery |
| `layout_test.cpp` | Safe zones and caption placement |
| `session_detect_test.cpp` | Project-name detection |
| `bench.cpp`, `thr.cpp` | Per-frame timing and threaded scaling |
| `mock13.inc` | UI-harness scenes: mockups, the undo self-test, and the website screenshots |
