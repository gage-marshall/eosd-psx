#!/bin/sh
# EoSD for the PlayStation: make a disc image from your copy of the game (see make-disc.py).
# macOS: double-click it. The first time, macOS may refuse an unknown script: right-click it, then Open.
cd "$(dirname "$0")" || exit 1
if command -v python3 >/dev/null 2>&1; then
    python3 make-disc.py "$@"
else
    echo "Python 3 wasn't found. Install it from https://www.python.org/downloads/"
fi
echo
printf 'Press Return to close this window. '
read -r _
