#!/usr/bin/env python3
"""
ecl.py: the stage scripts (ecldataN.ecl) in fixed point, for src/ecl.c.

    tools/ecl.py game/ST/ecldata1.ecl gen/ecl/ecldata1.ecs [--stats]

The layout is kept byte for byte (header, sub offsets, instructions and their sizes); only the
argument words that the game reads as floats change, each by what the decomp's EclManager::RunEcl
does with it:

  f   a float:                                  16.16
  F   a float, or a float variable id (-10005.0 for F0): EclGetVarFloat
                                                16.16, or VAR | the variable's number
  r   a raw word that takes its type from the destination variable (SET_*, MATH_*): for a float
      destination as F, except that a variable is named by its integer id (EclGetVar); for an
      integer destination left alone
  i   an integer, or an integer variable id: left alone

VAR is 0x80000000: as 16.16 that is -32768.0, which no script uses. Variable numbers are the id's
distance from -10000 (I0 is 1 ... PLAYER_SHOT 25). Opcode numbers are read from EclManager.hpp
(the 1.02 set, with the BUILT_SINCE(100) opcodes). Instruction words beyond an instruction's own
size are never touched (some opcodes read 3 floats but carry 2).

The R3000 cannot load a word from an address that is not a multiple of 4, and the scripts are only
2-byte aligned (whole subs start at odd halfwords; SPELLCARD_START is 50 bytes), so the file is laid
out again: each instruction padded to a multiple of 4 (its size word grown to match), the relative
jumps (JUMP, LOOP, JUMP_xx: argument 1) moved with their targets, the header's offsets rewritten.
"""
import os
import re
import struct
import sys

VAR = 0x80000000
HERE = os.path.dirname(os.path.abspath(__file__))
DECOMP = os.path.join(HERE, '..', '..', 'th06', 'src')

FLOAT_VARS = {5, 6, 7, 8, 15, 16, 17, 18, 19, 20, 21, 23}   # F0-F3, self and player position, angle, distance

# argument words of each opcode, by name (the instruction's args, 4 bytes a word); 'o' is the
# destination variable of a SET_ or MATH_ opcode (an integer id), whose type decides the 'r' words
SPEC = {
    'LOOP': 'iii',
    'SET_INT': 'or', 'SET_FLOAT': 'or',
    'SET_INT_RAND': 'oi', 'SET_INT_RAND_MIN': 'oii',
    'SET_FLOAT_RAND': 'oF', 'SET_FLOAT_RAND_MIN': 'oFF',
    'MATH_INT_ADD': 'omm', 'MATH_INT_SUB': 'omm', 'MATH_INT_MUL': 'omm', 'MATH_INT_DIV': 'omm',
    'MATH_INT_MOD': 'omm', 'MATH_FLOAT_ADD': 'omm', 'MATH_FLOAT_SUB': 'omm', 'MATH_FLOAT_MUL': 'omm',
    'MATH_FLOAT_DIV': 'omm', 'MATH_FLOAT_MOD': 'omm',
    'MATH_LINE_ANGLE': 'oFFFF',
    'CMP_INT': 'ii', 'CMP_FLOAT': 'FF',
    'CALL': 'iif',
    'CALL_LSS': 'iifii', 'CALL_LEQ': 'iifii', 'CALL_EQU': 'iifii', 'CALL_GRE': 'iifii', 'CALL_GEQ': 'iifii',
    'CALL_NEQ': 'iifii',
    'MOVE_POSITION': 'FFF', 'MOVE_AXIS_SPEED': 'FFF', 'MOVE_VELOCITY': 'FF', 'MOVE_ANGULAR_VELOCITY': 'F',
    'MOVE_SPEED': 'F', 'MOVE_ACCELERATION': 'F', 'MOVE_RAND': 'ff', 'MOVE_RAND_IN_BOUNDS': 'ff',
    'MOVE_TOWARDS_PLAYER': 'fF',
    'MOVE_VELOCITY_INTERP_DECELERATE': 'iFf', 'MOVE_VELOCITY_INTERP_DECELERATE_FAST': 'iFf',
    'MOVE_VELOCITY_INTERP_ACCELERATE': 'iFf', 'MOVE_VELOCITY_INTERP_ACCELERATE_FAST': 'iFf',
    'MOVE_POSITION_INTERP_LINEAR': 'iFFF', 'MOVE_POSITION_INTERP_DECELERATE': 'iFFF',
    'MOVE_POSITION_INTERP_DECELERATE_FAST': 'iFFF', 'MOVE_POSITION_INTERP_ACCELERATE': 'iFFF',
    'MOVE_POSITION_INTERP_ACCELERATE_FAST': 'iFFF',
    'MOVE_BOUNDS_SET': 'ffff',
    # EclRawInstrBulletArgs: sprite and color (two shorts), count1, count2, speed1, speed2, angle1,
    # angle2, flags
    'BULLET_FAN_AIMED': 'iiiFFFFi', 'BULLET_FAN': 'iiiFFFFi', 'BULLET_CIRCLE_AIMED': 'iiiFFFFi',
    'BULLET_CIRCLE': 'iiiFFFFi', 'BULLET_OFFSET_CIRCLE_AIMED': 'iiiFFFFi', 'BULLET_OFFSET_CIRCLE': 'iiiFFFFi',
    'BULLET_RANDOM_ANGLE': 'iiiFFFFi', 'BULLET_RANDOM_SPEED': 'iiiFFFFi', 'BULLET_RANDOM': 'iiiFFFFi',
    'SHOOT_OFFSET': 'FFF',
    'BULLET_EFFECTS': 'iiiiFFFF',
    # EclRawInstrLaserArgs: sprite and color, angle, speed, start and end offsets, max length, max width,
    # then six integers
    'LASER_CREATE': 'iFFFFFfiiiiii', 'LASER_CREATE_AIMED': 'iFFFFFfiiiiii',
    'LASER_ROTATE': 'iF', 'LASER_ROTATE_FROM_PLAYER': 'iF',
    'LASER_OFFSET': 'ifff',
    'ENEMY_CREATE': 'iFFFii',
    'ORBIT_EFFECT': 'iffff',
    'ENEMY_SET_HITBOX': 'fff',
    'BULLET_RANK_INFLUENCE': 'ffiiii',
}


def opcodes(from_decomp=False):
    """EclOpcode and TimelineOpcode, in order: from src/eclops.h (committed, so a player's build needs no
    decomp checkout), or, for tools/genecl.py, which writes that, from the decomp's header"""
    if not from_decomp:
        hdr = open(os.path.join(HERE, '..', 'src', 'eclops.h'), encoding='utf-8').read()
        ops = {'OP': {}, 'TL': {}}
        for kind, name, num in re.findall(r'^#define (OP|TL)_(\w+) (\d+)$', hdr, re.M):
            ops[kind][int(num)] = name
        return ([ops['OP'][i] for i in range(len(ops['OP']))],
                [ops['TL'][i] for i in range(len(ops['TL']))])
    hdr = open(os.path.join(DECOMP, 'EclManager.hpp'), encoding='utf-8').read()
    out = {}
    for enum in ('EclOpcode', 'TimelineOpcode'):
        body = re.search(r'enum ' + enum + r'\s*\{(.*?)\};', hdr, re.S).group(1)
        names = re.findall(r'^\s*(?:ECL_OPCODE|TIMELINE_OPCODE)_(\w+),', body, re.M)
        out[enum] = names
    return out['EclOpcode'], out['TimelineOpcode']


def var_number(raw):
    """the variable an integer id names, or None"""
    v = struct.unpack('<i', struct.pack('<I', raw))[0]
    return -10000 - v if -10025 <= v <= -10001 else None


def to_fixed(raw, var_as_float, where, warn):
    """a float word (or a variable) as the port has it"""
    if not var_as_float:
        n = var_number(raw)
        if n is not None:
            return VAR | n
    f = struct.unpack('<f', struct.pack('<I', raw))[0]
    if var_as_float and f == int(f) and -10025 <= f <= -10001:
        return VAR | (-10000 - int(f))
    if f != f or abs(f) >= 32768:
        warn(f'{where}: float {f} out of range')
        return 0
    return int(round(f * 65536)) & 0xFFFFFFFF


def plain(raw, where, warn):
    """a float word that is only ever a number"""
    f = struct.unpack('<f', struct.pack('<I', raw))[0]
    if f != f or abs(f) >= 32768:
        warn(f'{where}: float {f} out of range')
        return 0
    return int(round(f * 65536)) & 0xFFFFFFFF


def convert(data, stats=None):
    ecl_ops, tl_ops = opcodes()
    out = bytearray(data)
    warnings = []
    warn = warnings.append
    sub_count, main_count = struct.unpack_from('<hh', data, 0)
    timeline = struct.unpack_from('<I', data, 4)[0]
    subs = struct.unpack_from(f'<{sub_count}I', data, 16)

    def word(off):
        return struct.unpack_from('<I', out, off)[0]

    def put(off, v):
        struct.pack_into('<I', out, off, v & 0xFFFFFFFF)

    for s, off in enumerate(subs):
        while True:
            time, op, size = struct.unpack_from('<ihh', data, off)
            if time == -1 or size <= 0:
                break
            name = ecl_ops[op] if op < len(ecl_ops) else f'?{op}'
            if stats is not None:
                stats[name] = stats.get(name, 0) + 1
            spec = SPEC.get(name, '')
            nargs = (size - 12) // 4
            dest_float = False
            for k, kind in enumerate(spec):
                if k >= nargs:
                    break
                a = off + 12 + 4 * k
                raw = word(a)
                where = f'sub {s} +{off - subs[s]:#x} {name} arg {k}'
                if kind == 'o':
                    dest_float = var_number(raw) in FLOAT_VARS
                elif kind == 'f':
                    put(a, plain(raw, where, warn))
                elif kind == 'F':
                    put(a, to_fixed(raw, True, where, warn))
                elif kind == 'r' and dest_float:
                    put(a, to_fixed(raw, False, where, warn))
                elif kind == 'm' and dest_float:
                    put(a, to_fixed(raw, True, where, warn))
            off += size
    # the timeline: creations carry a position (3 floats) first
    off = timeline
    while True:
        if struct.unpack_from('<h', data, off)[0] < 0:      # the end: time -1 (4 bytes, at the file's end)
            break
        time, arg0, op, size = struct.unpack_from('<hhhh', data, off)
        name = tl_ops[op] if op < len(tl_ops) else f'?{op}'
        if stats is not None:
            stats['timeline ' + name] = stats.get('timeline ' + name, 0) + 1
        if 'CREATE' in name:
            for k in range(3):
                a = off + 8 + 4 * k
                put(a, plain(struct.unpack_from('<I', data, a)[0], f'timeline {name}', warn))
        off += size
    return align(bytes(out), warn), warnings


JUMPS = ('JUMP', 'LOOP', 'JUMP_LSS', 'JUMP_LEQ', 'JUMP_EQU', 'JUMP_GRE', 'JUMP_GEQ', 'JUMP_NEQ')


def align(data, warn):
    """the converted file again, every instruction at a multiple of 4"""
    ecl_ops, tl_ops = opcodes()
    sub_count, main_count = struct.unpack_from('<hh', data, 0)
    timeline = struct.unpack_from('<I', data, 4)[0]
    subs = struct.unpack_from(f'<{sub_count}I', data, 16)
    head = 16 + 4 * sub_count
    out = bytearray(head)
    struct.pack_into('<hh', out, 0, sub_count, main_count)
    where = {}                      # old offset of an instruction -> new
    jumps = []                      # (new offset, old offset) of each relative jump
    new_subs = []
    for off in subs:
        new_subs.append(len(out))
        while True:
            time, op, size = struct.unpack_from('<ihh', data, off)
            if time == -1 or size <= 0:
                out += struct.pack('<i', -1) + bytes(8)
                break
            new = len(out)
            where[off] = new
            padded = (size + 3) & ~3
            ins = bytearray(data[off:off + size]) + bytes(padded - size)
            struct.pack_into('<h', ins, 6, padded)
            if op < len(ecl_ops) and ecl_ops[op] in JUMPS:
                jumps.append((new, off))
            out += ins
            off += size
    for new, old in jumps:
        rel = struct.unpack_from('<i', data, old + 16)[0]
        target = where.get(old + rel)
        if target is None:
            warn(f'jump at {old:#x} to {old + rel:#x}, not an instruction')
            continue
        struct.pack_into('<i', out, new + 16, target - new)
    while len(out) % 4:
        out.append(0)
    struct.pack_into(f'<{sub_count}I', out, 16, *new_subs)
    struct.pack_into('<I', out, 4, len(out))
    off = timeline                  # the timeline: its instructions padded the same way
    while True:
        if struct.unpack_from('<h', data, off)[0] < 0:
            out += struct.pack('<hh', -1, 0)
            break
        size = struct.unpack_from('<h', data, off + 6)[0]
        padded = (size + 3) & ~3
        ins = bytearray(data[off:off + size]) + bytes(padded - size)
        struct.pack_into('<h', ins, 6, padded)
        out += ins
        off += size
    return bytes(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    stats = {} if '--stats' in sys.argv else None
    data = open(args[0], 'rb').read()
    out, warnings = convert(data, stats)
    for w in warnings:
        print('ecl.py:', w, file=sys.stderr)
    if len(args) > 1:
        os.makedirs(os.path.dirname(args[1]) or '.', exist_ok=True)
        open(args[1], 'wb').write(out)
    if stats is not None:
        for k in sorted(stats, key=lambda k: -stats[k]):
            print(f'{stats[k]:5d} {k}')


if __name__ == '__main__':
    main()
