#!/usr/bin/env python3
"""Write src/chime.c: a two-note chime, synthesized here (no game data), as SPU ADPCM at 22050 Hz."""
import math
import os

RATE = 22050


def tone(freq, start, length, n):
    out = [0.0] * n
    for i in range(int(length * RATE)):
        t = i / RATE
        env = math.exp(-t * 7.0) * min(1.0, t * 400)        # quick attack, bell-like decay
        v = math.sin(2 * math.pi * freq * t) + 0.35 * math.sin(2 * math.pi * freq * 2.76 * t) * math.exp(-t * 12)
        j = int(start * RATE) + i
        if j < n:
            out[j] += v * env
    return out


n = int(0.55 * RATE)
n -= n % 28
a = tone(1318.5, 0.00, 0.5, n)          # E6
b = tone(1975.5, 0.09, 0.46, n)         # B6
pcm = [max(-32767, min(32767, int((x + y) * 0.42 * 32767))) for x, y in zip(a, b)]

blocks = bytearray()
for k in range(0, n, 28):
    s = pcm[k:k + 28]
    peak = max(1, max(abs(v) for v in s))
    shift = 12
    while shift > 0 and peak > (7 << (12 - shift)):
        shift -= 1
    flags = 0x01 if k + 28 >= n else 0x00       # the last block ends the sound
    blocks += bytes([shift, flags])               # filter 0: no prediction
    nib = [max(-8, min(7, round(v / (1 << (12 - shift))))) & 15 for v in s]
    for i in range(0, 28, 2):
        blocks.append(nib[i] | nib[i + 1] << 4)
while len(blocks) % 64:
    blocks += bytes([0, 0x01] + [0] * 14) if False else bytes(16)
words = [int.from_bytes(blocks[i:i + 4], 'little') for i in range(0, len(blocks), 4)]
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'chime.c')
with open(out, 'w') as f:
    f.write('/* A two-note chime (E6, B6), synthesized by tools/genchime.py: SPU ADPCM, 22050 Hz. */\n')
    f.write(f'unsigned long chime_adpcm[{len(words)}] = {{\n')
    for i in range(0, len(words), 6):
        f.write('    ' + ', '.join(f'0x{w:08X}' for w in words[i:i + 6]) + ',\n')
    f.write('};\n')
    f.write(f'unsigned long chime_bytes = {len(blocks)};\n')
print(len(blocks), 'bytes')
