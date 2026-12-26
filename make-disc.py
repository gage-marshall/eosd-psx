#!/usr/bin/env python3
"""Make a PlayStation disc image of EoSD from your own copy of the game.

    1. Copy your EoSD folder (the one with 紅魔郷ST.DAT, bgm/ and thcrap/) into your-game/.
    2. Run this script (or double-click make-disc.bat, make-disc.command or make-disc.sh).
    3. Burn output/EoSD-PSX.cue, or open it in an emulator.

It unpacks and converts your copy's data, encodes the music, and builds the disc image. Nothing is
downloaded and nothing leaves your computer. The image holds the game's data, converted from your copy:
it is for your own use and must not be shared.

    python3 make-disc.py [GAME_FOLDER]      (default: your-game/)
"""
import glob
import hashlib
import os
import platform
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
GAME_DROP = os.path.join(HERE, 'your-game')
OUT = os.path.join(HERE, 'output')
LOG = os.path.join(OUT, 'make-disc.log')
TOOLS = os.path.join(HERE, 'tools')

# The archives of EoSD 1.02h, the version the decompilation (and so this port) follows. Another version
# may well work; it's only been tested with these.
KNOWN = {
    'CM': 'a899853d04e214ae4df8090bad7fd42698527027aa9dfccb4650fbb1d7828a0a',
    'ED': '3fbb51f00785c98d6b4141a7a5a303f5955df3d181d2f220c2c6e81d717e9fee',
    'IN': '65d7ee9c4303bcb39f5f08a0ceaf7004e47fccc8242fd73db54b31a911f41af0',
    'MD': '8f8db1918842857a63eb7c76e7f971fb931203a6239c26828304fa3ce12da911',
    'ST': '0f834a35aef2d73b05cffecc830c017dacbcc6f11b9a0611a9da2f3970a112e7',
    'TL': 'c05f4fa755602f9369d7cebd5689cf3655ec81bb746f5b269ee0faf3d5f0a020',
}


def say(msg=''):
    print(msg, flush=True)


def fail(msg):
    say()
    say('Stopped: ' + msg)
    if os.path.exists(LOG):
        say(f'The full log is in {LOG}')
    sys.exit(1)


def setup_console():
    """Japanese file names print on every console (Windows' defaults to a code page without them)."""
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding='utf-8', errors='replace')
        except (AttributeError, ValueError):
            pass
    os.environ['PYTHONIOENCODING'] = 'utf-8'


def check_python():
    if sys.version_info < (3, 8):
        fail(f'this needs Python 3.8 or newer; this is {platform.python_version()}.\n'
             '  Get the current one from https://www.python.org/downloads/')
    missing = []
    for mod, pkg in (('PIL', 'pillow'), ('numpy', 'numpy')):
        try:
            __import__(mod)
        except ImportError:
            missing.append(pkg)
    if not missing:
        return
    cmd = [sys.executable, '-m', 'pip', 'install', '--user'] + missing
    say(f'Python needs {" and ".join(missing)}, which it doesn\'t have yet. The command to add them is:')
    say('  ' + ' '.join(cmd))
    if input('Run it now? [Y/n] ').strip().lower() not in ('', 'y', 'yes'):
        fail('run that command, then this script again.')
    if subprocess.run(cmd).returncode != 0:
        fail('installing them didn\'t work; the error is above.')
    say()


def find_game(start):
    """The folder holding 紅魔郷ST.DAT: start itself, or up to three folders inside it."""
    if not os.path.isdir(start):
        return None
    for depth in range(4):
        pattern = os.path.join(start, *(['*'] * depth), '紅魔郷ST.DAT')
        hits = sorted(glob.glob(pattern))
        if hits:
            return os.path.dirname(hits[0])
    return None


def find_thcrap(game):
    """A thcrap folder with the English patch: in the game's folder, next to it, or in your-game/."""
    places = [game, os.path.dirname(game), GAME_DROP]
    for p in places:
        for c in sorted(glob.glob(os.path.join(p, '**', 'repos', 'thpatch', 'lang_en', 'th06'), recursive=True)):
            root = c[:-len(os.path.join('repos', 'thpatch', 'lang_en', 'th06'))].rstrip(os.sep)
            if os.path.exists(os.path.join(root, 'repos', 'nmlgc', 'script_latin', 'THBiolinum.ttf')):
                return root
    return None


def check_game(game):
    dats = {}
    for f in glob.glob(os.path.join(game, '*.DAT')):
        name = os.path.basename(f)
        if name.startswith('紅魔郷') and len(name) == 9:
            dats[name[3:5].upper()] = f
    missing = sorted(set(KNOWN) - set(dats))
    if missing:
        fail(f'your copy is missing {", ".join("紅魔郷" + m + ".DAT" for m in missing)} (in {game}).')
    other = [tag for tag, f in sorted(dats.items())
             if hashlib.sha256(open(f, 'rb').read()).hexdigest() != KNOWN.get(tag)]
    bgm = os.path.join(game, 'bgm')
    wavs = [os.path.join(bgm, f'th06_{n:02}.wav') for n in range(1, 18)]
    gone = [os.path.basename(w) for w in wavs if not os.path.exists(w)]
    if gone:
        fail(f'the music isn\'t all there: {len(gone)} of the 17 files are missing from {bgm}\n'
             f'  (the first: {gone[0]}). They come with the game, in its bgm folder.')
    return bgm, other


def platform_tag():
    s = platform.system()
    m = platform.machine().lower()
    arch = 'arm64' if m in ('arm64', 'aarch64') else 'x86_64'
    if s == 'Darwin':
        return 'macos'
    if s == 'Windows':
        return 'windows-x86_64'
    return f'linux-{arch}'


def find_program():
    """The game program: the release's prebuilt one, or a build from source if there's a compiler."""
    pre = os.path.join(HERE, 'bin', 'eosd.exe')
    if os.path.exists(pre):
        return pre
    built = os.path.join(HERE, 'build', 'eosd.exe')
    have_cc = os.environ.get('NEWSCC') or os.path.exists(os.path.join(HERE, 'ice-fairy', 'build', 'newscc'))
    if have_cc and platform.system() != 'Windows':
        say('Building the game program from source...')
        run(['sh', os.path.join(HERE, 'build.sh')], 'build the program')
        if os.path.exists(built):
            return built
    fail('the game program (bin/eosd.exe) isn\'t here.\n'
         '  Download the release zip from the project\'s Releases page: it includes it.')


def find_xaenc():
    """The music encoder: the release's prebuilt one for this system, or one compiled here."""
    tag = platform_tag()
    exe = '.exe' if tag.startswith('windows') else ''
    pre = os.path.join(HERE, 'bin', f'xaenc-{tag}{exe}')
    if os.path.exists(pre):
        if platform.system() == 'Darwin':       # a downloaded program is quarantined: this one is ours
            subprocess.run(['xattr', '-d', 'com.apple.quarantine', pre], capture_output=True)
        if not exe:
            os.chmod(pre, 0o755)
        return pre
    src = os.path.join(HERE, 'ice-fairy', 'tools', 'disc', 'xaenc.c')
    out = os.path.join(HERE, 'build', 'xaenc' + exe)
    if os.path.exists(out):
        return out
    for cc in ('cc', 'gcc', 'clang'):
        if shutil.which(cc) and os.path.exists(src):
            os.makedirs(os.path.dirname(out), exist_ok=True)
            if subprocess.run([cc, '-O2', '-o', out, src], capture_output=True).returncode == 0:
                return out
    fail(f'the music encoder for this system (bin/xaenc-{tag}{exe}) isn\'t here.\n'
         '  Download the release zip from the project\'s Releases page: it includes it.')


def run(cmd, what):
    """Run a step, its output to the log; on failure show its last lines."""
    with open(LOG, 'a', encoding='utf-8') as log:
        log.write(f'\n$ {" ".join(cmd)}\n')
        log.flush()
        r = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, cwd=HERE)
    if r.returncode != 0:
        tail = open(LOG, encoding='utf-8', errors='replace').read().splitlines()[-12:]
        say('\n'.join('  | ' + t for t in tail))
        fail(f'couldn\'t {what}.')


def step(n, total, what, verb, cmd):
    t = time.time()
    say(f'[{n}/{total}] {what}...')
    run(cmd, verb)
    say(f'      done in {time.time() - t:.0f} s')


def main():
    setup_console()
    say('EoSD for the PlayStation: making a disc image from your copy of the game')
    say()
    check_python()

    start = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else GAME_DROP
    os.makedirs(GAME_DROP, exist_ok=True)
    game = find_game(start)
    if not game:
        fail(f'no copy of EoSD found in {start}.\n'
             '  Copy your game\'s folder (the one with 紅魔郷ST.DAT in it) into that folder,\n'
             '  or give its location: python3 make-disc.py "path/to/your/game"')
    say(f'Your game:    {game}')
    bgm, other = check_game(game)
    if other:
        say(f'  Note: {", ".join("紅魔郷" + t + ".DAT" for t in other)} differ from version 1.02h, the one this')
        say('  was made for. It may still work; if something looks wrong, that\'s why.')
    thcrap = find_thcrap(game)
    if not thcrap:
        fail('the English patch (thcrap) wasn\'t found.\n'
             '  The port takes its English text and font from thcrap\'s English patch for EoSD.\n'
             '  Install thcrap with the English patch for th06 (https://www.thpatch.net),\n'
             '  then put its folder in your game\'s folder, or in your-game/.')
    say(f'English text: {thcrap}')
    program = find_program()
    xaenc = find_xaenc()
    say()

    os.makedirs(OUT, exist_ok=True)
    open(LOG, 'w', encoding='utf-8').write(f'make-disc {time.ctime()}\ngame {game}\nthcrap {thcrap}\n')
    py = [sys.executable]
    game_out = os.path.join(HERE, 'game')
    gen = os.path.join(HERE, 'gen')
    music = os.path.join(HERE, 'build', 'music')
    image = os.path.join(OUT, 'EoSD-PSX.bin')
    t0 = time.time()
    step(1, 4, 'Unpacking the game\'s archives', 'unpack the archives', py + [os.path.join(TOOLS, 'unpack.py'), game, '--out', game_out])
    step(2, 4, 'Converting the graphics, scripts, sounds and English text (the longest step)',
         'convert the game\'s data', py + [os.path.join(TOOLS, 'convert.py'), '--game', game_out, '--out', gen, '--thcrap', thcrap])
    step(3, 4, 'Encoding the music', 'encode the music', py + [os.path.join(TOOLS, 'music.py'), '--bgm', bgm, '--game', game_out, '--out', music, '--gen', gen,
               '--xaenc', xaenc, '--no-disc'])
    step(4, 4, 'Building the disc image', 'build the disc image', py + [os.path.join(TOOLS, 'disc.py'), '--exe', program, '--music', music, '--gen', gen, '--out', image])
    say()
    say(f'Done in {(time.time() - t0) / 60:.1f} minutes. Your disc image:')
    say(f'  {os.path.splitext(image)[0]}.cue  (with EoSD-PSX.bin beside it)')
    say()
    say('Burn it to a CD-R as a disc image (BIN/CUE) and play it on a PlayStation that runs burned')
    say('discs, or open the .cue in an emulator such as DuckStation. It holds the game\'s data,')
    say('converted from your copy: it is for you alone, please don\'t share it.')


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        fail('cancelled.')
