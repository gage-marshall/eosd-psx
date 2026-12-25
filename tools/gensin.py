#!/usr/bin/env python3
"""Write src/sintab.c: sin over a whole turn in 4096 steps, scaled by 1 << 14 (no game data)."""
import math
import os

N, ONE = 4096, 1 << 14
vals = [round(math.sin(2 * math.pi * i / N) * ONE) for i in range(N)]
rows = [', '.join(f'{v}' for v in vals[i:i + 16]) for i in range(0, N, 16)]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'sintab.c')
with open(out, 'w') as f:
    f.write('/* sin over a turn, 4096 steps, scaled by 1 << 14. Written by tools/gensin.py. */\n')
    f.write('short sin14tab[4096] = {\n')
    f.write(',\n'.join('    ' + r for r in rows))
    f.write('\n};\n')

# atan(k / 256) for k = 0..256, in radians, 16.16: for the game's angles (src/fx.c's atan2)
ATAN = [round(math.atan(k / 256) * 65536) for k in range(257)]
rows = [', '.join(f'{v}' for v in ATAN[i:i + 16]) for i in range(0, 257, 16)]
with open(out, 'a') as f:
    f.write('\n/* atan(k / 256), k = 0..256, radians in 16.16. Written by tools/gensin.py. */\n')
    f.write('long atan16tab[257] = {\n')
    f.write(',\n'.join('    ' + r for r in rows))
    f.write('\n};\n')
