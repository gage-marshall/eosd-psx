#!/usr/bin/env python3
"""Warn when a hot loop and a function it calls on every pass share I-cache lines.

The R3000A's I-cache is 4 KB, direct-mapped, 16-byte lines: two functions whose addresses are equal
modulo 4096 evict each other, and a loop that calls such a function misses on every call. In Stage 6
that cost the effect update 22 lines a frame, from a change elsewhere that only moved code. Functions
within 4 KB of each other never collide, so hot loops are kept beside their callees (effect.c); this
checks the pairs that matter after each link.

usage: tools/icache.py build/eosd.out"""
import os
import subprocess
import sys

# (loop, callee): the callee runs on every pass of the loop
PAIRS = [
    ('effects_update', 'anm_run_quick'),
    ('effects_draw', 'anm_quads_add'),
    ('lasers_draw', 'anm_quads_add'),
    ('update_bullets', 'anm_run_quick'),
    ('bullets_update', 'anm_run_quick'),
    ('bullets_update', 'bullets_update_s'),
    ('items_update', 'fx_dir8'),
    ('enemies_update', 'run_ecl'),
]

def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    nm = os.path.join(root, 'ice-fairy/build/newscc/usr/bin/nm2.11')
    out = subprocess.run([nm, '-B', sys.argv[1]], capture_output=True, text=True,
                         env=dict(os.environ, NEWSCC_TIME='0')).stdout
    syms = sorted((int(p[0], 16), p[2]) for p in (l.split() for l in out.splitlines())
                  if len(p) >= 3 and p[1] in 'tT')
    spans = {}                          # name -> its (start, end)s: a static function may be in several files
    for i, (a, n) in enumerate(syms[:-1]):
        spans.setdefault(n, []).append((a, syms[i + 1][0]))
    span = dict((n, v[0]) for n, v in spans.items())
    def lines(se):                      # cache index -> the memory line there
        a, e = se
        return dict(((x >> 4) & 255, x >> 4) for x in range(a & ~15, e, 16))
    bad = 0
    for loop, callee in PAIRS:
        if loop not in span or callee not in span:
            continue
        lp = span[loop]
        cp = min(spans[callee], key=lambda se: abs(se[0] - lp[0]))     # the copy nearest the loop
        if lp[1] - lp[0] + cp[1] - cp[0] > 4096 - 32:
            continue                    # too big together to keep apart
        l, c = lines(lp), lines(cp)
        shared = [k for k in l if k in c and l[k] != c[k]]     # the same line of memory is no clash
        if shared:
            bad += 1
            print('icache: %s and %s share %d of the cache\'s 256 lines: move them together'
                  % (loop, callee, len(shared)), file=sys.stderr)
    return 0

if __name__ == '__main__':
    sys.exit(main())
