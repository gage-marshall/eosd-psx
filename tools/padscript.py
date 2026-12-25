#!/usr/bin/env python3
"""Write a pad script for src/input.c: gen/test/pad.bin.

    tools/padscript.py 40:start 42: 90:down 92: 150:stop

Each step is FRAME:BUTTONS, the buttons held from that frame on ('+' between them, nothing for none);
'stop' ends the program at that frame. With no steps, the file is removed (the pad alone again).
"""
import os
import struct
import sys

PAD = {'select': 0x0001, 'start': 0x0008, 'up': 0x0010, 'right': 0x0020, 'down': 0x0040, 'left': 0x0080,
       'l2': 0x0100, 'r2': 0x0200, 'l1': 0x0400, 'r1': 0x0800, 'triangle': 0x1000, 'circle': 0x2000,
       'cross': 0x4000, 'square': 0x8000, 'stop': 0xFFFF}

out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'gen', 'test', 'pad.bin')
steps = []
for arg in sys.argv[1:]:
    frame, _, names = arg.partition(':')
    bits = 0
    for n in filter(None, names.split('+')):
        bits |= PAD[n]
    steps.append((int(frame), bits))
if not steps:
    if os.path.exists(out):
        os.remove(out)
    sys.exit(0)
os.makedirs(os.path.dirname(out), exist_ok=True)
with open(out, 'wb') as f:
    for frame, bits in sorted(steps):
        f.write(struct.pack('<HH', frame, bits))
