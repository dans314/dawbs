#!/bin/bash
# Copies DawBS's logs and some system info into <repo>/logs for a bug report.
OUT="$(cd "$(dirname "$0")/.." && pwd)/logs"
mkdir -p "$OUT"
cp ~/Library/Logs/DawBS/*.log "$OUT/" 2>/dev/null
{
  echo "== $(date)"
  echo "== recorder processes"; pgrep -lf DawBSRecorder || echo "none"
  echo "== installed plug-ins"; ls -ld /Library/Audio/Plug-Ins/{VST3/DawBS.vst3,Components/DawBS.component,CLAP/DawBS.clap} 2>&1
  echo "== old DawCast leftovers"; ls -ld /Library/Audio/Plug-Ins/{VST3/DawCast.vst3,Components/DawCast.component,CLAP/DawCast.clap} 2>&1
  echo "== output folder"; ls -la ~/Movies/DawBS 2>&1 | tail -20
  echo "== recorder signature"; codesign -dr - /Library/Audio/Plug-Ins/VST3/DawBS.vst3/Contents/Resources/DawBSRecorder.app 2>&1 | tail -2
  codesign -dv /Library/Audio/Plug-Ins/VST3/DawBS.vst3/Contents/Resources/DawBSRecorder.app 2>&1 | head -6
} > "$OUT/system-info.txt"
ls -la "$OUT"
echo "Done. Attach the files in $OUT to your bug report."
