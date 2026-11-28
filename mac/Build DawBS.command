#!/bin/bash
# Builds DawBS (VST3 + AU + CLAP) and installs it.
SRC="$(cd "$(dirname "$0")/.." && pwd)"   # the repo this script lives in
BUILD="$HOME/DawBSBuild"          # build on the internal disk (codesign-safe)
LOG="$SRC/build-log.txt"
exec > >(tee "$LOG") 2>&1
export PATH="/opt/homebrew/bin:/usr/local/bin:/usr/bin:$PATH"
# Ignore any conda / custom compiler settings from the shell.
unset CC CXX CFLAGS CXXFLAGS CPPFLAGS LDFLAGS SDKROOT MACOSX_DEPLOYMENT_TARGET
step(){ echo; echo "==== $* ===="; }
fail(){ echo; echo "BUILD_FAILED: $*"; exit 1; }

echo "DawBS build started $(date)"
step "Toolchain"
sw_vers; uname -m
xcode-select -p || fail "Command Line Tools missing: run  xcode-select --install"
/usr/bin/clang++ --version | head -1 || fail "clang not found"
SDK="$(xcrun --sdk macosx --show-sdk-path)" || fail "macOS SDK not found"
echo "SDK: $SDK"
ls "$SDK/System/Library/Frameworks/ScreenCaptureKit.framework" >/dev/null || fail "SDK has no ScreenCaptureKit (update Command Line Tools)"
command -v brew >/dev/null || fail "Homebrew not installed"
for pkg in cmake ffmpeg; do
  brew list --versions "$pkg" || { step "Installing $pkg"; brew install "$pkg" || fail "brew install $pkg"; }
done
cmake --version | head -1
FF="$(brew --prefix ffmpeg)"; echo "ffmpeg: $FF"; ls "$FF/lib/libavcodec.dylib" || fail "ffmpeg libs missing"

step "Configure (downloads JUCE on first run)"
# Plain Makefiles + Command Line Tools (no Xcode app needed).
if [ -f "$BUILD/CMakeCache.txt" ] && grep -q "CMAKE_GENERATOR:INTERNAL=Xcode" "$BUILD/CMakeCache.txt"; then
  rm -rf "$BUILD"
fi
# Release (v0.6.5): optimised code, no debug checks. DawBS sits on the master
# of heavy sessions, and a Debug build costs several times the CPU.
cmake -S "$SRC" -B "$BUILD" -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/usr/bin/clang -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
  -DCMAKE_OSX_SYSROOT="$SDK" -DFFMPEG_PREFIX="$FF" || fail "cmake configure"

step "Build"
cmake --build "$BUILD" --target DawCastPlugin_All DawCastPlugin_CLAP -j "$(sysctl -n hw.ncpu)" \
  2>&1 | grep -vE "^\[ *[0-9]+%\] (Building|Linking)" ; [ "${PIPESTATUS[0]}" -eq 0 ] || fail "compile"

step "Stop any running recorders"
pkill -x DawBSRecorder 2>/dev/null && echo "stopped DawBS recorder(s)"
pkill -x DawCastRecorder 2>/dev/null && echo "stopped old DawCast recorder(s)"
true

step "Install to /Library/Audio/Plug-Ins (asks for your Mac password)"
ART="$BUILD/DawCastPlugin_artefacts/Release"
CLAP_SRC="$(find "$ART" -maxdepth 2 -name '*.clap' -type d | head -1)"
[ -d "$ART/VST3/DawBS.vst3" ] || fail "VST3 not built"
[ -d "$ART/AU/DawBS.component" ] || fail "AU not built"
[ -n "$CLAP_SRC" ] || fail "CLAP not built"

STAGE="$(mktemp -d)"
ditto "$ART/VST3/DawBS.vst3" "$STAGE/DawBS.vst3"
ditto "$ART/AU/DawBS.component" "$STAGE/DawBS.component"
ditto "$CLAP_SRC" "$STAGE/DawBS.clap"
step "Signing identity (keeps your Screen Recording permission between builds)"
# macOS ties Screen Recording permission to the app's signature. A throwaway
# ("ad-hoc") signature changes every build, so the switch in System Settings
# stops matching. A self-signed "DawBS Dev" certificate stays the same.
CERT="DawBS Dev"
KC="$HOME/Library/Keychains/login.keychain-db"
NEW_IDENTITY=0
if ! security find-certificate -c "$CERT" "$KC" >/dev/null 2>&1; then
  echo "Creating the '$CERT' code-signing certificate in your login keychain..."
  T="$(mktemp -d)"
  cat > "$T/cfg" <<'CFG'
[req]
distinguished_name=dn
x509_extensions=ext
prompt=no
[dn]
CN=DawBS Dev
[ext]
keyUsage=critical,digitalSignature
extendedKeyUsage=critical,codeSigning
basicConstraints=critical,CA:false
CFG
  /usr/bin/openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -config "$T/cfg" \
    -keyout "$T/key.pem" -out "$T/cert.pem" 2>/dev/null || fail "create certificate"
  /usr/bin/openssl pkcs12 -export -inkey "$T/key.pem" -in "$T/cert.pem" -name "$CERT" \
    -out "$T/id.p12" -passout pass:dawcast || fail "package certificate"
  security import "$T/id.p12" -k "$KC" -P dawcast -T /usr/bin/codesign || fail "import certificate"
  rm -rf "$T"
  NEW_IDENTITY=1
fi
SIGN_ID="$(security find-certificate -c "$CERT" -Z "$KC" | awk '/SHA-1/{print $NF; exit}')"
echo "Signing with $CERT ($SIGN_ID)"
echo "If macOS asks to let codesign use the key, enter your login password and click Always Allow."

for b in "$STAGE"/DawBS.*; do
  [ -d "$b/Contents/Resources/DawBSRecorder.app" ] || fail "recorder missing in $(basename "$b")"
  if ! codesign --force --sign "$SIGN_ID" "$b/Contents/Resources/DawBSRecorder.app"; then
    echo "WARNING: couldn't sign with $CERT, using an ad-hoc signature (permission won't stick)"
    codesign --force --sign - "$b/Contents/Resources/DawBSRecorder.app" || fail "sign recorder"
  fi
  codesign --force --sign - "$b" || fail "sign $(basename "$b")"
done
codesign -dr - "$STAGE/DawBS.vst3/Contents/Resources/DawBSRecorder.app" 2>&1 | tail -1

# Remove the earlier per-user copies so the DAW doesn't see duplicates.
rm -rf "$HOME/Library/Audio/Plug-Ins/VST3/DawCast.vst3" \
       "$HOME/Library/Audio/Plug-Ins/Components/DawCast.component" \
       "$HOME/Library/Audio/Plug-Ins/CLAP/DawCast.clap" \
       "$HOME/Library/Audio/Plug-Ins/VST3/DawBS.vst3" \
       "$HOME/Library/Audio/Plug-Ins/Components/DawBS.component" \
       "$HOME/Library/Audio/Plug-Ins/CLAP/DawBS.clap"

echo "Enter your Mac login password if asked (it will not show as you type):"
sudo /bin/mkdir -p /Library/Audio/Plug-Ins/VST3 /Library/Audio/Plug-Ins/Components /Library/Audio/Plug-Ins/CLAP || fail "sudo"
# the old DawCast name is removed too, so the DAW only shows DawBS
sudo /bin/rm -rf /Library/Audio/Plug-Ins/VST3/DawCast.vst3 /Library/Audio/Plug-Ins/Components/DawCast.component /Library/Audio/Plug-Ins/CLAP/DawCast.clap \
  /Library/Audio/Plug-Ins/VST3/DawBS.vst3 /Library/Audio/Plug-Ins/Components/DawBS.component /Library/Audio/Plug-Ins/CLAP/DawBS.clap
sudo /usr/bin/ditto "$STAGE/DawBS.vst3" /Library/Audio/Plug-Ins/VST3/DawBS.vst3 || fail "install VST3"
sudo /usr/bin/ditto "$STAGE/DawBS.component" /Library/Audio/Plug-Ins/Components/DawBS.component || fail "install AU"
sudo /usr/bin/ditto "$STAGE/DawBS.clap" /Library/Audio/Plug-Ins/CLAP/DawBS.clap || fail "install CLAP"
rm -rf "$STAGE"
ls -ld /Library/Audio/Plug-Ins/VST3/DawBS.vst3 /Library/Audio/Plug-Ins/Components/DawBS.component /Library/Audio/Plug-Ins/CLAP/DawBS.clap

# First DawBS build: clear the old DawCast Screen Recording entries (they
# belonged to the old name / throwaway signatures) so macOS asks once, fresh.
MARK="$HOME/Library/Application Support/DawBS/signing-v1"
if [ "$NEW_IDENTITY" = 1 ] || [ ! -f "$MARK" ]; then
  tccutil reset ScreenCapture com.auditive.dawcast.recorder >/dev/null 2>&1 # old name
  tccutil reset Camera com.auditive.dawcast.recorder >/dev/null 2>&1
  tccutil reset ScreenCapture com.auditive.dawbs.recorder >/dev/null 2>&1
  tccutil reset Camera com.auditive.dawbs.recorder >/dev/null 2>&1
  echo "Cleared old Screen Recording / Camera entries; macOS will ask once for DawBSRecorder"
  mkdir -p "$(dirname "$MARK")" && touch "$MARK"
fi

step "Validate AU"
killall -9 AudioComponentRegistrar 2>/dev/null
auval -v aufx DwCt AudI | tail -25

echo; echo "BUILD_OK $(date)"
echo "Rescan plug-ins in your DAW and look for DawBS."
echo "You can close this window."
