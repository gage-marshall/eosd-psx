#!/usr/bin/env python3
"""Pack gen/ into one disc file, EOSD.DAT, for src/fs.c to read from the CD.

Layout, all little-endian:
  sector 0..: 'EPK0', count, then count entries of (FNV-1a hash of the path, first sector, size),
              sorted by hash; the index is padded to whole sectors
  then each file, starting on a sector of its own

The paths are the ones the game asks for (anm/title.bin, msg/st1.txb, ...). gen/test/ is left out: it
holds the pad scripts and switches the tools write for test runs. Everything here comes from the player's
copy of the game: the pack goes on their own disc and nowhere else.

Usage: tools/pack.py [--gen gen] [--out build/disc/EOSD.DAT]
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SECTOR = 2048


def fnv1a(s):
    h = 0x811C9DC5
    for c in s.encode('ascii'):
        h = ((h ^ c) * 0x01000193) & 0xFFFFFFFF
    return h


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--gen', default=os.path.join(HERE, 'gen'))
    ap.add_argument('--out', default=os.path.join(HERE, 'build', 'disc', 'EOSD.DAT'))
    a = ap.parse_args()
    files = []
    for root, dirs, names in os.walk(a.gen):
        dirs.sort()
        rel = os.path.relpath(root, a.gen)
        if rel == 'test' or rel.startswith('test' + os.sep):
            continue
        for n in sorted(names):
            if n.startswith('.') or n.endswith('.h'):
                continue
            p = n if rel == '.' else rel.replace(os.sep, '/') + '/' + n
            files.append((fnv1a(p), p, os.path.join(root, n)))
    files.sort()
    for i in range(1, len(files)):
        if files[i][0] == files[i - 1][0]:
            sys.exit(f'pack: {files[i - 1][1]} and {files[i][1]} share a hash')
    index_bytes = 8 + 12 * len(files)
    sector = (index_bytes + SECTOR - 1) // SECTOR
    index = struct.pack('<4sI', b'EPK0', len(files))
    body = bytearray()
    for h, p, path in files:
        d = open(path, 'rb').read()
        index += struct.pack('<III', h, sector, len(d))
        body += d
        body += bytes(-len(body) % SECTOR)
        sector += (len(d) + SECTOR - 1) // SECTOR
    index += bytes(-len(index) % SECTOR)
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    with open(a.out, 'wb') as f:
        f.write(index)
        f.write(body)
    print(f'pack: {len(files)} files, {(len(index) + len(body)) / 1048576:.1f} MB, index {len(index)} bytes '
          f'-> {a.out}')


if __name__ == '__main__':
    main()
