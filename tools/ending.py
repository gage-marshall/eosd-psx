#!/usr/bin/env python3
"""The endings and the staff roll (data/end*.end, data/staff00.end), for src/ending.c.

The PC's .end files are text: '@' commands (backgrounds, waits, fades, music, the staff roll's
sprites) and lines of Japanese, drawn at run time with a Windows font. Here each script becomes
gen/msg/NAME.es, the same commands in ASCII, and its text becomes gen/msg/NAME.txb (msgtext's TXB0):
the English patch's lines (thcrap's lang_en/th06/NAME.end.jdiff, keyed by a box's first line, one
entry a line shown) in Touhou Biolinum at 10 px. A text line becomes '@T n', n its line in the bank
(-1 blank). '@b data/end/X.jpg' becomes '@b X', '@m bgm/th06_NN.mid' '@m NN', '@F data/X.end' '@F X'.

thcrap's <c$Name:$12345678> puts Name in a column as wide as "12345678", so the speech lines up after
it. Everything here is made from the player's copy of the game and the patch: it goes to gen/, which git
ignores.
"""
import json, os, re, sys, unicodedata, struct

import msgtext

PX = 10
MAX_W = 256         # a text slot, 4bpp, one texture page wide


def _columns(s, fontpath):
    """thcrap's line markup as [(x, text)] columns."""
    m = re.match(r'<c\$([^$>]*)\$([^>]*)>(.*)', s)
    if not m:
        return [(0, msgtext.clean(s))]
    label, ref, rest = m.group(1), m.group(2), msgtext.clean(m.group(3))
    w = msgtext.natural_width(ref, fontpath, PX) - 2
    return [(0, label), (w, rest)] if label else [(w, rest)]


def convert(raw, jdiff, fontpath):
    """(script bytes, TXB0 bytes, warnings, widest)"""
    src = raw.decode('cp932').replace('\r', '').split('\n')
    out, lines, warn, widest = [], [], [], 0
    i = 0
    while i < len(src):
        s = src[i].replace('\x00', ' ').rstrip()      # the PC's parameters end in NULs
        if s.startswith('@'):
            op, arg = s[1:2], s[2:].strip()
            if op == 'b':
                arg = os.path.splitext(os.path.basename(arg))[0]
            elif op == 'm':
                m = re.search(r'th06_(\d+)', arg)
                arg = str(int(m.group(1))) if m else '0'
            elif op == 'F':
                arg = os.path.splitext(os.path.basename(arg))[0]
            out.append('@' + op + ' '.join(arg.split()))
            i += 1
            continue
        if not s.strip(' '):
            i += 1
            continue
        k = i                               # a box: the text lines up to the next command or blank
        while i < len(src) and src[i].rstrip() and not src[i].startswith('@'):
            i += 1
        english = (jdiff.get(str(k)) or {}).get('lines')
        if english is None:                 # no translation: the line as it is, full-width made ASCII
            english = [unicodedata.normalize('NFKC', t).strip() for t in src[k:i]]
            if any(english):
                warn.append(f'line {k}: no English, kept: {english}')
        for t in english:
            cols = _columns(t, fontpath) if t.strip() else []
            if not any(c[1] for c in cols):
                out.append('@T-1')
                continue
            w, h, px = msgtext.render(cols, fontpath, MAX_W, PX)
            widest = max(widest, max(int(x + msgtext.font(fontpath, PX).getlength(c) / 4) for x, c in cols))
            out.append(f'@T{len(lines)}')
            lines.append((w, h, px))
    script = ('\n'.join(out) + '\n').encode('ascii') + b'\0'
    bank = bytearray(b'TXB0' + struct.pack('<I', len(lines)))
    table = len(bank)
    bank += b'\0' * 8 * len(lines)
    for n, (w, h, px) in enumerate(lines):
        struct.pack_into('<IHH', bank, table + 8 * n, len(bank), w, h)
        bank += px + b'\0' * ((-len(px)) & 3)
    return script, bytes(bank), warn, widest


def main():
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    thcrap = sys.argv[1] if len(sys.argv) > 1 else os.environ.get('EOSD_THCRAP', '')
    if not thcrap:
        sys.exit('usage: tools/ending.py THCRAP_FOLDER (or set EOSD_THCRAP)')
    lang, fontpath = msgtext.patch_files(thcrap)
    import glob
    os.makedirs(os.path.join(here, 'gen', 'msg'), exist_ok=True)
    for path in sorted(glob.glob(os.path.join(here, 'game', '*', '*.end'))):
        name = os.path.splitext(os.path.basename(path))[0]
        jd = os.path.join(lang, name + '.end.jdiff')
        jdiff = json.load(open(jd, encoding='utf-8-sig')) if os.path.exists(jd) else {}
        script, bank, warn, widest = convert(open(path, 'rb').read(), jdiff, fontpath)
        open(os.path.join(here, 'gen', 'msg', name + '.es'), 'wb').write(script)
        open(os.path.join(here, 'gen', 'msg', name + '.txb'), 'wb').write(bank)
        for w in warn:
            print(f'{name}: {w}')
        print(f'{name:8} ending  {len(script):5} bytes, text {len(bank):6} bytes, widest {widest}')


if __name__ == '__main__':
    main()
