#!/usr/bin/env python3
"""Build the game's disc image, build/disc/eosd.bin and .cue, from the player's own converted copy.

On the disc: SYSTEM.CNF, EOSD.EXE, EOSD.DAT (gen/, packed by tools/pack.py) and MUSIC1-3.XA (the bgm,
from tools/music.py). The image holds the game's data: it is for the player's own console, never to be
shared.

Usage, after ./build.sh, tools/convert.py and tools/music.py --bgm <the game's bgm folder>:
  tools/disc.py [--exe build/eosd.exe] [--music build/music] [--out build/disc/eosd.bin]
"""
import argparse
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--exe', default=os.path.join(HERE, 'build', 'eosd.exe'))
    ap.add_argument('--music', default=os.path.join(HERE, 'build', 'music'))
    ap.add_argument('--gen', default=os.path.join(HERE, 'gen'))
    ap.add_argument('--out', default=os.path.join(HERE, 'build', 'disc', 'eosd.bin'))
    a = ap.parse_args()
    out_dir = os.path.dirname(a.out)
    dat = os.path.join(out_dir, 'EOSD.DAT')
    if not os.path.exists(a.exe):
        sys.exit(f'disc: no {a.exe}: run ./build.sh first')
    if not os.path.exists(os.path.join(a.gen, 'music.bin')):
        sys.exit('disc: no gen/music.bin: run tools/music.py --bgm <the game\'s bgm folder> first')
    xa = sorted(glob.glob(os.path.join(a.music, 'MUSIC*.XA')))
    if len(xa) != 3:
        sys.exit(f'disc: {len(xa)} MUSIC*.XA in {a.music}, not 3: run tools/music.py first')
    subprocess.run([sys.executable, os.path.join(HERE, 'tools', 'pack.py'), '--gen', a.gen, '--out', dat],
                   check=True)
    cmd = [sys.executable, os.path.join(HERE, 'ice-fairy', 'tools', 'disc', 'mkdisc.py'),
           '--exe', a.exe, '--exe-name', 'EOSD.EXE', '--volume', 'EOSD', '--file', f'EOSD.DAT={dat}']
    for f in xa:
        cmd += ['--xafile', f'{os.path.basename(f)}={f}']
    cmd.append(a.out)
    subprocess.run(cmd, check=True)
    print(f'disc: {a.out} and its .cue; burn it with, e.g.:\n'
          f'  cdrdao write --speed 4 --driver generic-mmc -n {os.path.splitext(a.out)[0]}.cue')


if __name__ == '__main__':
    main()
