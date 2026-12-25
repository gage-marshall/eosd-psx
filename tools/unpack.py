#!/usr/bin/env python3
"""Unpack EoSD's PBG3 archives (紅魔郷XX.DAT) from your own copy of the game into game/XX/.

    tools/unpack.py GAME_DIR [--out game] [--list]

The format follows the th06 decompilation (src/pbg3/Pbg3Archive.cpp, IPbg3Reader.cpp, Pbg3Reader.cpp):
a bitstream read most-significant bit first, the magic "PBG3", a varint entry count and a varint offset
of the entry table. Each entry holds varints for the timestamp (high, low), checksum, data offset and
unpacked size, then a NUL-terminated name. The data is LZSS: a flag bit, then 8 literal bits, or a
13-bit dictionary position (0 ends the stream) and a 4-bit length (copy length + 3 bytes). The
dictionary is 8 KB, zeroed, and the write head starts at 1. The checksum is the sum of the compressed
bytes consumed.

The output is game data: it goes to game/, which git ignores. Never commit it.
"""
import argparse
import os
import sys
import unicodedata


class Bits:
    """An MSB-first bit reader over bytes; reads past the end give zero bits, as the game's do."""

    def __init__(self, data, pos=0):
        self.data = data
        self.bit = pos * 8

    def read(self, n):
        b = self.bit
        first, last = b >> 3, (b + n + 7) >> 3
        chunk = self.data[first:last]
        if len(chunk) < last - first:
            chunk = chunk + bytes(last - first - len(chunk))
        v = int.from_bytes(chunk, "big")
        v >>= (last << 3) - (b + n)
        self.bit = b + n
        return v & ((1 << n) - 1)

    def varint(self):
        return self.read((self.read(2) + 1) * 8)

    def string(self, limit=256):
        out = bytearray()
        for _ in range(limit):
            c = self.read(8)
            if c == 0:
                return bytes(out)
            out.append(c)
        raise ValueError("entry name not terminated")


def lzss_decode(raw, size):
    """Decode one entry. Returns (data, checksum of the compressed bytes consumed)."""
    data = raw + bytes(4)                   # reads past the end are zero
    dict_ = bytearray(0x2000)
    head = 1
    out = bytearray()
    bit = 0
    while True:
        # flag bit, then 8 bits (a literal) or 13 bits (a position); peek 17 bits at once
        b = bit >> 3
        v = int.from_bytes(data[b:b + 4].ljust(4, b"\0"), "big") >> (32 - 18 - (bit & 7)) & 0x3FFFF
        if v & 0x20000:
            c = (v >> 9) & 0xFF
            out.append(c)
            dict_[head] = c
            head = (head + 1) & 0x1FFF
            bit += 9
            continue
        pos = (v >> 4) & 0x1FFF
        if pos == 0:
            bit += 14
            break
        bit += 14
        b = bit >> 3
        n = (int.from_bytes(data[b:b + 2].ljust(2, b"\0"), "big") >> (16 - 4 - (bit & 7)) & 0xF) + 3
        bit += 4
        for i in range(n):
            c = dict_[(pos + i) & 0x1FFF]
            out.append(c)
            dict_[head] = c
            head = (head + 1) & 0x1FFF
    used = min((bit + 7) >> 3, len(raw))
    if len(out) != size:
        raise ValueError(f"unpacked {len(out)} bytes, expected {size}")
    return bytes(out), sum(raw[:used])


def read_archive(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"PBG3":
        raise ValueError(f"{path}: not a PBG3 archive")
    hdr = Bits(data, 4)
    count = hdr.varint()
    table = hdr.varint()
    t = Bits(data, table)
    entries = []
    for _ in range(count):
        t.varint(); t.varint()              # timestamp, unused
        csum, off, size = t.varint(), t.varint(), t.varint()
        name = t.string().decode("shift_jis")
        entries.append((name, off, size, csum))
    out = []
    for i, (name, off, size, csum) in enumerate(entries):
        end = entries[i + 1][1] if i + 1 < len(entries) else table
        out.append((name, data[off:end], size, csum))
    return out


def safe_name(name):
    parts = name.replace("\\", "/").split("/")
    if name.startswith(("/", "\\")) or any(p in ("", ".", "..") for p in parts):
        raise ValueError(f"unsafe entry name {name!r}")
    return os.path.join(*parts)


def find_archives(game_dir):
    """紅魔郷XX.DAT -> {XX: path}. macOS may hand back the name decomposed, so compare normalized."""
    found = {}
    for f in sorted(os.listdir(game_dir)):
        n = unicodedata.normalize("NFC", f)
        if n.upper().endswith(".DAT") and n.startswith("紅魔郷"):
            found[n[3:-4].upper()] = os.path.join(game_dir, f)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("game_dir", help="your EoSD folder (the one with 紅魔郷ST.DAT)")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "game"))
    ap.add_argument("--list", action="store_true", help="list the entries, unpack nothing")
    a = ap.parse_args()

    archives = find_archives(a.game_dir)
    if not archives:
        sys.exit(f"no 紅魔郷*.DAT in {a.game_dir}")
    bad = 0
    for tag, path in archives.items():
        entries = read_archive(path)
        total = sum(e[2] for e in entries)
        print(f"{tag}: {len(entries)} files, {total} bytes")
        for name, raw, size, csum in entries:
            if a.list:
                print(f"  {size:8}  {name}")
                continue
            try:
                body, got = lzss_decode(raw, size)
                if got != csum:
                    raise ValueError(f"checksum {got:#x}, expected {csum:#x}")
            except ValueError as e:
                print(f"  {name}: {e}", file=sys.stderr)
                bad += 1
                continue
            dst = os.path.join(a.out, tag, safe_name(name))
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            with open(dst, "wb") as f:
                f.write(body)
    if bad:
        sys.exit(f"{bad} entries failed")


if __name__ == "__main__":
    main()
