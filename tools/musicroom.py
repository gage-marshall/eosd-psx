#!/usr/bin/env python3
"""The music room's text, rendered at build time, in msgtext's TXB0 format: gen/msg/mtitles.txb, the
17 titles for the list, and gen/msg/mcmtNN.txb, track NN's comment ("No.n title", then up to seven
wrapped lines), loaded when the track is chosen.

The PC reads data/musiccmt.txt and draws its titles and comments with a Windows font at run time. Here
they come in English from the player's thcrap patch (themes.js for the titles, musiccmt.js for the
comments) in Touhou Biolinum at 10 px: the PC's list rows and comment box are 18 and 16 of its pixels
apart, 9 and 8 at half scale, and the comments run to seven lines once wrapped at 10 px (nine at 11).
Everything here is made from the player's copy of the patch: it goes to gen/, which git ignores.
"""
import json, os, struct, sys

import msgtext

PX = 10
WRAP = 252          # the comment box, x 48 to 300
LINES = 8
TRACKS = 17


def _json(path):
    return json.load(open(path, encoding='utf-8-sig')) if os.path.exists(path) else {}


def wrap(s, fontpath):
    out, cur = [], ''
    for w in msgtext.clean(s).split():
        t = (cur + ' ' + w).strip()
        if msgtext.natural_width(t, fontpath, PX) > WRAP and cur:
            out.append(cur)
            cur = w
        else:
            cur = t
    if cur:
        out.append(cur)
    return out


def pack(texts, fontpath):
    rendered = [msgtext.render(t, fontpath, 256, PX) for t in texts]
    out = bytearray(b'TXB0' + struct.pack('<I', len(rendered)))
    table = len(out)
    out += b'\0' * 8 * len(rendered)
    for k, (w, h, px) in enumerate(rendered):
        struct.pack_into('<IHH', out, table + 8 * k, len(out), w, h)
        out += px + b'\0' * ((-len(px)) & 3)
    return bytes(out)


def banks(thcrap):
    """{file name: TXB0 bytes}, and warnings"""
    lang = os.path.join(thcrap, 'repos', 'thpatch', 'lang_en')
    fontpath = os.path.join(thcrap, 'repos', 'nmlgc', 'script_latin', 'THBiolinum.ttf')
    themes = _json(os.path.join(lang, 'themes.js'))
    cmt = _json(os.path.join(lang, 'th06', 'musiccmt.js'))
    out, warn = {}, []
    out['mtitles.txb'] = pack([themes.get(f'th06_{n:02d}', f'Track {n}') for n in range(1, TRACKS + 1)], fontpath)
    for n in range(1, TRACKS + 1):
        lines = [f'No.{n} ' + themes.get(f'th06_{n:02d}', '')]
        for s in cmt.get(str(n), [])[1:]:
            lines += wrap(s, fontpath)
        if len(lines) > LINES:
            warn.append(f'track {n}: {len(lines)} lines, {LINES} shown')
        out[f'mcmt{n:02d}.txb'] = pack(lines[:LINES], fontpath)
    return out, warn


def main():
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    thcrap = sys.argv[1] if len(sys.argv) > 1 else os.environ.get('EOSD_THCRAP', '')
    if not thcrap:
        sys.exit('usage: tools/musicroom.py THCRAP_FOLDER (or set EOSD_THCRAP)')
    files, warn = banks(thcrap)
    os.makedirs(os.path.join(here, 'gen', 'msg'), exist_ok=True)
    for name, data in files.items():
        open(os.path.join(here, 'gen', 'msg', name), 'wb').write(data)
    for w in warn:
        print('musicroom:', w)
    print(f'musicroom: {len(files)} files, largest {max(len(d) for d in files.values())} bytes')


if __name__ == '__main__':
    main()
