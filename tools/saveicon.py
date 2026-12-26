#!/usr/bin/env python3
"""The save file's memory card icon: Reimu's idle animation (player00.anm, sprites 0-2), fitted into the
card's three 16x16 frames (her top half, at half size) with one 16-colour palette (index 0 clear).

gen/saveicon.bin: the palette (16 15-bit colours, 32 bytes), then the frames (128 bytes each, 4bpp, low
nibble first). Made from the player's copy at build time: it goes to gen/, which git ignores, and from
there only onto the player's own memory card.
"""
import os, struct, sys

import numpy as np
from PIL import Image

import anm

FRAMES = (0, 1, 2)


def frames(game):
    a = anm.load(os.path.join(game, 'CM', 'player00.anm'))
    rgba = np.dstack([a.rgb, a.a]) * 255
    tex = Image.fromarray(rgba.round().astype(np.uint8), 'RGBA')
    sx = tex.width / a.w if hasattr(a, 'w') else 1
    out = []
    for i in FRAMES:
        s = a.sprites[i]
        im = tex.crop((s.x, s.y, s.x + s.w, s.y + min(s.h, s.w + 1)))    # her upper half, square
        w = max(1, round(im.width * 16 / im.height))
        im = im.resize((w, 16), Image.BOX)
        cell = Image.new('RGBA', (16, 16), (0, 0, 0, 0))
        cell.alpha_composite(im, ((16 - w) // 2, 0))
        out.append(cell)
    return out


def build(game, path):
    cells = frames(game)
    strip = Image.new('RGBA', (16 * len(cells), 16), (0, 0, 0, 0))
    for k, c in enumerate(cells):
        strip.alpha_composite(c, (16 * k, 0))
    arr = np.asarray(strip)
    solid = arr[..., 3] >= 128
    rgb = Image.fromarray(arr[..., :3].copy(), 'RGB')
    pal_img = rgb.quantize(colors=15, method=Image.Quantize.MEDIANCUT)
    idx = np.asarray(pal_img, np.uint8) + 1
    idx[~solid] = 0
    pal = pal_img.getpalette()[:45]
    clut = [0]
    for k in range(15):
        r, g, b = pal[3 * k:3 * k + 3]
        c = (r >> 3) | (g >> 3) << 5 | (b >> 3) << 10
        clut.append(c or 0x0421)            # 0 is clear: a black of the sprite's stays black
    out = struct.pack('<16H', *clut)
    for k in range(len(cells)):
        f = idx[:, 16 * k:16 * k + 16]
        out += (f[:, 0::2] | (f[:, 1::2] << 4)).astype(np.uint8).tobytes()
    open(path, 'wb').write(out)
    return len(out)


if __name__ == '__main__':
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    n = build(os.path.join(here, 'game'), os.path.join(here, 'gen', 'saveicon.bin'))
    print(f'saveicon: {n} bytes')
