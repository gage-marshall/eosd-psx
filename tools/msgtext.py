"""Dialogue text for the PSX: the English patch's lines rendered at build time.

The PC draws dialogue with a Windows font at run time (DrawTextToTexture). Here each line is rendered on
the host from the player's own thcrap English patch (thpatch lang_en, msgN.dat.jdiff) in its own font,
Touhou Biolinum (OFL, from nmlgc/script_latin), at 11 px, bold as the PC's FW_BOLD, with the PC's black
shadow one pixel down and right. The coverage goes to three levels (none, 50%, opaque) like the sprites,
and each pixel to one of six indices, so one 4bpp CLUT per text colour draws any line:
    0 nothing   1 text   2 text at 50%   3 shadow   4 shadow at 50%   5 text at 50% over shadow
Text lines in the msg script take the line's index into the bank instead of their string.

thcrap's msg patches key a box of lines by the time of its first line and its order among the boxes that
start at that time ("135_0"); a box starts at line 0. Its English lines replace the box's lines in order;
lines the Japanese has beyond them go blank, and English lines beyond the Japanese's are added after the
box's last line. Intro lines (the boss's title and name) are keyed "TIME_h1_K".

Everything here is made from the player's copy of the game and patch: it goes to gen/, which git ignores.
"""
import json, os, re, struct
import numpy as np
from PIL import Image, ImageDraw, ImageFont

PX = 11             # the font's size, PSX pixels
H = 14              # a line's height: ascent, descent, shadow
BASE = 10           # the baseline
TEXT, INTRO = 3, 8  # MsgOpcode: TEXT_DIALOGUE, TEXT_INTRO
_font = {}


def font(path, px=PX):
    if (path, px) not in _font:
        _font[(path, px)] = ImageFont.truetype(path, px * 4)
    return _font[(path, px)]


def clean(s):
    """thcrap markup: <c$base$ruby> keeps the base; other tags go."""
    s = re.sub(r'<c\$([^$>]*)\$[^>]*>', r'\1', s)
    return re.sub(r'<[^>]*>', '', s).strip()


def natural_width(s, fontpath, px=PX):
    """A line's width in PSX pixels, unsqueezed."""
    return int(font(fontpath, px).getlength(s) / 4) + 2


def render(s, fontpath, max_w=None, px=PX):
    """A line as (width, height, 4bpp texels, low nibble first): width a multiple of 4. A line wider than
    max_w is squeezed to it. s is a string, or a list of (x, string) columns."""
    S = 4
    f = font(fontpath, px)
    parts = s if isinstance(s, list) else [(0, s)]          # [(x in PSX pixels, text)]: columns
    w = max(4, max(int(x + f.getlength(t) / S) for x, t in parts) + 3)
    big = Image.new('L', (w * S, H * S), 0)
    for x, t in parts:
        if t:
            ImageDraw.Draw(big).text((S + x * S, BASE * S), t, font=f, fill=255, anchor='ls',
                                     stroke_width=1, stroke_fill=255)
    if max_w and w > max_w:
        big = big.resize((max_w * S, H * S), Image.BOX)
        w = max_w
    cov = np.asarray(big.resize((w, H), Image.BOX), dtype=np.float32) / 255
    lt = np.where(cov < 0.25, 0, np.where(cov < 0.75, 1, 2))
    ls = np.zeros_like(lt)
    ls[1:, 1:] = lt[:-1, :-1]                       # the shadow, one down and right
    idx = np.where(lt == 2, 1, np.where(lt == 1, np.where(ls > 0, 5, 2),
                   np.where(ls == 2, 3, np.where(ls == 1, 4, 0)))).astype(np.uint8)
    cols = np.nonzero(idx.any(axis=0))[0]
    w = int(cols[-1]) + 1 if len(cols) else 4
    w = (w + 3) & ~3
    idx = idx[:, :w]
    if idx.shape[1] < w:
        idx = np.pad(idx, ((0, 0), (0, w - idx.shape[1])))
    packed = (idx[:, 0::2] | (idx[:, 1::2] << 4)).astype(np.uint8)
    return w, H, packed.tobytes()


def english(jdiff, script):
    """The patch's boxes for one script: {(time, k, kind): [lines]}, kind '' or 'h1'."""
    out = {}
    for key, v in (jdiff.get(str(script)) or {}).items():
        m = re.fullmatch(r'(\d+)_(?:(h\d)_)?(\d+)', key)
        if m and isinstance(v, dict) and 'lines' in v:
            out[(int(m.group(1)), int(m.group(3)), m.group(2) or '')] = [clean(x) for x in v['lines']]
    return out


def convert(data, jdiff, fontpath):
    """msgN.dat -> (aligned script with line indices, text bank, warnings, widest line)."""
    n = struct.unpack_from('<i', data, 0)[0]
    offsets = struct.unpack_from('<%di' % n, data, 4)
    out = bytearray(struct.pack('<i', n) + b'\0' * 4 * n)
    lines, done, warnings, widest = [], {}, [], 0

    def line_index(s):
        nonlocal widest
        w, h, px = render(s, fontpath)
        widest = max(widest, w)
        lines.append((w, h, px))
        return len(lines) - 1

    def emit(t, op, args):
        pad = (-len(args)) & 3
        out.extend(struct.pack('<HBB', t, op, len(args) + pad) + args + b'\0' * pad)

    for i, o in enumerate(offsets):
        if o in done:
            struct.pack_into('<i', out, 4 + 4 * i, done[o])
            continue
        done[o] = len(out)
        struct.pack_into('<i', out, 4 + 4 * i, len(out))
        en = english(jdiff, i) if jdiff else {}
        # gather the instructions, then group the text ones into boxes
        ins, p = [], o
        while p + 4 <= len(data):
            t, op, size = struct.unpack_from('<HBB', data, p)
            ins.append((t, op, data[p + 4:p + 4 + size]))
            p += 4 + size
            if op == 0:
                break
        boxes, seen = {}, {}
        cur = None
        for j, (t, op, a) in enumerate(ins):
            if op not in (TEXT, INTRO):
                continue
            who, ln = struct.unpack_from('<hh', a, 0)
            kind = 'h1' if op == INTRO else ''
            if ln == 0 or cur is None or cur[2] != kind:
                k = seen.get((t, kind), 0)
                seen[(t, kind)] = k + 1
                cur = (t, k, kind)
                boxes[cur] = []
            boxes[cur].append(j)
        text_for, extra_after = {}, {}
        for key, js in boxes.items():
            eng = en.get(key)
            if eng is None:
                if en:
                    warnings.append(f'script {i}: no English for box {key[0]}_{key[2] + "_" if key[2] else ""}{key[1]}')
                eng = []
            for m, j in enumerate(js):
                text_for[j] = eng[m] if m < len(eng) else ''
            if len(eng) > len(js):
                extra_after[js[-1]] = eng[len(js):]
        for j, (t, op, a) in enumerate(ins):
            if op in (TEXT, INTRO):
                who, ln = struct.unpack_from('<hh', a, 0)
                emit(t, op, struct.pack('<hhi', who, ln, line_index(text_for[j])))
                for m, s in enumerate(extra_after.get(j, [])):
                    emit(t, op, struct.pack('<hhi', who, ln + 1 + m, line_index(s)))
            else:
                emit(t, op, a)
    bank = bytearray(b'TXB0' + struct.pack('<I', len(lines)))
    table = len(bank)
    bank += b'\0' * 8 * len(lines)
    for k, (w, h, px) in enumerate(lines):
        struct.pack_into('<IHH', bank, table + 8 * k, len(bank), w, h)
        bank += px + b'\0' * ((-len(px)) & 3)
    return bytes(out), bytes(bank), warnings, widest


def patch_files(thcrap):
    """The English msg patches and the font, in a thcrap folder."""
    lang = os.path.join(thcrap, 'repos', 'thpatch', 'lang_en', 'th06')
    fontpath = os.path.join(thcrap, 'repos', 'nmlgc', 'script_latin', 'THBiolinum.ttf')
    return lang, fontpath


def load_jdiff(lang, name):
    path = os.path.join(lang, name + '.dat.jdiff')
    return json.load(open(path, encoding='utf-8')) if os.path.exists(path) else None
