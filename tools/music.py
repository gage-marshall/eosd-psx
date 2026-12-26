#!/usr/bin/env python3
"""Build the music disc: the player's bgm/th06_NN.wav as XA ADPCM, for the CD drive to play.

Everything this writes is made from the player's copy of the game: it goes to build/music/ (ignored),
never into the repo, and the disc is for their own console.

- Each track is resampled to 37.8 kHz stereo (44.1 to 37.8 is exactly 6/7: a polyphase windowed-sinc
  filter), then stretched by under 0.05% so its loop (from the game's .pos file, in samples) is a whole
  number of XA sectors (2016 samples each), and led by under 53 ms of silence so the loop starts on a
  sector. The loop is repeated until the track lasts at least MIN_SECONDS, then a few seconds of the
  loop's start follow, for the seek back to land in time.
- Eight tracks share a file, one per XA channel (at 2x, 37.8 kHz stereo is one sector in eight); the
  drive plays the channel the game filters for. Files are MUSIC1.XA.. on the disc.
- gen/music.bin, for the game: 'MUS0', the count, then per track (by number, 1..17): the file, the
  channel, the channel sector to jump back from and the one to jump to.

Usage: tools/music.py --bgm ~/th06/th6-en/bgm  [--exe build/eosd.exe]  (then burn build/music/music.cue)
"""
import argparse
import os
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
SECTOR = 2016                   # stereo samples in an XA sector (18 groups of 112)
MIN_SECONDS = 240
TAIL_SECONDS = 4
AUDIO_SUB = bytes([1, 0, 0x64, 0x01])      # file 1, channel, realtime | form 2 | audio; stereo 37.8 kHz 4-bit


def read_wav(path):
    w = open(path, 'rb').read()
    ch, rate, bits = struct.unpack_from('<H', w, 22)[0], struct.unpack_from('<I', w, 24)[0], \
        struct.unpack_from('<H', w, 34)[0]
    if (ch, rate, bits) != (2, 44100, 16):
        raise ValueError(f'{path}: {ch} ch {rate} Hz {bits} bit, not 44.1 kHz 16-bit stereo')
    i = 12
    while w[i:i + 4] != b'data':
        i += 8 + struct.unpack_from('<I', w, i + 4)[0]
    n = struct.unpack_from('<I', w, i + 4)[0]
    return np.frombuffer(w[i + 8:i + 8 + n], '<i2').reshape(-1, 2).astype(np.float32)


def taps(phases=6, per=32):
    """a windowed sinc for 6x upsampling then 7x down: cut off below 37.8 kHz's Nyquist"""
    n = phases * per
    t = np.arange(n) - (n - 1) / 2
    fc = 0.92 * 18900 / (44100 * phases)        # of the upsampled rate
    h = 2 * fc * np.sinc(2 * fc * t) * np.kaiser(n, 8.0)
    return (h / h.sum() * phases).astype(np.float32)


def resample_67(x):
    """44.1 kHz to 37.8 kHz: y[6m + p] = sum_k h[6k + p] x[7m + floor(7p / 6) - k]"""
    h = taps()
    per = len(h) // 6
    pad = np.zeros((per + 8, x.shape[1]), np.float32)
    xp = np.concatenate([pad, x, pad])
    m_count = len(x) // 7
    y = np.zeros((m_count * 6, x.shape[1]), np.float32)
    for p in range(6):
        hp = h[p::6][::-1]                      # taps for k = per-1 .. 0, matched to rising indices
        for m0 in range(0, m_count, 100000):       # in blocks, to keep the index arrays small
            m1 = min(m_count, m0 + 100000)
            base = 7 * np.arange(m0, m1) + (7 * p) // 6 + len(pad) - (per - 1)
            idx = base[:, None] + np.arange(per)[None, :]
            for c in range(x.shape[1]):
                y[6 * m0 + p:6 * m1:6, c] = xp[idx, c] @ hp
    return y


def stretch(x, factor):
    """resample by a factor within 0.05% of 1, by cubic (Catmull-Rom) interpolation"""
    n = int(round(len(x) * factor))
    pos = np.arange(n) / factor
    i = np.floor(pos).astype(np.int64)
    f = (pos - i)[:, None].astype(np.float32)
    xp = np.concatenate([x[:1], x, x[-1:], x[-1:]])
    p0, p1, p2, p3 = xp[i], xp[i + 1], xp[i + 2], xp[i + 3]
    return p1 + 0.5 * f * (p2 - p0 + f * (2 * p0 - 5 * p1 + 4 * p2 - p3 + f * (3 * (p1 - p2) + p3 - p0)))


def track(wav, pos):
    """the track at 37.8 kHz, its loop on sector boundaries and repeated: (pcm, jump_from, jump_to)"""
    x = read_wav(wav)
    ls, le = struct.unpack('<II', open(pos, 'rb').read())
    le = min(le, len(x))
    y = resample_67(x[:le])
    ls_o, le_o = ls * 6 / 7, le * 6 / 7
    loop = le_o - ls_o
    want = max(1, round(loop / SECTOR)) * SECTOR
    y = stretch(y, want / loop)
    ls_s = int(round(ls_o * want / loop))
    lead = -ls_s % SECTOR
    y = np.concatenate([np.zeros((lead, 2), np.float32), y])
    ls_s += lead
    body, lp = y[:ls_s + want], y[ls_s:ls_s + want]
    k = 1
    while (len(body)) / 37800 < MIN_SECONDS:
        body = np.concatenate([body, lp])
        k += 1
    jump_from = len(body) // SECTOR             # the sector where the next repeat would begin
    tail = lp[:TAIL_SECONDS * 37800]
    out = np.concatenate([body, tail])
    out = np.clip(np.round(out), -32768, 32767).astype('<i2')
    return out, jump_from, ls_s // SECTOR, k


def encode(pcm, xaenc, tmp):
    with open(tmp, 'wb') as f:
        f.write(pcm.tobytes())
    with open(tmp, 'rb') as fi:
        enc = subprocess.run([xaenc], stdin=fi, capture_output=True, check=True).stdout
    os.remove(tmp)
    return [enc[i:i + 2304] for i in range(0, len(enc), 2304)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('--bgm', required=True, help="the player's bgm folder (th06_01.wav ..)")
    ap.add_argument('--game', default=os.path.join(HERE, 'game'))
    ap.add_argument('--out', default=os.path.join(HERE, 'build', 'music'))
    ap.add_argument('--gen', default=os.path.join(HERE, 'gen'))
    ap.add_argument('--exe', default=os.path.join(HERE, 'build', 'eosd.exe'), help='the EXE the disc boots')
    ap.add_argument('--xaenc', default=os.path.join(HERE, 'build', 'xaenc'))
    ap.add_argument('--no-disc', action='store_true', help="skip the music-only test disc (tools/disc.py makes the game's)")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    if not os.path.exists(a.xaenc):
        subprocess.run(['cc', '-O2', '-o', a.xaenc, os.path.join(HERE, 'ice-fairy', 'tools', 'disc', 'xaenc.c')],
                       check=True)
    tracks = []
    for n in range(1, 18):
        pcm, jf, jt, k = track(os.path.join(a.bgm, f'th06_{n:02}.wav'), os.path.join(a.game, 'MD', f'th06_{n:02}.pos'))
        secs = encode(pcm, a.xaenc, os.path.join(a.out, 'pcm.tmp'))
        tracks.append((n, secs, jf, jt))
        print(f'th06_{n:02}  {len(pcm) / 37800:6.1f} s, loop x{k}, back from sector {jf} to {jt}')
    # eight to a file, longest with longest
    order = sorted(tracks, key=lambda t: -len(t[1]))
    table = {}
    files = []
    for fi in range(0, len(order), 8):
        group = order[fi:fi + 8]
        n_rec = max(len(t[1]) for t in group) * 8
        silence = bytes(2304)
        recs = bytearray()
        for s in range(n_rec):
            c, i = s % 8, s // 8
            sub = bytearray(AUDIO_SUB)
            sub[1] = c
            if s + 1 == n_rec:
                sub[2] |= 0x80                  # end of file
            data = group[c][1][i] if c < len(group) and i < len(group[c][1]) else silence
            recs += bytes(sub) + bytes(sub) + data.ljust(2328, b'\0')
        name = f'MUSIC{fi // 8 + 1}.XA'
        path = os.path.join(a.out, name)
        open(path, 'wb').write(recs)
        files.append(f'{name}={path}')
        for c, t in enumerate(group):
            table[t[0]] = (fi // 8 + 1, c, t[2], t[3])
        print(f'{name}: {len(group)} tracks, {n_rec} sectors ({n_rec / 150:.0f} s at 2x)')
    idx = b'MUS0' + struct.pack('<I', 17)
    for n in range(1, 18):
        idx += struct.pack('<HHII', *table[n])
    os.makedirs(a.gen, exist_ok=True)
    open(os.path.join(a.gen, 'music.bin'), 'wb').write(idx)
    if a.no_disc:
        return
    cmd = [sys.executable, os.path.join(HERE, 'ice-fairy', 'tools', 'disc', 'mkdisc.py'), '--exe', a.exe,
           '--volume', 'EOSDMUSIC']
    for f in files:
        cmd += ['--xafile', f]
    cmd.append(os.path.join(a.out, 'music.bin'))
    subprocess.run(cmd, check=True)
    print(f'burn: cdrdao write --device 1 --speed 4 --driver generic-mmc -n {os.path.join(a.out, "music.cue")}')


if __name__ == '__main__':
    main()
