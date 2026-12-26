#!/usr/bin/env python3
"""Sound effects: the game's 26 WAVs (game/IN, 22050 Hz mono) as one SPU ADPCM bank, gen/sfx.bin.

The bank, little-endian: 'SFX0', the count, then for each file its offset from the data and its length
in bytes; the header is padded to 256 bytes so the data can go to the SPU in whole 64-byte blocks. Each
file is ADPCM (ice-fairy's encoder, tools/mkfrogs.py), ending in a silent block with the end flag, and
padded to 64 bytes. The files are in the order of the decomp's g_SoundEffectFiles (SoundPlayer.cpp),
which src/sound.c's table indexes. Reads the player's own copy; writes only to the ignored gen/.
"""
import os, struct, sys, wave

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "ice-fairy", "tools"))
from mkfrogs import adpcm               # noqa: E402

FILES = ["plst00", "enep00", "pldead00", "power0", "power1", "tan00", "tan01", "tan02", "ok00",
         "cancel00", "select00", "gun00", "cat00", "lazer00", "lazer01", "enep01", "nep00", "damage00",
         "item00", "kira00", "kira01", "kira02", "extend", "timeout", "graze", "powerup"]


def samples(path):
    with wave.open(path) as w:
        if w.getnchannels() != 1 or w.getframerate() != 22050:
            raise SystemExit(f"{path}: expected 22050 Hz mono")
        width, raw = w.getsampwidth(), w.readframes(w.getnframes())
    if width == 1:                      # 8-bit WAV is unsigned
        return [(b - 128) / 128 for b in raw]
    return [v / 32768 for v in struct.unpack(f"<{len(raw) // 2}h", raw)]


def build(game, out):
    blobs = [adpcm(samples(os.path.join(game, "IN", f + ".wav"))) for f in FILES]
    head = bytearray(b"SFX0" + struct.pack("<I", len(FILES)))
    off = 0
    for b in blobs:
        head += struct.pack("<II", off, len(b))
        off += len(b)
    head += bytes(256 - len(head))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(head + b"".join(blobs))
    return off


if __name__ == "__main__":
    game = sys.argv[1] if len(sys.argv) > 1 else "game"
    out = sys.argv[2] if len(sys.argv) > 2 else "gen/sfx.bin"
    n = build(game, out)
    print(f"{out}: {len(FILES)} sounds, {n} bytes of ADPCM")
