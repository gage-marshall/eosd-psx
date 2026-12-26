#!/usr/bin/env python3
"""The results screen's text, rendered at build time: gen/msg/result.txb, in msgtext's TXB0 format.
    0-3     the shot types' names, as the score tables head them (g_CharacterList)
    4       an unseen spell card's name, "??????" (TH_UNKNOWN_SPELLCARD)
    5-68    the 64 spell cards' names, by number, for the spell card pages
The PC draws these with a Windows font at run time; here they come in English from the player's thcrap
patch (spells.js) in Touhou Biolinum, like the dialogue. Made from the player's copy: gen/ is ignored.
"""
import json, os, struct, sys

import msgtext

CHARACTERS = ('Hakurei Reimu (Spirit)', 'Hakurei Reimu (Dream)',       # TH_EN_*, from the decomp
              'Kirisame Marisa (Devil)', 'Kirisame Marisa (Love)')
SPELLS = 64


def bank(thcrap):
    lang = os.path.join(thcrap, 'repos', 'thpatch', 'lang_en')
    fontpath = os.path.join(thcrap, 'repos', 'nmlgc', 'script_latin', 'THBiolinum.ttf')
    path = os.path.join(lang, 'th06', 'spells.js')
    spells = json.load(open(path, encoding='utf-8-sig')) if os.path.exists(path) else {}
    texts = list(CHARACTERS) + ['??????'] + [spells.get(str(i), '??????') for i in range(SPELLS)]
    rendered = [msgtext.render(t, fontpath, 256) for t in texts]
    out = bytearray(b'TXB0' + struct.pack('<I', len(rendered)))
    table = len(out)
    out += b'\0' * 8 * len(rendered)
    squeezed = []
    for k, (w, h, px) in enumerate(rendered):
        if msgtext.natural_width(texts[k], fontpath) > 256:
            squeezed.append(k)
        struct.pack_into('<IHH', out, table + 8 * k, len(out), w, h)
        out += px + b'\0' * ((-len(px)) & 3)
    return bytes(out), squeezed


if __name__ == '__main__':
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
    thcrap = sys.argv[1] if len(sys.argv) > 1 else os.environ.get('EOSD_THCRAP', '')
    data, sq = bank(thcrap)
    open(os.path.join(here, 'gen', 'msg', 'result.txb'), 'wb').write(data)
    print(f'resulttext: {len(data)} bytes, squeezed {sq}')
