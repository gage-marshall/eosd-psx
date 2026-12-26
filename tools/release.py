#!/usr/bin/env python3
"""Build the release zip: the repository's code (git archive of HEAD) and bin/, the prebuilt programs.

    tools/release.py VERSION        -> dist/eosd-psx-VERSION.zip

bin/ holds eosd.exe (built here from src/ with newscc: no game data goes into it) and the music encoder
(ice-fairy/tools/disc/xaenc.c) for each system: macOS (one binary for both chip types, with clang),
Windows (x86_64-w64-mingw32-gcc) and Linux x86_64 and arm64 (gcc in Docker, static). A player unzips it,
puts their game in your-game/ and runs make-disc: no compiler needed.

The zip holds only tracked files and those programs: game data can't get in. It refuses a dirty tree, so
the zip matches a commit.
"""
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BIN = os.path.join(HERE, 'bin')
XAENC = os.path.join(HERE, 'ice-fairy', 'tools', 'disc', 'xaenc.c')


def sh(cmd, **kw):
    print('  $ ' + ' '.join(cmd), flush=True)
    subprocess.run(cmd, check=True, cwd=HERE, **kw)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    ver = sys.argv[1]
    if subprocess.run(['git', 'status', '--porcelain', '--untracked-files=no'], cwd=HERE,
                      capture_output=True, text=True).stdout.strip():
        sys.exit('release: commit first (the zip is made from HEAD)')
    shutil.rmtree(BIN, ignore_errors=True)
    os.makedirs(BIN)

    print('the game program')
    sh(['sh', 'build.sh'])
    shutil.copy(os.path.join(HERE, 'build', 'eosd.exe'), os.path.join(BIN, 'eosd.exe'))

    print('the music encoder')
    sh(['cc', '-O2', '-arch', 'arm64', '-arch', 'x86_64', '-mmacosx-version-min=10.13',
        '-o', os.path.join(BIN, 'xaenc-macos'), XAENC])
    sh(['x86_64-w64-mingw32-gcc', '-O2', '-static', '-o', os.path.join(BIN, 'xaenc-windows-x86_64.exe'), XAENC])
    for arch, plat in (('x86_64', 'linux/amd64'), ('arm64', 'linux/arm64')):
        sh(['docker', 'run', '--rm', '--platform', plat, '-v', f'{HERE}:/src', '-w', '/src', 'alpine:3.20',
            'sh', '-c', f'apk add -q gcc musl-dev && gcc -O2 -static -o bin/xaenc-linux-{arch} '
                        'ice-fairy/tools/disc/xaenc.c'])

    print('the zip')
    os.makedirs(os.path.join(HERE, 'dist'), exist_ok=True)
    name = f'eosd-psx-{ver}'
    out = os.path.join(HERE, 'dist', name + '.zip')
    # the code, submodule included (git archive leaves submodules out)
    files = subprocess.run(['git', 'ls-files', '--recurse-submodules', '-z'], cwd=HERE, capture_output=True,
                           check=True).stdout.decode().split('\0')
    files = [f for f in files if f and os.path.isfile(os.path.join(HERE, f))]
    with zipfile.ZipFile(out, 'w', zipfile.ZIP_DEFLATED) as z:
        def add(path, arc):
            zi = zipfile.ZipInfo.from_file(path, arc)
            mode = os.stat(path).st_mode
            zi.external_attr = (mode & 0xFFFF) << 16          # keeps the launchers' and programs' x bit
            zi.compress_type = zipfile.ZIP_DEFLATED
            with open(path, 'rb') as f:
                z.writestr(zi, f.read())
        for f in files:
            add(os.path.join(HERE, f), f'{name}/{f}')
        for f in sorted(os.listdir(BIN)):
            add(os.path.join(BIN, f), f'{name}/bin/{f}')
        z.writestr(f'{name}/your-game/PUT YOUR GAME HERE.txt',
                   'Copy your EoSD folder (the one with 紅魔郷ST.DAT, bgm and thcrap in it) into this folder,\n'
                   'then run make-disc (make-disc.bat on Windows, make-disc.command on macOS, make-disc.sh on Linux).\n')
    print(f'{out}: {len(files)} files and {len(os.listdir(BIN))} programs, {os.path.getsize(out) // 1024} KB')


if __name__ == '__main__':
    main()
