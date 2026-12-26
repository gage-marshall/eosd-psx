"""The game's dialogue scripts (msgN.dat), for the PSX: the decomp's MsgRawHeader and MsgRawInstr
(Gui.cpp), laid out so every instruction starts on a 4-byte boundary (the MIPS can't load a word from an
odd address; the PC's arguments follow strings of any length).

In:  s32 n; s32 offset[n]; then instructions: u16 time, u8 opcode, u8 size, size bytes of arguments.
Out: the same, with each instruction's arguments padded to a multiple of 4 and the offsets moved to
match. Text stays as the game has it (Shift-JIS), for the HUD's phase to draw.

The output is derived from game data: it goes to gen/, which git ignores.
"""
import struct

DELETE, STAGE_END, HALT = 0, 11, 10


def convert(data):
    n = struct.unpack_from('<i', data, 0)[0]
    offsets = struct.unpack_from('<%di' % n, data, 4)
    out = bytearray(struct.pack('<i', n) + b'\0' * 4 * n)
    done = {}
    warnings = []
    for i, o in enumerate(offsets):
        if o in done:               # scripts share bodies: keep them shared
            struct.pack_into('<i', out, 4 + 4 * i, done[o])
            continue
        start = len(out)
        done[o] = start
        struct.pack_into('<i', out, 4 + 4 * i, start)
        p = o
        while True:
            if p + 4 > len(data):
                warnings.append(f'script {i} runs off the end')
                break
            t, op, size = struct.unpack_from('<HBB', data, p)
            args = data[p + 4:p + 4 + size]
            pad = (-size) & 3
            out += struct.pack('<HBB', t, op, size + pad) + args + b'\0' * pad
            p += 4 + size
            if op == DELETE:
                break
    return bytes(out), warnings
