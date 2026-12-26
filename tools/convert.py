#!/usr/bin/env python3
"""Convert the unpacked game (game/, from unpack.py) into the PSX's formats, in gen/.

    tools/convert.py [--game game] [--out gen] [NAME ...]    (names like etama3; default: everything)

Sprite sheets (every .anm) become gen/anm/NAME.spt; the 640x480 pictures (.jpg) become gen/bd/NAME.bd;
the stage scripts (.ecl) become gen/ecl/NAME.ecs, in fixed point (tools/ecl.py); the dialogue scripts
(msgN.dat) become gen/msg/msgN.msg, aligned (tools/msg.py). The sound effects become
one SPU ADPCM bank, gen/sfx.bin (tools/sfx.py).
Everything is at half scale (the PC's 640x480 becomes 320x240): docs/roadmap.md has the reasons.

The output is derived from game data: gen/ is ignored by git. Never commit it.

Sprite sheets
-------------
- Scripts are compiled to fixed point (see the .spt layout), since the PSX has no FPU.
- Sprites that overlap form a group; each group is cut out and halved on its own (2x2 box, premultiplied
  alpha), so neighbours don't bleed into each other, then the groups are shelf-packed with a 1-texel gap.
- Alpha falls into four levels per texel: none (< 1/16), faint (< 1/4), half (< 3/4) and opaque.
- 8bpp: palettes of up to 255 entries (0 is transparent), clustered within each alpha level. A sheet whose
  one palette loses too much (the bullets) gets more, up to eight, each serving the sprite groups of similar
  colour; every sprite records its palette. Each palette has three CLUT variants over the same texels:
    0 normal:   faint -> transparent, half -> STP (blended 50/50 by a semi-transparent primitive), opaque
    1 additive: every visible entry premultiplied by its mean alpha, with STP (for GPU add mode)
    2 fade:     half and opaque both with STP (the whole sprite at 50%)
- 16bpp (sheets that are never drawn additively and lose too much at 8bpp: the faces): texels as in the
  normal CLUT, with an ordered dither.
- Render targets ('@' textures, which the game draws text into) carry the sprite table only.
- The item icons in etama3 get a plain letter stamped on them, since theirs don't survive halving. The
  letters are generic 3x5 shapes written here; the box and colours come from the game.

.spt layout (little-endian)
---------------------------
    0  'SPT1'
    4  u16 version (2), u16 flags (1 render target, 2 16bpp, 4 used additively by a script)
    8  u16 sprites, u16 scripts
   12  u16 texture width, height (texels; for a render target, the halved size)
   16  u16 CLUTs (0, or 3 per palette: palette p's variant v is CLUT 3p + v), u16 0
   20  u16 PC width, height (the ANM header's)
   24  u32 offsets of the sprites, CLUTs, texels, script table; u32 script blob size
   44  u32 offset of the alpha table (0 if none): 256 u8 per palette, each entry's mean alpha (0..255)
   48  sprites, 16 bytes each: u16 id, u16 x, y, w, h (PC pixels), u8 u, v, w, h (texels), u16 palette
       CLUTs: 256 u16 each.  Texels: width x height, u8 (8bpp) or u16 (16bpp), rows top to bottom.
       Script table: u32 id, u32 offset into the blob; then the blob: the ANM's instructions with the same
       layout (s16 time, u8 opcode, u8 argument bytes, arguments) but every float in fixed point: rotation
       and rotation speed as binary angles (2^32 a turn), the rest 16.16.

.bd layout: 'BKD1', u16 width, height, then u16 texels (15-bit, rows top to bottom).
"""
import argparse
import dataclasses
import glob
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import anm as anmlib
import ecl
import ending
import json
import msg
import msgtext
import names
import musicroom
import saveicon
import resulttext
import std
import sfx

LEVEL_EDGES = (1 / 16, 0.25, 0.75)          # alpha level boundaries: none | faint | half | opaque
GAP = 1
BAYER4 = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32) / 16 - 0.5

# Item icons in etama3 (16x16 at these positions): the letter stamped on each. The patterns are plain
# block letters; 'P+' is the big power item, a bold P.
GLYPHS = {
    'P': ['111', '101', '111', '100', '100'],
    'P+': ['1110', '1011', '1110', '1100', '1100'],
    'B': ['110', '101', '110', '101', '110'],
    'F': ['111', '100', '110', '100', '100'],
    '1': ['010', '110', '010', '010', '111'],
}
STAMPS = {'etama3': {(0, 0): 'P', (32, 0): 'P+', (48, 0): 'B', (64, 0): 'F', (80, 0): '1'}}


# ---- scripts ---------------------------------------------------------------------------------------

ANGLE_OPS = (9, 10)                         # rotation, rotation speed: radians -> binary angle


def to_fixed(v, angle):
    """A script float as the runtime takes it: a binary angle (2^32 a turn, wrapping) or 16.16."""
    if angle:
        x = int(round(v / (2 * math.pi) * 2 ** 32)) % 2 ** 32
        return x - 2 ** 32 if x >= 2 ** 31 else x
    x = int(round(v * 65536))
    if not -2 ** 31 <= x < 2 ** 31:
        raise ValueError(f'{v} is out of 16.16 range')
    return x


def script_blob(a):
    """The scripts' instructions as one blob, with offsets rebased to it, compiled: every float argument
    becomes fixed point (to_fixed), in place, so the layout and the jump offsets stay as they were. Each
    script runs from its start to its first delete or static (or the next script); bytes after that are
    unreachable and dropped. Also says whether any script sets additive mode."""
    if not a.scripts:
        return [], b'', False
    base = min(off for _, off in a.scripts)
    starts = sorted(set(off for _, off in a.scripts))
    ends = starts[1:] + [len(a.data)]
    blob = bytearray(a.data[base:])
    additive = False
    last = 0
    for start, end in zip(starts, ends):
        p = start
        while p + 4 <= end:
            t, op, n = struct.unpack_from('<hBB', a.data, p)
            if op not in anmlib.OPS:
                raise ValueError(f'{a.path}: unknown opcode {op} at {p:#x}')
            fmt = anmlib.OPS[op][1]
            if struct.calcsize('<' + fmt) > n:
                raise ValueError(f'{a.path}: opcode {op} at {p:#x} has {n} argument bytes')
            q = p + 4
            for c in fmt:
                if c == 'f':
                    v, = struct.unpack_from('<f', a.data, q)
                    struct.pack_into('<i', blob, q - base, to_fixed(v, op in ANGLE_OPS))
                q += 4
            if op == 13:
                additive = True
            p += 4 + n
            last = max(last, p)
            if op in (0, 15):
                break
    return [(sid, off - base) for sid, off in a.scripts], bytes(blob[:last - base]), additive


# ---- pixels ----------------------------------------------------------------------------------------

def halve(rgb, a):
    """2x2 box with premultiplied alpha; odd sizes are padded with transparent texels."""
    h, w = a.shape
    H, W = (h + 1) // 2 * 2, (w + 1) // 2 * 2
    pr = np.zeros((H, W, 3), np.float32)
    pa = np.zeros((H, W), np.float32)
    pr[:h, :w] = rgb * a[..., None]
    pa[:h, :w] = a
    pm = pr.reshape(H // 2, 2, W // 2, 2, 3).mean((1, 3))
    a2 = pa.reshape(H // 2, 2, W // 2, 2).mean((1, 3))
    c = np.where(a2[..., None] > 0, pm / np.maximum(a2[..., None], 1e-6), 0)
    return np.clip(c, 0, 1), a2


def levels(a):
    return np.digitize(a, LEVEL_EDGES).astype(np.uint8)


def to15(rgb):
    q = np.clip(np.floor(rgb * 31 + 0.5), 0, 31).astype(np.uint16)
    return q[..., 0] | q[..., 1] << 5 | q[..., 2] << 10


def stamp(rgb, a, glyph):
    """A letter on an 8x8 item: keep the box's edge, fill the inside with its darker tone, draw the letter."""
    inner = rgb[2:6, 2:6].reshape(-1, 3)
    dark = inner[np.argsort(inner.sum(1))[len(inner) // 3]] * 0.8
    rgb[1:7, 1:7] = dark
    a[1:7, 1:7] = 1
    rows = GLYPHS[glyph]
    for j, row in enumerate(rows):
        for i, ch in enumerate(row):
            if ch == '1':
                rgb[1 + j, 2 + i] = 1.0


# ---- palette ---------------------------------------------------------------------------------------

W_RGB = np.array([0.5, 1.0, 0.35], np.float32)     # rough perceptual weights for the distances


def kmeans(x, k, iters=12):
    """Deterministic k-means: k-means++ seeding from a fixed seed, weighted RGB distance."""
    rs = np.random.RandomState(0)
    xw = x * W_RGB
    centres = [xw[rs.randint(len(xw))]]
    d2 = ((xw - centres[0]) ** 2).sum(1)
    for _ in range(1, k):
        if d2.sum() == 0:
            break
        centres.append(xw[rs.choice(len(xw), p=d2 / d2.sum())])
        d2 = np.minimum(d2, ((xw - centres[-1]) ** 2).sum(1))
    c = np.array(centres)
    for _ in range(iters):
        lab = ((xw[:, None, :] - c[None]) ** 2).sum(2).argmin(1)
        for j in range(len(c)):
            m = lab == j
            if m.any():
                c[j] = xw[m].mean(0)
    lab = ((xw[:, None, :] - c[None]) ** 2).sum(2).argmin(1)
    return c / W_RGB, lab


def palette(rgb, a, lev):
    """Up to 255 entries for the visible texels, allotted to the alpha levels by texel count. Returns the
    index image, and per entry: colour, mean alpha, level."""
    vis = lev > 0
    n = int(vis.sum())
    idx = np.zeros(lev.shape, np.uint8)
    cols, alph, levs = [], [], []
    budget = 255
    present = [L for L in (1, 2, 3) if (lev == L).any()]
    for k, L in enumerate(present):
        m = lev == L
        x = rgb[m]
        left = len(present) - k - 1
        share = max(1, min(budget - left, round(255 * m.sum() / n)))
        if k == len(present) - 1:
            share = budget
        uniq, inv = np.unique(to15(x), return_inverse=True)
        if len(uniq) <= share:                  # exact: one entry per 15-bit colour
            q = np.stack([(uniq & 31), (uniq >> 5) & 31, (uniq >> 10) & 31], 1).astype(np.float32) / 31
            lab = inv.reshape(-1)
            cen = q
        else:
            cen, lab = kmeans(x, share)
        used = np.unique(lab)
        remap = np.zeros(len(cen), np.int64)
        remap[used] = np.arange(len(used)) + len(cols) + 1
        idx[m] = remap[lab]
        am = a[m]
        for j in used:
            cols.append(np.clip(cen[j], 0, 1))
            alph.append(float(am[lab == j].mean()))
            levs.append(L)
        budget -= len(used)
    return idx, np.array(cols, np.float32).reshape(-1, 3), np.array(alph, np.float32), np.array(levs)


def cluts(cols, alph, levs):
    c15 = to15(cols) if len(cols) else np.zeros(0, np.uint16)
    out = np.zeros((3, 256), np.uint16)
    for i, (c, al, L) in enumerate(zip(c15, alph, levs), 1):
        if L == 3:
            out[0, i] = c if c else 0x0421          # opaque, never 0 (transparent)
        elif L == 2:
            out[0, i] = c | 0x8000
        out[2, i] = (c | 0x8000) if L >= 2 else 0
    pm = to15(cols * alph[:, None]) if len(cols) else np.zeros(0, np.uint16)
    for i, c in enumerate(pm, 1):
        out[1, i] = (c | 0x8000) if c else 0
    return out


def group_palettes(parts, n):
    """Split the sprite groups into n sets of similar colour: k-means over each group's colour histogram
    (4 levels a channel), weighted by its visible texels. Returns a set number per group."""
    feats, weights = [], []
    for _, _, rgb, al, _ in parts:
        vis = levels(al) > 0
        q = np.clip((rgb[vis] * 4).astype(int), 0, 3)
        hist = np.bincount(q[:, 0] * 16 + q[:, 1] * 4 + q[:, 2], minlength=64).astype(np.float32)
        feats.append(hist / max(hist.sum(), 1))
        weights.append(max(int(vis.sum()), 1))
    f = np.array(feats)
    rs = np.random.RandomState(0)
    order = np.argsort(-np.array(weights), kind='stable')
    centres = [f[order[0]]]
    while len(centres) < n:                             # farthest-first seeding, deterministic
        d = np.min([((f - c) ** 2).sum(1) for c in centres], 0)
        centres.append(f[int(d.argmax())])
    c = np.array(centres)
    for _ in range(20):
        lab = ((f[:, None] - c[None]) ** 2).sum(2).argmin(1)
        for j in range(n):
            m = lab == j
            if m.any():
                c[j] = np.average(f[m], 0, np.array(weights)[m])
    return ((f[:, None] - c[None]) ** 2).sum(2).argmin(1)


def quantize(rgb, al, lev, pmap, npal):
    """Per palette: its texels' indices and entries. Returns the index image and the CLUTs."""
    idx = np.zeros(lev.shape, np.uint8)
    rows, cols_all, alphas = [], np.zeros(lev.shape + (3,), np.float32), []
    for p in range(npal):
        m = pmap == p
        i, cols, alph, levs = palette(rgb[m], al[m], lev[m])
        idx[m] = i
        sel = i > 0
        tmp = np.zeros((int(m.sum()), 3), np.float32)
        tmp[sel] = cols[i[sel] - 1]
        cols_all[m] = tmp
        rows.append(cluts(cols, alph, levs))
        row = np.zeros(256, np.uint8)
        row[1:1 + len(alph)] = np.clip(np.round(alph * 255), 0, 255)
        alphas.append(row)
    quantize.alpha = np.concatenate(alphas)         # each entry's mean alpha, 0..255, per palette
    return idx, np.concatenate(rows), cols_all


def error_db(rgb, a, idx, colimg):
    """Weighted PSNR of the palette colours against the halved texels, over visible texels."""
    vis = idx > 0
    if not vis.any():
        return 99.0
    err = ((rgb[vis] - colimg[vis]) ** 2 * (W_RGB / W_RGB.sum())).sum(1)
    mse = float((err * a[vis]).sum() / max(a[vis].sum(), 1e-6))
    return 99.0 if mse == 0 else 10 * np.log10(1 / mse)


# ---- sheets ----------------------------------------------------------------------------------------

def groups(sprites):
    """Sprites that overlap (by area) go together; each group gets its bounding box."""
    rects = [(s.x, s.y, s.x + s.w, s.y + s.h) for s in sprites]
    parent = list(range(len(rects)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    for i in range(len(rects)):
        for j in range(i):
            a, b = rects[i], rects[j]
            if a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]:
                parent[find(i)] = find(j)
    out = {}
    for i, r in enumerate(rects):
        g = out.setdefault(find(i), [r[0], r[1], r[2], r[3], []])
        g[0], g[1], g[2], g[3] = min(g[0], r[0]), min(g[1], r[1]), max(g[2], r[2]), max(g[3], r[3])
        g[4].append(i)
    return list(out.values())


def shelf_pack(sizes, width):
    """Place (w, h) boxes in rows no wider than `width`; tallest first. Returns positions and total height."""
    order = sorted(range(len(sizes)), key=lambda i: (-sizes[i][1], -sizes[i][0], i))
    pos = [None] * len(sizes)
    x = y = row = 0
    for i in order:
        w, h = sizes[i]
        if x and x + w > width:
            x, y, row = 0, y + row + GAP, 0
        pos[i] = (x, y)
        x += (w + GAP + 1) & ~1                         # parts start at even u
        row = max(row, h)
    return pos, y + row


def convert_sheet(path, name):
    a = anmlib.load(path)
    table, blob, additive = script_blob(a)
    flags = 4 if additive else 0
    # Scripts that scroll their texture (stg2bg's water): the runtime repeats it in a GPU texture window,
    # which needs the texture aligned to its own (power of two) size in VRAM: flag 8 asks the loader.
    names = {k: v[0] for k, v in anmlib.OPS.items()}
    if any(names.get(op) in ('scrollx', 'scrolly') for _, off in a.scripts
           for _, _, op, _ in anmlib.instructions(a, off)):
        flags |= 8
    sprites = [s for s in a.sprites]
    out_spr = []
    if a.texture.startswith('@'):
        flags |= 1
        tw, th = a.width // 2, a.height // 2
        for s in sprites:
            out_spr.append((s, s.x // 2, s.y // 2, max(1, s.w // 2), max(1, s.h // 2), 0))
        return pack_spt(name, a, flags, out_spr, tw, th, None, None, table, blob), {'kind': 'render target'}

    # A lone sprite larger than its texture repeats it (the PC's UVs wrap): the spell card backgrounds.
    # Roll the texture so the sprite starts at its origin, pack one tile, and keep the sprite's full
    # size: the runtime (anm_draw_tiled) repeats the tile, which is the texels' size, across it.
    tiled = None
    if len(sprites) == 1 and (sprites[0].x + sprites[0].w > a.width or sprites[0].y + sprites[0].h > a.height):
        tiled = sprites[0]
        a.rgb = np.roll(a.rgb, (-tiled.y, -tiled.x), (0, 1))
        a.a = np.roll(a.a, (-tiled.y, -tiled.x), (0, 1))
        sprites = [dataclasses.replace(tiled, x=0, y=0, w=min(tiled.w, a.width), h=min(tiled.h, a.height))]

    # cut each group out, halve it, stamp items
    stamps = STAMPS.get(name, {})
    parts = []
    live = [m for m, s in enumerate(sprites) if s.w > 0 and s.h > 0]
    for x0, y0, x1, y1, members in groups([sprites[m] for m in live]):
        members = [live[m] for m in members]
        rgb, al = halve(a.rgb[y0:y1, x0:x1], a.a[y0:y1, x0:x1])
        if len(members) == 1 or all((sprites[m].x, sprites[m].y) == (x0, y0) for m in members):
            g = stamps.get((x0, y0))
            if g and rgb.shape[:2] == (8, 8):
                stamp(rgb, al, g)
        # Every sprite must start at an even u: the GPU draws a textured rectangle (GP0 64h-67h) that
        # starts at an odd u with texel u-1 in place of every u that is a multiple of 8 (8bpp, measured
        # on the SCPH-5501 with tests/sheet; polygons are exact). Sprites at an odd offset in their group
        # get a copy of their own texels, placed at an even u like every part.
        even = [m for m in members if (sprites[m].x - x0) // 2 % 2 == 0]
        for m in members:
            if m in even:
                continue
            sp = sprites[m]
            ox, oy = (sp.x - x0) // 2, (sp.y - y0) // 2
            w2, h2 = (sp.x - x0 + sp.w + 1) // 2 - ox, (sp.y - y0 + sp.h + 1) // 2 - oy
            parts.append((sp.x - (sp.x - x0) % 2, y0 + 2 * oy, rgb[oy:oy + h2, ox:ox + w2].copy(),
                          al[oy:oy + h2, ox:ox + w2].copy(), [m]))
        if even:
            parts.append((x0, y0, rgb, al, even))
    sizes = [(p[2].shape[1], p[2].shape[0]) for p in parts]
    width = 128
    while True:
        pos, height = shelf_pack(sizes, width)
        if height <= 256 or width >= 256:
            break
        width *= 2
    if height > 256:
        raise ValueError(f'{name}: packed {width}x{height}, more than a texture page')
    tw = max(16, (max((p[0] + s[0] for p, s in zip(pos, sizes)), default=0) + 15) // 16 * 16)
    th = max(16, (height + 15) // 16 * 16)
    rgb = np.zeros((th, tw, 3), np.float32)
    al = np.zeros((th, tw), np.float32)
    for (x0, y0, prgb, pal, members), (px, py) in zip(parts, pos):
        h, w = pal.shape
        rgb[py:py + h, px:px + w] = prgb
        al[py:py + h, px:px + w] = pal
        for m in members:
            s = sprites[m]
            u, v = px + (s.x - x0) // 2, py + (s.y - y0) // 2
            out_spr.append((m, (s, u, v, max(1, (s.x - x0 + s.w + 1) // 2 - (s.x - x0) // 2),
                                max(1, (s.y - y0 + s.h + 1) // 2 - (s.y - y0) // 2))))
    for m, s in enumerate(sprites):                     # zero-size sprites, if any, keep their place
        if s.w <= 0 or s.h <= 0:
            out_spr.append((m, (s, 0, 0, 0, 0)))
    out_spr = [e for _, e in sorted(out_spr, key=lambda e: e[0])]
    if tiled is not None:
        _, u, v, w, h = out_spr[0]
        out_spr[0] = (dataclasses.replace(tiled, x=0, y=0), u, v, w, h)

    lev = levels(al)
    for npal in (1, 2, 3, 4, 6, 8):
        sets = group_palettes(parts, npal) if npal > 1 else np.zeros(len(parts), int)
        pmap = np.full(lev.shape, -1)
        for (x0, y0, prgb, pal, members), (px, py), g in zip(parts, pos, sets):
            pmap[py:py + pal.shape[0], px:px + pal.shape[1]] = g
        idx, clut, colimg = quantize(rgb, al, lev, pmap, npal)
        db = error_db(rgb, al, idx, colimg)
        if db >= 36 or npal == 8 or (not additive and db >= 34):
            break
    group_of = {}
    for (x0, y0, prgb, pal, members), g in zip(parts, sets):
        for m in members:
            group_of[m] = int(g)
    out_spr = [(s, u, v, w, h, group_of.get(m, 0)) for m, (s, u, v, w, h) in enumerate(out_spr)]
    info = {'kind': '8bpp', 'tex': (tw, th), 'entries': int((clut != 0).sum()), 'db': db, 'additive': additive,
            'palettes': npal}
    if not additive and db < 34:
        flags |= 2
        info['kind'] = '16bpp'
        d = np.clip(rgb + BAYER4[np.arange(th)[:, None] % 4, np.arange(tw)[None] % 4][..., None] / 31, 0, 1)
        c15 = to15(d)
        tex = np.where(lev == 3, np.where(c15 == 0, 0x0421, c15), np.where(lev == 2, c15 | 0x8000, 0))
        return pack_spt(name, a, flags, out_spr, tw, th, None, tex.astype(np.uint16), table, blob), info
    return pack_spt(name, a, flags, out_spr, tw, th, clut, idx, table, blob, quantize.alpha), info


def pack_spt(name, a, flags, spr, tw, th, clut, tex, table, blob, alpha=None):
    hdr = 48
    o_spr = hdr
    o_clut = o_spr + 16 * len(spr)
    o_tex = o_clut + (clut.nbytes if clut is not None else 0)
    o_scr = o_tex + (tex.nbytes if tex is not None else 0)
    o_scr = (o_scr + 3) & ~3
    o_alpha = 0
    if alpha is not None:
        o_alpha = o_scr + 8 * len(table) + len(blob)
        o_alpha = (o_alpha + 3) & ~3
    out = bytearray(b'SPT1')
    out += struct.pack('<HHHHHHHHHH', 2, flags, len(spr), len(table), tw, th,
                       len(clut) if clut is not None else 0, 0, a.width, a.height)
    out += struct.pack('<IIIIII', o_spr, o_clut, o_tex, o_scr, len(blob), o_alpha)
    assert len(out) == hdr
    for s, u, v, w, h, pal in spr:
        out += struct.pack('<HHHHHBBBBH', s.id, s.x, s.y, s.w, s.h, u, v, w, h, pal)
    if clut is not None:
        out += clut.astype('<u2').tobytes()
    if tex is not None:
        out += tex.astype('<u2' if tex.dtype == np.uint16 else 'u1').tobytes()
    out += bytes(o_scr - len(out))
    for sid, off in table:
        out += struct.pack('<II', sid, off)
    out += blob
    if alpha is not None:
        out += bytes(o_alpha - len(out))
        out += alpha.tobytes()
    return bytes(out)


def convert_backdrop(path):
    im = Image.open(anmlib.patched(path)).convert('RGB')
    w, h = im.size
    rgb = np.asarray(im.resize((w // 2, h // 2), Image.BOX), np.float32) / 255
    H, W = rgb.shape[:2]
    d = np.clip(rgb + BAYER4[np.arange(H)[:, None] % 4, np.arange(W)[None] % 4][..., None] / 31, 0, 1)
    c15 = to15(d)
    c15 = np.where(c15 == 0, 0x0421, c15)               # opaque everywhere
    return b'BKD1' + struct.pack('<HH', W, H) + c15.astype('<u2').tobytes(), (W, H)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    ap.add_argument('--game', default=os.path.join(here, 'game'))
    ap.add_argument('--out', default=os.path.join(here, 'gen'))
    ap.add_argument('--thcrap', default=os.environ.get('EOSD_THCRAP'),
                    help="the player's thcrap folder, for the English images, dialogue and font (or $EOSD_THCRAP)")
    ap.add_argument('names', nargs='*')
    a = ap.parse_args()
    if a.thcrap:                # its English images replace the game's, as thcrap does
        anmlib.PATCH_DIR = msgtext.patch_files(a.thcrap)[0]
    os.makedirs(os.path.join(a.out, 'anm'), exist_ok=True)
    os.makedirs(os.path.join(a.out, 'bd'), exist_ok=True)
    want = set(a.names)
    for path in sorted(glob.glob(os.path.join(a.game, '*', '*.anm'))):
        name = os.path.splitext(os.path.basename(path))[0]
        if want and name not in want:
            continue
        data, info = convert_sheet(path, name)
        open(os.path.join(a.out, 'anm', name + '.spt'), 'wb').write(data)
        extra = '' if info['kind'] == 'render target' else \
            f"{info['tex'][0]}x{info['tex'][1]} {info.get('palettes', 0)} pal {info['db']:5.1f} dB" + \
            (' additive' if info['additive'] else '')
        print(f'{name:10} {info["kind"]:13} {len(data):6} bytes  {extra}')
    for path in sorted(glob.glob(os.path.join(a.game, '*', '*.jpg'))):
        name = os.path.splitext(os.path.basename(path))[0]
        if want and name not in want:
            continue
        data, size = convert_backdrop(path)
        open(os.path.join(a.out, 'bd', name + '.bd'), 'wb').write(data)
        print(f'{name:10} backdrop      {len(data):6} bytes  {size[0]}x{size[1]}')
    os.makedirs(os.path.join(a.out, 'ecl'), exist_ok=True)
    for path in sorted(glob.glob(os.path.join(a.game, '*', '*.ecl'))):
        name = os.path.splitext(os.path.basename(path))[0]
        if want and name not in want:
            continue
        data, warnings = ecl.convert(open(path, 'rb').read())
        for w in warnings:
            print(f'{name}: {w}')
        open(os.path.join(a.out, 'ecl', name + '.ecs'), 'wb').write(data)
        print(f'{name:10} stage script  {len(data):6} bytes')
    os.makedirs(os.path.join(a.out, 'msg'), exist_ok=True)
    for path in sorted(glob.glob(os.path.join(a.game, '*', 'msg*.dat'))):
        name = os.path.splitext(os.path.basename(path))[0]
        if want and name not in want:
            continue
        raw = open(path, 'rb').read()
        if a.thcrap:            # the English patch's lines, rendered (tools/msgtext.py)
            lang, fontpath = msgtext.patch_files(a.thcrap)
            data, bank, warnings, widest = msgtext.convert(raw, msgtext.load_jdiff(lang, name), fontpath)
            open(os.path.join(a.out, 'msg', name + '.txb'), 'wb').write(bank)
        else:
            data, warnings = msg.convert(raw)
            bank, widest = b'', 0
            warnings.append('no --thcrap: no text')
        for w in warnings:
            print(f'{name}: {w}')
        open(os.path.join(a.out, 'msg', name + '.msg'), 'wb').write(data)
        print(f'{name:10} dialogue      {len(data):6} bytes, text {len(bank):6} bytes, widest line {widest}')
    for stage in range(1, 8):       # the names drawn at run time on PC: spell cards, bombs, titles
        name = f'names{stage}'
        path = glob.glob(os.path.join(a.game, '*', f'ecldata{stage}.ecl'))
        if (want and name not in want) or not path or not a.thcrap:
            continue
        data, squeezed = names.bank(stage, open(path[0], 'rb').read(), a.thcrap)
        open(os.path.join(a.out, 'msg', name + '.txb'), 'wb').write(data)
        print(f'{name:10} names         {len(data):6} bytes' + (f', squeezed: {squeezed}' if squeezed else ''))
    if not want or 'saveicon' in want:     # the memory card icon: Reimu, from player00
        print(f'{"saveicon":10} card icon     {saveicon.build(a.game, os.path.join(a.out, "saveicon.bin")):6} bytes')
    if a.thcrap and (not want or 'resulttext' in want):    # the results screen's names
        data, squeezed = resulttext.bank(a.thcrap)
        open(os.path.join(a.out, 'msg', 'result.txb'), 'wb').write(data)
        print(f'{"resulttext":10} text          {len(data):6} bytes' + (f', squeezed: {squeezed}' if squeezed else ''))
    if a.thcrap:                # the endings and the staff roll (tools/ending.py)
        lang, fontpath = msgtext.patch_files(a.thcrap)
        for path in sorted(glob.glob(os.path.join(a.game, '*', '*.end'))):
            name = os.path.splitext(os.path.basename(path))[0]
            if want and name not in want:
                continue
            jd = os.path.join(lang, name + '.end.jdiff')
            jdiff = json.load(open(jd, encoding='utf-8-sig')) if os.path.exists(jd) else {}
            script, bank, warnings, widest = ending.convert(open(path, 'rb').read(), jdiff, fontpath)
            open(os.path.join(a.out, 'msg', name + '.es'), 'wb').write(script)
            open(os.path.join(a.out, 'msg', name + '.txb'), 'wb').write(bank)
            for w in warnings:
                print(f'{name}: {w}')
            print(f'{name:10} ending        {len(script):6} bytes, text {len(bank):6} bytes, widest line {widest}')
    if a.thcrap and (not want or 'musicroom' in want):     # the music room's titles and comments
        files, warnings = musicroom.banks(a.thcrap)
        for fname, data in files.items():
            open(os.path.join(a.out, 'msg', fname), 'wb').write(data)
        for w in warnings:
            print(f'musicroom: {w}')
        print(f'{"musicroom":10} text          {sum(len(d) for d in files.values()):6} bytes in {len(files)} files')
    os.makedirs(os.path.join(a.out, 'st'), exist_ok=True)
    for path in sorted(glob.glob(os.path.join(a.game, '*', 'stage*.std'))):
        name = os.path.splitext(os.path.basename(path))[0]
        if want and name not in want:
            continue
        data, n = std.convert(open(path, 'rb').read())
        open(os.path.join(a.out, 'st', name + '.stb'), 'wb').write(data)
        print(f'{name:10} background    {len(data):6} bytes  {n[0]} objects, {n[1]} quads, {n[2]} placed, {n[3]} ops')
    if not want or 'sfx' in want:
        n = sfx.build(a.game, os.path.join(a.out, 'sfx.bin'))
        print(f'{"sfx":10} sounds        {n:6} bytes')


if __name__ == '__main__':
    main()
