#!/usr/bin/env python3
"""Lay out a converted sheet for tests/sheet, and draw the picture the console should show.

    tests/sheet/layout.py NAME                      -> gen/test/layout.bin, name.txt (the console reads them)
    tests/sheet/layout.py NAME --check SHOT.png     -> compare a screenshot with the expected picture

Three bands across the 320x240 screen, over a flat background: the sheet's first sprites (distinct
rectangles, in order; --xoff shifts them) drawn with the normal CLUT, then the fade CLUT, then the additive CLUT in add mode.
layout.bin is u16 count, then u16 x, y, sprite index, variant per entry (variant | 4: draw a polygon). --check draws the same with the
preview's rules (tools/preview.py) and reports the pixels that differ by more than one 5-bit step.
"""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import preview

BG = (24, 32, 64)                   # 8-bit, exact in 15-bit; the C side clears to RGB(24, 32, 64)
VARIANTS = (0, 2, 1)                # normal, fade, additive


def layout(sheet, xoff=0, quads=False):
    seen, uniq = set(), []
    for i, s in enumerate(sheet['spr']):
        if s[7] and s[8] and s[5:9] not in seen:
            seen.add(s[5:9])
            uniq.append(i)
    entries, y = [], 6
    for var in VARIANTS:
        x, row, n = 4, 0, 0
        for i in uniq:
            w, h = sheet['spr'][i][7], sheet['spr'][i][8]
            if x + w > 316:
                break
            entries.append((x + xoff, y, i, var | (4 if quads else 0)))
            x += w + 2
            row = max(row, h)
            n += 1
        y += row + 6
    return entries


def expected(sheet, entries):
    img = np.zeros((240, 320, 3), np.int32) + BG
    for x, y, i, var in entries:
        var &= 3
        s = sheet['spr'][i]
        w, h = s[7], s[8]
        img[y:y + h, x:x + w] = preview.draw(sheet, s, var, img[y:y + h, x:x + w])
    return img


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('name')
    ap.add_argument('--gen', default=os.path.join(ROOT, 'gen'))
    ap.add_argument('--check')
    ap.add_argument('--xoff', type=int, default=0, help='shift every sprite right (odd X)')
    ap.add_argument('--quads', action='store_true', help='draw 4-point polygons instead of rectangles')
    a = ap.parse_args()
    sheet = preview.read_spt(os.path.join(a.gen, 'anm', a.name + '.spt'))
    entries = layout(sheet, a.xoff, a.quads)
    if not a.check:
        os.makedirs(os.path.join(a.gen, 'test'), exist_ok=True)
        out = os.path.join(a.gen, 'test', 'layout.bin')
        with open(out, 'wb') as f:
            f.write(struct.pack('<H', len(entries)))
            for e in entries:
                f.write(struct.pack('<HHHH', *e))
        with open(os.path.join(a.gen, 'test', 'name.txt'), 'wb') as f:
            f.write(f'anm/{a.name}.spt'.encode() + b'\0')
        print(f'{out}: {len(entries)} sprites')
        return
    exp = expected(sheet, entries) & ~7                 # compare at 5 bits a channel
    got = np.asarray(Image.open(a.check).convert('RGB'), np.int32)[:240, :320] & ~7
    diff = np.abs(exp - got).max(2)
    bad = diff > 8
    print(f'{int(bad.sum())} of {bad.size} pixels differ by more than one step; '
          f'{int((diff > 0).sum())} differ at all')
    if bad.any():
        ys, xs = np.nonzero(bad)
        for y, x in list(zip(ys, xs))[:10]:
            print(f'  ({x},{y}): expected {exp[y, x].tolist()}, got {got[y, x].tolist()}')
        vis = np.concatenate([exp, got, np.where(bad[..., None], [255, 0, 255], got // 3)], 1)
        out = os.path.join(ROOT, 'build', 'preview', f'check_{a.name}.png')
        os.makedirs(os.path.dirname(out), exist_ok=True)
        Image.fromarray(vis.astype(np.uint8)).save(out)
        print(f'  expected | got | differences: {out}')
    sys.exit(1 if bad.any() else 0)


if __name__ == '__main__':
    main()
