"""The names the PC draws with a Windows font at run time, rendered at build time: spell cards, bombs,
stage titles and song titles, in English from the player's thcrap patch.

One bank a stage, gen/msg/namesN.txb, in msgtext's TXB0 format, indexed the same for every stage:
    0-63    spell cards by number (spells.js); only the stage's own, the rest blank
    64-67   bombs: Reimu A, Reimu B, Marisa A, Marisa B (stringdefs.js, "th06 Bomb ...")
    68      the stage's title (stages.js)
    69, 70  its two songs, the stage's and the boss's (themes.js), after the PC's "♪"
A stage's spell cards are the SPELLCARD_START instructions in its ECL. Lines wider than the field are
squeezed to fit. Everything here is made from the player's copy: it goes to gen/, which git ignores.
"""
import json, os, struct

import ecl
import msgtext

SPELLS, BOMBS, STAGE, SONGS, COUNT = 0, 64, 68, 69, 71
MAX_W = 184         # the field is 192 wide
SONGS_OF = {1: (2, 3), 2: (4, 5), 3: (6, 7), 4: (8, 9), 5: (10, 11), 6: (12, 13), 7: (14, 15)}
BOMB_KEYS = ['th06 Bomb Reimu A', 'th06 Bomb Reimu B', 'th06 Bomb Marisa A', 'th06 Bomb Marisa B']


def _json(path):
    return json.load(open(path, encoding='utf-8')) if os.path.exists(path) else {}


def spells_in(data):
    """The spell card numbers a stage's ECL starts."""
    ecl_ops, _ = ecl.opcodes()
    sub_count, = struct.unpack_from('<h', data, 0)
    subs = struct.unpack_from(f'<{sub_count}I', data, 16)
    found = set()
    for off in subs:
        while True:
            time, op, size = struct.unpack_from('<ihh', data, off)
            if time == -1 or size <= 0:
                break
            if op < len(ecl_ops) and ecl_ops[op] == 'SPELLCARD_START':
                found.add(struct.unpack_from('<h', data, off + 14)[0])
            off += size
    return sorted(found)


def bank(stage, ecl_data, thcrap):
    lang, fontpath = msgtext.patch_files(thcrap)
    root = os.path.dirname(lang)
    spells = _json(os.path.join(lang, 'spells.js'))
    stages = _json(os.path.join(lang, 'stages.js'))
    themes = _json(os.path.join(root, 'themes.js'))
    defs = _json(os.path.join(root, 'stringdefs.js'))
    text = [''] * COUNT
    for n in spells_in(ecl_data):
        if 0 <= n < 64:
            text[SPELLS + n] = spells.get(str(n), '')
    for k, key in enumerate(BOMB_KEYS):
        text[BOMBS + k] = defs.get(key, '')
    text[STAGE] = stages.get(str(stage), '')
    for k, song in enumerate(SONGS_OF.get(stage, ())):
        name = themes.get(f'th06_{song:02d}', '')
        text[SONGS + k] = '\u266a' + name if name else ''
    lines = [msgtext.render(msgtext.clean(s), fontpath, MAX_W) if s else (4, msgtext.H, b'\0' * 2 * msgtext.H)
             for s in text]
    out = bytearray(b'TXB0' + struct.pack('<I', len(lines)))
    table = len(out)
    out += b'\0' * 8 * len(lines)
    for k, (w, h, px) in enumerate(lines):
        struct.pack_into('<IHH', out, table + 8 * k, len(out), w, h)
        out += px + b'\0' * ((-len(px)) & 3)
    squeezed = [s for s, (w, _, _) in zip(text, lines) if s and msgtext.natural_width(msgtext.clean(s), fontpath) > MAX_W]
    return bytes(out), squeezed
