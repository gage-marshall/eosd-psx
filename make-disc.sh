#!/bin/sh
# EoSD for the PlayStation: make a disc image from your copy of the game (see make-disc.py).
cd "$(dirname "$0")" || exit 1
if ! command -v python3 >/dev/null 2>&1; then
    echo "Python 3 wasn't found: install it with your system's package manager (e.g. python3, python3-pip)."
    exit 1
fi
exec python3 make-disc.py "$@"
