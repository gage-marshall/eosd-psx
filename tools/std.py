#!/usr/bin/env python3
"""Convert a stage background file (.std) for the PSX: gen/st/stageN.stb.

The PC's file (Stage.hpp: StdRawHeader, StdRawObject, StdRawQuadBasic, StdRawInstance, StdRawInstr)
holds floats; every geometry value in the seven stages is a whole number in 16 bits, so geometry
becomes s16 and the camera script's numbers 16.16. Layout, little-endian, 4-byte aligned:

    header  'STB0', u16 objects, quads, instances, ops; u32 offsets of each table; u8 songs[4] (th06_NN)
    object  s8 layer, u8 0, u16 first quad, u16 quad count, s16 pos[3], size[3], s16 0   (20 bytes)
    quad    s16 script, s16 pos[3], s16 size[2]                                         (12 bytes)
    inst    s16 object, s16 pos[3]                                                      (8 bytes)
    op      s32 time, s16 opcode, s16 0, s32 args[3]                                    (16 bytes)

Op args: opcode 1 (fog) keeps its colour as is, the planes as 16.16; 3 and 4 (interpolations) keep
their frame counts; 0 and 2 (camera position and facing) are 16.16.
"""
import struct


def convert(d):
    nobj, nquad, inst_off, ops_off = struct.unpack_from('<hhii', d, 0)
    objects, quads = [], []
    for i in range(nobj):
        off, = struct.unpack_from('<I', d, 0x490 + 4 * i)
        oid, layer, flags = struct.unpack_from('<hbb', d, off)
        geo = struct.unpack_from('<6f', d, off + 4)
        first = len(quads)
        q = off + 28
        while True:
            typ, size, script, vm = struct.unpack_from('<hhhh', d, q)
            if typ < 0:
                break
            if typ != 0:
                raise ValueError(f'quad type {typ}')
            quads.append((script,) + tuple(int(v) for v in struct.unpack_from('<5f', d, q + 8)))
            q += size
        objects.append((layer, first, len(quads) - first) + tuple(int(v) for v in geo))
    insts = []
    o = inst_off
    while True:
        oid, = struct.unpack_from('<h', d, o)
        if oid < 0:
            break
        insts.append((oid,) + tuple(int(v) for v in struct.unpack_from('<3f', d, o + 4)))
        o += 16
    ops = []
    o = ops_off
    while o + 20 <= len(d):
        t, op, size = struct.unpack_from('<ihh', d, o)
        ai = struct.unpack_from('<3i', d, o + 8)
        af = struct.unpack_from('<3f', d, o + 8)
        if op == 1:
            args = (ai[0] & 0xFFFFFFFF, round(af[1] * 65536), round(af[2] * 65536))
        elif op in (3, 4, 5):
            args = ai
        else:
            args = tuple(round(v * 65536) for v in af)
        ops.append((t, op) + tuple(args))
        o += 20
        if t == -1 and len(ops) > 1:
            break
    for v in [x for ob in objects for x in ob[3:]] + [x for qd in quads for x in qd] + [x for i in insts for x in i]:
        if not -32768 <= v < 32768:
            raise ValueError(f'{v} out of 16 bits')

    songs = []
    for i in range(4):          # StdRawHeader's songPaths, 'bgm/th06_NN.mid'
        p = d[656 + 128 * i:656 + 128 * (i + 1)].split(b'\0')[0].decode('ascii', 'replace')
        songs.append(int(p[9:11]) if p.startswith('bgm/th06_') else 0)
    out = bytearray(b'STB0' + struct.pack('<4H', len(objects), len(quads), len(insts), len(ops)) + bytes(16) +
                    bytes(songs))
    offs = []
    offs.append(len(out))
    for ob in objects:
        out += struct.pack('<bBHH6hh', ob[0], 0, ob[1], ob[2], *ob[3:], 0)
    offs.append(len(out))
    for qd in quads:
        out += struct.pack('<6h', *qd)
    offs.append(len(out))
    for i in insts:
        out += struct.pack('<4h', *i)
    offs.append(len(out))
    for op in ops:
        out += struct.pack('<ihhIii' if op[1] == 1 else '<ihh3i', op[0], op[1], 0, *op[2:])
    struct.pack_into('<4I', out, 12, *offs)
    return bytes(out), (len(objects), len(quads), len(insts), len(ops))
