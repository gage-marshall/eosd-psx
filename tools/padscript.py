#!/usr/bin/env python3
"""Write a pad script for src/input.c: gen/test/pad.bin.

    tools/padscript.py 40:start 42: 90:down 92: 150:stop

Each step is FRAME:BUTTONS, the buttons held from that frame on ('+' between them, nothing for none);
'stop' ends the program at that frame. With no steps, the file is removed (the pad alone again).

Test flags, written to gen/test/flags.bin beside it (and removed with it):
    --stages        every stage counts as cleared, so Practice Start offers them all
    --invincible    the player starts invincible, as the pause code makes her
    --ending        a game clears stage 6 at once, on to its ending (not Practice Start)
    --window=A-B    the profile at the end also averages frames A to B (gen/test/window.bin)
    --disc          the game's files come from EOSD.DAT on the disc in the drive, not the host (fs.c): a
                    disc build tested with the monitor's screenshots and this pad script
"""
import os
import struct
import sys

PAD = {'select': 0x0001, 'start': 0x0008, 'up': 0x0010, 'right': 0x0020, 'down': 0x0040, 'left': 0x0080,
       'l2': 0x0100, 'r2': 0x0200, 'l1': 0x0400, 'r1': 0x0800, 'triangle': 0x1000, 'circle': 0x2000,
       'cross': 0x4000, 'square': 0x8000, 'stop': 0xFFFF}

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'gen', 'test', 'pad.bin')
steps = []
flags = 0
window = None
for arg in sys.argv[1:]:
    if arg == '--stages':
        flags |= 1
        continue
    if arg == '--invincible':
        flags |= 2
        continue
    if arg.startswith('--window='):
        window = [int(v) for v in arg[9:].split('-')]
        continue
    if arg == '--ending':
        flags |= 4
        continue
    if arg == '--disc':
        flags |= 8
        continue
    frame, _, names = arg.partition(':')
    bits = 0
    for n in filter(None, names.split('+')):
        bits |= PAD[n]
    steps.append((int(frame), bits))
fout = os.path.join(os.path.dirname(out), 'flags.bin')
fwin = os.path.join(os.path.dirname(out), 'window.bin')
if os.path.exists(fwin):
    os.remove(fwin)
if not steps:
    for f in (out, fout):
        if os.path.exists(f):
            os.remove(f)
    sys.exit(0)
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, 'wb') as f:
    for frame, bits in sorted(steps):
        f.write(struct.pack('<HH', frame, bits))
if window:
    with open(fwin, 'wb') as f:
        f.write(struct.pack('<II', *window))
if flags:
    with open(fout, 'wb') as f:
        f.write(struct.pack('<I', flags))
elif os.path.exists(fout):
    os.remove(fout)
