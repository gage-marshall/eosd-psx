#!/usr/bin/env python3
"""Draw converted sprite sheets (gen/anm/NAME.spt) the way the PSX GPU will, to judge a conversion
without the console.

    tools/preview.py NAME [NAME ...] [--out build/preview] [--max 48]

Reads the .spt file itself (so it checks the format too) and draws every sprite three ways over a dark
and a light background, at 2x so a TV-sized view compares with the PC: normal (a semi-transparent
primitive: STP texels blend 50/50, the rest are opaque, 0x0000 is skipped), fade (the fade CLUT: the
whole sprite at 50%) and additive (the additive CLUT, GPU mode B+F, clamped). Writes build/preview/NAME.png.

The pictures are game data: build/ is ignored by git.
"""
import argparse
import os
import struct

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def read_spt(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'SPT1', path
    ver, flags, nspr, nscr, tw, th, nclut, _, pw, ph = struct.unpack_from('<HHHHHHHHHH', d, 4)
    o_spr, o_clut, o_tex, o_scr, scr_len, _ = struct.unpack_from('<IIIIII', d, 24)
    spr = [struct.unpack_from('<HHHHHBBBBH', d, o_spr + 16 * i) for i in range(nspr)]
    sheet = {'flags': flags, 'w': tw, 'h': th, 'spr': spr, 'pc': (pw, ph)}
    if flags & 1:
        return sheet
    if flags & 2:
        sheet['tex16'] = np.frombuffer(d, '<u2', tw * th, o_tex).reshape(th, tw)
    else:
        sheet['clut'] = np.frombuffer(d, '<u2', 256 * nclut, o_clut).reshape(nclut, 256)
        sheet['tex8'] = np.frombuffer(d, 'u1', tw * th, o_tex).reshape(th, tw)
    return sheet


def unpack15(c):
    c = c.astype(np.int32)
    return np.stack([c & 31, (c >> 5) & 31, (c >> 10) & 31], -1) * 8, (c >> 15) & 1, c == 0


def draw(sheet, sp, variant, bg):
    """Composite one sprite: variant 0 normal, 1 additive, 2 fade."""
    u, v, w, h, pal = sp[5:10]
    if 'tex16' in sheet:
        if variant:
            return None
        texel = sheet['tex16'][v:v + h, u:u + w]
    else:
        texel = sheet['clut'][pal * 3 + variant][sheet['tex8'][v:v + h, u:u + w]]
    rgb, stp, skip = unpack15(texel)
    out = bg[:h, :w].copy()
    if variant == 1:
        blend = np.minimum(out + rgb, 255)
    else:
        blend = (out + rgb) // 2
    res = np.where(stp[..., None] == 1, blend, rgb)
    return np.where(skip[..., None], out, res)


def bgs(h, w):
    y = np.linspace(0, 1, h)[:, None, None]
    dark = np.array([12, 12, 38]) * (1 - y) + np.array([38, 25, 76]) * y
    light = np.array([140, 165, 190]) * (1 - y) + np.array([90, 128, 100]) * y
    return [np.broadcast_to(x, (h, w, 3)).astype(np.int32) for x in (dark, light)]


def sheet_image(name, path, maxn):
    sheet = read_spt(path)
    if sheet['flags'] & 1:
        return None
    spr = [s for s in sheet['spr'] if s[7] and s[8]]
    seen, uniq = set(), []
    for s in spr:
        if s[5:9] not in seen:
            seen.add(s[5:9])
            uniq.append(s)
    uniq = uniq[:maxn]
    variants = [('normal', 0), ('fade', 2), ('additive', 1)] if 'clut' in sheet else [('16bpp', 0)]
    Z, PAD, W = 2, 4, 1200
    tiles = []
    for bgi in range(2):
        for vname, vi in variants:
            row = []
            for s in uniq:
                w, h = s[7], s[8]
                img = draw(sheet, s, vi, bgs(h, w)[bgi])
                row.append(Image.fromarray(img.astype(np.uint8)).resize((w * Z, h * Z), Image.NEAREST))
            tiles.append((f'{vname}, {"dark" if bgi == 0 else "light"}', row))
    # layout
    y, placed = 22, []
    for label, row in tiles:
        placed.append(('t', label, 6, y))
        y += 14
        x, rh = 6, 0
        for t in row:
            if x + t.width > W - 6:
                x, y, rh = 6, y + rh + 3, 0
            placed.append(('i', t, x, y))
            x += t.width + 3
            rh = max(rh, t.height)
        y += rh + 8
    im = Image.new('RGB', (W, y), (40, 40, 40))
    d = ImageDraw.Draw(im)
    kind = '16bpp' if 'tex16' in sheet else '8bpp'
    d.text((6, 4), f'{name}: {kind} {sheet["w"]}x{sheet["h"]}, {len(sheet["spr"])} sprites, shown 2x', fill=(255, 255, 160))
    for k, obj, x, yy in placed:
        if k == 'i':
            im.paste(obj, (x, yy))
        else:
            d.text((x, yy), obj, fill=(190, 190, 190))
    return im


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('names', nargs='*', help='default: every sheet in gen/anm')
    ap.add_argument('--gen', default=os.path.join(HERE, 'gen'))
    ap.add_argument('--out', default=os.path.join(HERE, 'build', 'preview'))
    ap.add_argument('--max', type=int, default=48)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    names = a.names or sorted(f[:-4] for f in os.listdir(os.path.join(a.gen, 'anm')) if f.endswith('.spt'))
    for name in names:
        im = sheet_image(name, os.path.join(a.gen, 'anm', name + '.spt'), a.max)
        if im is None:
            print(f'{name}: a render target, nothing to draw')
            continue
        out = os.path.join(a.out, name + '.png')
        im.save(out)
        print(out)


if __name__ == '__main__':
    main()
