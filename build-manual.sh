#!/bin/bash
# Rebuilds docs/DawBS-Manual.pdf from MANUAL.md (needs pandoc + Google Chrome).
set -e
cd "$(dirname "$0")"
T=$(mktemp -d)
python3 - "$T" <<'PY'
import sys
t=sys.argv[1]; s=open('MANUAL.md').read(); body=s[s.index('\n---\n')+5:]
cover='''<div class="cover"><img class="logo" src="docs/images/camera-logo-dark.png" alt=""><h1>DAW BS<br>Manual</h1>
<p class="sub">Record your DAW. Post the clip.</p><img class="shot" src="docs/images/window.jpg" alt="">
<p class="meta">macOS 12.3+ on Apple Silicon · VST3 / AU / CLAP · Free and open source (GPL v3)<br>github.com/dans314/dawbs</p></div>\n\n'''
open(t+'/body.md','w').write(cover+body)
PY
pandoc "$T/body.md" -f gfm -t html5 -s --metadata title="DawBS Manual" --css "$PWD/docs/manual-print.css" -o "$T/m.html"
sed -i.bak -e "s|src=\"docs/|src=\"file://$PWD/docs/|g" -e 's|<header id="title-block-header">||; s|</header>||' "$T/m.html"
CHROME=${CHROME:-google-chrome}; [ -x "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" ] && CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
"$CHROME" --headless=new --disable-gpu --no-pdf-header-footer --print-to-pdf="$PWD/docs/DawBS-Manual.pdf" "file://$T/m.html"
echo "Wrote docs/DawBS-Manual.pdf"
