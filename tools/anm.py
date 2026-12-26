"""Reading EoSD's ANM files and their textures, as the game does (decomp: AnmManager::LoadAnm, LoadTexture).

An ANM file is one header (AnmRawEntry, 0x40 bytes), then numSprites offsets to sprites (id, x, y, w, h as
floats), then numScripts (id, offset) pairs, then the strings and the scripts' instructions. Its texture
is a PNG or JPG named in the header, with an optional second image whose brightness is the alpha. A name
starting with '@' is a render target the game creates empty.

D3D loads a texture rounded up to powers of two with no filtering (the image sits top-left, padded), and
the sprites' UVs are normalised by the header's width and height. So a 413x407 image in a 256x256 ANM
covers the texture's first 413/512 of each axis, scaled. `load` reproduces that: the texture comes back at
the header's size, in the coordinates the sprites use.
"""
import os
import struct
from dataclasses import dataclass

import numpy as np
from PIL import Image

HEADER = '<iiIiiIIIIII'
FORMATS = {0: 'unknown', 1: 'A8R8G8B8', 2: 'A1R5G5B5', 3: 'R5G6B5', 4: 'R8G8B8', 5: 'A4R4G4B4'}


@dataclass
class Sprite:
    id: int
    x: int
    y: int
    w: int
    h: int


@dataclass
class Anm:
    path: str
    width: int
    height: int
    format: int
    texture: str            # path as in the file, '@' for a render target
    alpha: str              # '' when there is none
    sprites: list
    scripts: list           # (id, offset)
    data: bytes
    rgb: np.ndarray = None  # float32 [h, w, 3], 0..1, at the header's size
    a: np.ndarray = None    # float32 [h, w]


def _cstr(d, o):
    return d[o:d.index(b'\0', o)].decode('shift_jis')


def _pow2(n):
    p = 1
    while p < n:
        p <<= 1
    return p


def _image(path):
    im = Image.open(path)
    rgb = np.asarray(im.convert('RGB'), np.float32) / 255
    a = np.asarray(im, np.float32)[..., 3] / 255 if im.mode == 'RGBA' else None
    return rgb, a


def _fit(x, w, h):
    """Pad to powers of two, then scale to the header's size (box filter when shrinking)."""
    ih, iw = x.shape[:2]
    pw, ph = _pow2(iw), _pow2(ih)
    if (iw, ih) == (w, h):
        return x
    pad = np.zeros((ph, pw) + x.shape[2:], np.float32)
    pad[:ih, :iw] = x
    if (pw, ph) == (w, h):
        return pad
    mode = 'RGB' if x.ndim == 3 else 'L'
    im = Image.fromarray((pad * 255 + 0.5).astype(np.uint8), mode).resize((w, h), Image.BOX)
    return np.asarray(im, np.float32) / 255


# A folder of replacement images (the English patch's lang_en/th06), or None. thcrap swaps a texture
# for one of the same name there, and takes its alpha from the replacement too.
PATCH_DIR = None


def patched(path):
    """The patch's replacement for an image, or the image itself."""
    if PATCH_DIR:
        p = os.path.join(PATCH_DIR, os.path.basename(path))
        if os.path.exists(p):
            return p
    return path


def load(path, with_texture=True):
    d = open(path, 'rb').read()
    ns, nsc, tid, w, h, fmt, ck, tpo, ido, apo, ver = struct.unpack_from(HEADER, d, 0)
    sprites = []
    for i in range(ns):
        so, = struct.unpack_from('<I', d, 0x40 + 4 * i)
        sid, x, y, sw, sh = struct.unpack_from('<Iffff', d, so)
        if any(v != int(v) for v in (x, y, sw, sh)):
            raise ValueError(f'{path}: sprite {sid} has fractional coordinates')
        x, y = int(x), int(y)
        if w and h and (x >= w or y >= h) and (x % w) + sw <= w and (y % h) + sh <= h:
            x, y = x % w, y % h     # past the texture's edge: Direct3D wraps (title04's Window, WAV, MIDI)
        sprites.append(Sprite(sid, x, y, int(sw), int(sh)))
    scripts = [struct.unpack_from('<II', d, 0x40 + 4 * ns + 8 * j) for j in range(nsc)]
    tex = _cstr(d, tpo)
    alpha = _cstr(d, apo) if apo else ''
    anm = Anm(path, w, h, fmt, tex, alpha, sprites, scripts, d)
    if with_texture and not tex.startswith('@'):
        here = os.path.dirname(path)
        src = os.path.join(here, os.path.basename(tex))
        rgb, a = _image(patched(src))
        if alpha and (a is None or patched(src) == src):
            a = np.asarray(Image.open(os.path.join(here, os.path.basename(alpha))).convert('L'), np.float32) / 255
        if a is None:
            a = np.ones(rgb.shape[:2], np.float32)
        anm.rgb, anm.a = _fit(rgb, w, h), _fit(a, w, h)
    return anm


# ANM instructions: <hBB time, opcode, argument bytes>, then the arguments.
# Argument formats by opcode, from the decomp's AnmManager::RunAnm.
OPS = {
    0: ('delete', ''), 1: ('sprite', 'i'), 2: ('scale', 'ff'), 3: ('alpha', 'i'),
    4: ('color', 'I'), 5: ('jump', 'i'), 6: ('nop', ''), 7: ('flipx', ''), 8: ('flipy', ''),
    9: ('rotation', 'fff'), 10: ('rotspeed', 'fff'), 11: ('scalespeed', 'ff'),
    12: ('alphainterp', 'ii'), 13: ('additive', ''), 14: ('normal', ''), 15: ('static', ''),
    16: ('spriterand', 'ii'), 17: ('move', 'fff'), 18: ('movelinear', 'fffi'),
    19: ('movedecel', 'fffi'), 20: ('movedecelfast', 'fffi'), 21: ('halt', ''),
    22: ('label', 'i'), 23: ('topleft', ''), 24: ('haltinvisible', ''), 25: ('posmode', 'i'),
    26: ('autorotate', 'i'), 27: ('scrollx', 'f'), 28: ('scrolly', 'f'), 29: ('visible', 'i'),
    30: ('scaleinterp', 'ffi'), 31: ('nozwrite', 'i'),
}


def instructions(anm, offset):
    """Yield (offset from the script's start, time, opcode, args) until the script's end:
    the first delete or static, or a jump with nothing after it."""
    d, o = anm.data, offset
    while True:
        t, op, n = struct.unpack_from('<hBB', d, o)
        fmt = OPS.get(op, ('?', ''))[1]
        raw = d[o + 4:o + 4 + n]
        args = struct.unpack_from('<' + fmt, raw) if len(raw) >= struct.calcsize('<' + fmt) else (raw,)
        yield o - offset, t, op, args
        o += 4 + n
        if op in (0, 15):
            return
        if o >= len(d):
            return
