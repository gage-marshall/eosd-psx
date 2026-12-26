#!/usr/bin/env python3
"""Write src/eclops.h: the script opcodes' numbers, from the decomp's EclManager.hpp (CC0; no game data)."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ecl

ops, tl = ecl.opcodes(from_decomp=True)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'eclops.h')
with open(out, 'w') as f:
    f.write('/* The script opcodes, from the decomp\'s EclManager.hpp. Written by tools/genecl.py. */\n')
    f.write('#ifndef ECLOPS_H\n#define ECLOPS_H\n\n')
    for i, n in enumerate(ops):
        f.write(f'#define OP_{n} {i}\n')
    f.write('\n')
    for i, n in enumerate(tl):
        f.write(f'#define TL_{n} {i}\n')
    f.write('\n#endif\n')
print(len(ops), 'opcodes,', len(tl), 'timeline opcodes')
