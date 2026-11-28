# Building DawBS on your Mac

DawBS needs macOS 12.3+ on Apple Silicon. For how to use it, see [MANUAL.md](MANUAL.md).

## 1. One-time setup

```bash
xcode-select --install       # Apple's command-line tools (the full Xcode app isn't needed)
brew install cmake ffmpeg    # FFmpeg 7.1 or newer
```

## 2. Build and install

Double-click **`mac/Build DawBS.command`**. It does the following:

1. Checks the toolchain and installs `cmake` / `ffmpeg` with Homebrew if they're missing.
2. Configures and builds in `~/DawBSBuild`, downloading JUCE 8 and clap-juce-extensions the first time.
3. Creates a self-signed **"DawBS Dev"** code-signing certificate in your login keychain, once. macOS ties Screen Recording permission to the recorder's signature, so a stable certificate means you only allow it once rather than after every build.
4. Signs the bundles and installs **VST3, AU and CLAP** into `/Library/Audio/Plug-Ins`. It asks for your password and removes any old DawCast copies.
5. Validates the AU with `auval`.

The full log is written to `build-log.txt` in the repo folder. The build ends with **BUILD_OK** or **BUILD_FAILED: <reason>**.

If macOS asks whether codesign may use the key, enter your login password and click **Always Allow**.

### By hand

```bash
cmake -S . -B ~/DawBSBuild -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release -DFFMPEG_PREFIX="$(brew --prefix ffmpeg)"
cmake --build ~/DawBSBuild --target DawCastPlugin_All DawCastPlugin_CLAP -j "$(sysctl -n hw.ncpu)"
```

The plug-in bundles end up in `~/DawBSBuild/DawCastPlugin_artefacts/Release/`. The CMake target names keep the original DawCast names; the products are called DawBS. To use a JUCE checkout you already have, pass `-DJUCE_PATH=/path/to/JUCE`.

## 3. First recording

1. Rescan plug-ins in your DAW and put **DawBS** last on the **master channel**.
2. Pick a preset (footer → **PRESETS ▾**) or set up Record / Layers / Export yourself.
3. Press the big record button. The first time, macOS asks for **Screen Recording** permission for *DawBSRecorder*. Allow it in System Settings → Privacy & Security, then press record again.
4. Press it again to stop. The clip lands in `~/Movies/DawBS` unless you chose another folder.

## When something goes wrong

Double-click **`mac/Collect DawBS Logs.command`**. It copies `~/Library/Logs/DawBS/*.log` and some system info (installed plug-ins, recorder signature, output folder) into `logs/` in the repo, so you can attach them to a bug report.
