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
