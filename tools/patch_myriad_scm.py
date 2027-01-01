#!/usr/bin/env python3
"""
Rebuild Myriad's main.scm into a new file. Accept the v90 whitelist build,
or a pinned original that reproduces that build exactly.

What it does (all equal-length in-place edits; file size and offsets stay identical):
  1. Fixes 18 real type-conversion opcode mismatches against src/control/ScriptCommands.h
     (skips false positive @153049 where 0x0092 is an int16 car model ID operand).
  2. MAIN startup threads: keeps ONLY MAIN_3149 (region dispatcher); disables the other 6
     via 7-byte GOTO pos+8 (skipping the trailing 0x00 ARGUMENT_END byte of 004F).
  3. MAIN_3149 sub-threads (24 create_thread sites): whitelist ONLY 9 pure world threads
     (MAIN_7685, MAIN_7991, MAIN_32032, MAIN_8738, MAIN_9069, MAIN_9266, MAIN_9396,
      MAIN_6105, MAIN_9660); disables the other 15 (3 easter eggs, 4 mission spheres,
      5 Russian/slow-mo minigames, 1 mixed mission+save thread).
  4. Replaces 4 #PICKUPSAVE creation sites with $var = -1 + GOTO next (avoids matching
     empty aPickUpsCollected[i] == 0 in CPickups::IsPickUpPickedUp(0)).
  5. Removes Mission 0 non-vanilla cheats: max_armour += 150, infinite_run_to 1,
     money += 1000, money += 110000, and sets both #ODIE_RING car generators to 0.
  6. Checks each axis of the dispatcher before truncation, retrying after WAIT.
"""

import argparse
import hashlib
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
V90_SHA = '58a1afefcdadd7f1adb7d28174c58a4ae541d5ba1e0290e99e0d40d3fef0d599'
REPAIRED_SHA = '48d75664314e8c16d07b7acded9bb08a8951fc9ff51e0b27c28d999c182a9eb3'

sc_lines = (ROOT / 'src' / 'control' / 'ScriptCommands.h').read_text(encoding='utf-8').splitlines()


def require(ok: bool, message: str) -> None:
    if not ok:
        raise ValueError(message)


def enum_val(name: str) -> int:
    val = -1
    skip = False
    for ln in sc_lines:
        s = ln.split('//')[0].strip()
        # v90 PC enables GInput. Its alternative occupies the same opcode.
        # Do not guess at the platform-specific tail of the enum.
        if val >= 0 and s.startswith('#'):
            if s == '#else':
                skip = True
            elif s == '#endif':
                skip = False
            elif s != '#ifdef SUPPORT_GINPUT_SCRIPT':
                break
            continue
        if not skip and s.startswith('COMMAND_'):
            tok = s.split(',')[0].strip()
            if '=' in tok:
                k, v = [x.strip() for x in tok.split('=')]
                val = int(v, 0)
                if k == name:
                    return val
            else:
                val += 1
                if tok == name:
                    return val
    raise RuntimeError(f'Missing enum {name}')


OP_NOP = enum_val('COMMAND_NOP')
OP_GOTO = enum_val('COMMAND_GOTO')
OP_SET_V = enum_val('COMMAND_SET_VAR_INT')
OP_START = enum_val('COMMAND_START_NEW_SCRIPT')

CONV_OPS = [
    (enum_val('COMMAND_CSET_VAR_INT_TO_VAR_FLOAT'), 2, 2, 'i_from_f'),
    (enum_val('COMMAND_CSET_VAR_FLOAT_TO_VAR_INT'), 2, 2, 'f_from_i'),
    (enum_val('COMMAND_CSET_LVAR_INT_TO_VAR_FLOAT'), 3, 2, 'i_from_f'),
    (enum_val('COMMAND_CSET_LVAR_FLOAT_TO_VAR_INT'), 3, 2, 'f_from_i'),
    (enum_val('COMMAND_CSET_VAR_INT_TO_LVAR_FLOAT'), 2, 3, 'i_from_f'),
    (enum_val('COMMAND_CSET_VAR_FLOAT_TO_LVAR_INT'), 2, 3, 'f_from_i'),
    (enum_val('COMMAND_CSET_LVAR_INT_TO_LVAR_FLOAT'), 3, 3, 'i_from_f'),
    (enum_val('COMMAND_CSET_LVAR_FLOAT_TO_LVAR_INT'), 3, 3, 'f_from_i'),
]
BY_KIND_TYPES = {(kind, t1, t2): op for op, t1, t2, kind in CONV_OPS}
SKIP_FALSE_POSITIVES = {153049}  # 00A5: create_car model 0x0092

# Relative labels (offset from 03A4 'MAIN') allowed to spawn inside MAIN_3149
WHITELIST_SUBTHREADS = {
    7685,   # indoor TP (2 spheres)
    7991,   # indoor TP (4 spheres)
    32032,  # building elevator (int 17)
    8738,   # simple area/gate
    9069,   # simple area/gate
    9266,   # simple area/gate
    9396,   # simple area/gate
    6105,   # boats/dock spawner
    9660,   # simple area/gate
}

# MAIN startup threads to disable (keep only MAIN_3149 @ 35398)
DISABLE_MAIN_THREADS = [
    (35413, 55640, 'MAIN_20492 (fly/random TP sphere)'),
    (35428, 36194, 'MAIN_1046  (save status $9)'),
    (35543, 56119, 'MAIN_20971 (coord HUD / assert source)'),
    (35558, 56588, 'MAIN_21440 (debug TP / key grab)'),
    (35573, 59680, 'MAIN_24532 (Reefer M1 trigger)'),
    (35588, 59208, 'MAIN_24060 (vehicle M2-13 trigger)'),
]

PICKUPSAVE_SITES = [
    (48093, bytes.fromhex('13 02 04 fe 04 03 06 9a 59 27 44 06 00 80 c1 c3 06 7b 14 2a 41 02 d8 02')),
    (48237, bytes.fromhex('13 02 04 fe 04 03 06 9a 59 27 44 06 00 80 c1 c3 06 7b 14 2a 41 02 d8 02')),
    (58522, bytes.fromhex('13 02 04 fe 04 03 06 9a 79 47 44 06 5c 57 8d c4 06 f6 28 c0 41 02 10 04')),
    (58639, bytes.fromhex('13 02 04 fe 04 03 06 9a 79 47 44 06 5c 57 8d c4 06 f6 28 c0 41 02 10 04')),
]


def disable_start_new_script(scm: bytearray, pos: int, expected_tgt: int, label: str) -> None:
    expected = struct.pack('<HBi', OP_START, 0x01, expected_tgt)
    require(scm[pos:pos + 7] == expected, f'{label} mismatch @{pos}')
    require(scm[pos + 7] == 0, f'{label} missing ARGUMENT_END @{pos + 7}')
    scm[pos:pos + 7] = struct.pack('<HBi', OP_GOTO, 0x01, pos + 8)
    next_op = struct.unpack_from('<H', scm, pos + 8)[0]
    print(f'  DISABLED @{pos:6d}: {label} -> GOTO {pos + 8} (next=0x{next_op:04X})')


def find_mismatches(buf: bytearray, mi: int):
    out = []
    for op, exp_t1, exp_t2, kind in CONV_OPS:
        pat = struct.pack('<H', op)
        pos = mi
        while True:
            pos = buf.find(pat, pos)
            if pos < 0 or pos + 8 > len(buf):
                break
            if pos in SKIP_FALSE_POSITIVES:
                pos += 1
                continue
            t1, t2 = buf[pos + 2], buf[pos + 5]
            if t1 in (2, 3) and t2 in (2, 3) and (t1 != exp_t1 or t2 != exp_t2):
                v1 = struct.unpack_from('<H', buf, pos + 3)[0]
                v2 = struct.unpack_from('<H', buf, pos + 6)[0]
                if ((t1 == 2 and v1 < 20000 and v1 % 4 == 0) or (t1 == 3 and v1 < 32)) and \
                   ((t2 == 2 and v2 < 20000 and v2 % 4 == 0) or (t2 == 3 and v2 < 32)):
                    out.append((pos, op, kind, t1, v1, t2, v2))
            pos += 1
    out.sort()
    return out


def whitelist(scm: bytearray) -> None:
    vars_sz = struct.unpack_from('<I', scm, 3)[0]
    mi = scm.find(bytes([0xA4, 0x03]) + b'MAIN', vars_sz)
    require(vars_sz == 34336 and mi == 35148, f'Unexpected MAIN offset: {mi}')

    # 1. Fix conversion opcodes
    mismatches = find_mismatches(scm, mi)
    require(len(mismatches) == 18, f'Expected 18 mismatches, got {len(mismatches)}')
    for pos, op, kind, t1, v1, t2, v2 in mismatches:
        dst_op = BY_KIND_TYPES[(kind, t1, t2)]
        struct.pack_into('<H', scm, pos, dst_op)
    print(f'[1] Fixed {len(mismatches)} conversion opcode mismatches.')

    # 2. MAIN startup threads (keep only MAIN_3149)
    require(scm[35398:35406] == struct.pack('<HBiB', OP_START, 1, mi + 3149, 0), 'Missing dispatcher')
    print('[2] MAIN startup threads (keeping MAIN_3149):')
    for pos, tgt, label in DISABLE_MAIN_THREADS:
        disable_start_new_script(scm, pos, tgt, label)

    # 3. MAIN_3149 sub-threads (whitelist ONLY 9 pure world threads)
    print('[3] MAIN_3149 sub-threads (whitelist):')
    kept = 0
    disabled = 0
    p = mi + 3149
    end = mi + 6105
    while p < end:
        if bytes(scm[p:p + 2]) == struct.pack('<H', OP_START) and scm[p + 2] == 0x01 and scm[p + 7] == 0x00:
            tgt = struct.unpack_from('<i', scm, p + 3)[0]
            rel_tgt = tgt - mi
            if rel_tgt in WHITELIST_SUBTHREADS:
                print(f'  KEEP     @{p:6d}: MAIN_{rel_tgt}')
                kept += 1
            else:
                disable_start_new_script(scm, p, tgt, f'MAIN_{rel_tgt}')
                disabled += 1
            p += 8
            continue
        p += 1
    require((kept, disabled) == (9, 15), f'Unexpected keep={kept}, disabled={disabled}')
    print(f'  Summary: kept={kept} sites, disabled={disabled} sites.')

    # 4. Disable 4 #PICKUPSAVE creation sites ($var = -1 + GOTO next)
    print('[4] #PICKUPSAVE sites:')
    for pos, expected in PICKUPSAVE_SITES:
        require(scm[pos:pos + len(expected)] == expected, f'PICKUPSAVE mismatch @{pos}')
        var_off = struct.unpack_from('<H', expected, 22)[0]
        patch = (
            struct.pack('<HBHBb', OP_SET_V, 0x02, var_off, 0x04, -1) +
            struct.pack('<HBi', OP_GOTO, 0x01, pos + len(expected)) +
            b'\x00' * (len(expected) - 14)
        )
        require(len(patch) == len(expected), f'PICKUPSAVE length @{pos}')
        scm[pos:pos + len(expected)] = patch
        print(f'  PATCHED  @{pos:6d}: $({var_off}) = -1 + GOTO {pos + len(expected)}')

    # 5. Remove Mission 0 non-vanilla cheats & #ODIE_RING car generators
    print('[5] Mission 0 vanilla cleanup:')
    m0_patches = [
        (81585, bytes.fromhex('5f 05 02 08 00 05 96 00'), b'\x00' * 8, 'max_armour += 150 -> NOP'),
        (81593, bytes.fromhex('30 03 02 08 00 04 01'), struct.pack('<HBi', OP_GOTO, 0x01, 81600), 'infinite_run_to 1 -> GOTO 81600'),
        (82283, bytes.fromhex('09 01 02 08 00 05 e8 03'), b'\x00' * 8, 'money += 1000 -> NOP'),
        (82291, bytes.fromhex('09 01 02 08 00 01 b0 ad 01 00'), b'\x00' * 10, 'money += 110000 -> NOP'),
        (83537, bytes.fromhex('4c 01 02 54 09 04 65'), bytes.fromhex('4c 01 02 54 09 04 00'), '#ODIE_RING gen $597 -> count 0'),
        (83586, bytes.fromhex('4c 01 02 58 09 04 65'), bytes.fromhex('4c 01 02 58 09 04 00'), '#ODIE_RING gen $598 -> count 0'),
    ]
    for pos, expected, replacement, desc in m0_patches:
        actual = bytes(scm[pos:pos + len(expected)])
        require(actual == expected, f'{desc} mismatch @{pos}: {actual.hex(" ")} != {expected.hex(" ")}')
        require(len(replacement) == len(expected), f'Invalid replacement length @{pos}')
        scm[pos:pos + len(expected)] = replacement
        print(f'  PATCHED  @{pos:6d}: {desc}')

    require(not find_mismatches(scm, mi), 'Unresolved conversion opcode mismatches')


def repair_scm(source: bytes, original_sha: str = '') -> bytes:
    require(len(source) == 157517, 'Unexpected SCM length')
    scm = bytearray(source)
    if original_sha:
        require(hashlib.sha256(source).hexdigest() == original_sha.lower(), 'Original SCM digest mismatch')
        whitelist(scm)
    require(hashlib.sha256(scm).hexdigest() == V90_SHA, 'Not the v90 whitelist SCM')
    table = 38483
    for opcode, arg, target in struct.iter_unpack('<HBi', scm[table:table + 700]):
        require((opcode, arg) == (OP_GOTO, 1) and 39183 <= target <= 41246, 'Unexpected region table')

    def var(offset: int) -> bytes:
        return struct.pack('<BH', 2, offset)

    def op(name: str) -> bytes:
        return struct.pack('<H', enum_val('COMMAND_' + name))

    x, y, region, jump = map(var, (340, 344, 356, 360))
    # Keep WAIT 250. A standalone player test needs no ANDOR 0. Invalidate the
    # published region so that active child scripts can leave an old cell.
    code = bytearray(op('SET_VAR_INT') + region + b'\x04\xff')
    code += scm[38306:38372]  # player test, failure -> WAIT, coordinates, offsets and division
    code += op('ANDOR') + b'\x04\x03'  # four tests
    for axis in (x, y):
        # INT8 0 is expanded by CollectParameters to the bit pattern of float +0.
        code += op('IS_FLOAT_VAR_GREATER_OR_EQUAL_TO_NUMBER') + axis + b'\x04\x00'
        code += op('IS_NUMBER_GREATER_THAN_FLOAT_VAR') + struct.pack('<Bf', 6, 10.0) + axis
    code += op('GOTO_IF_FALSE') + struct.pack('<Bi', 1, 38297)
    code += op('CSET_VAR_INT_TO_VAR_FLOAT') + x + x
    code += op('CSET_VAR_INT_TO_VAR_FLOAT') + region + y
    code += op('MULT_INT_VAR_BY_VAL') + region + b'\x04\x0a'
    code += op('ADD_INT_VAR_TO_INT_VAR') + region + x
    code += op('SET_VAR_INT_TO_VAR_INT') + jump + region
    code += op('MULT_INT_VAR_BY_VAL') + jump + b'\x04\x07'
    code += op('ADD_VAL_TO_INT_VAR') + jump + struct.pack('<Bi', 1, table)
    code += op('NOP') + op('GOTO') + jump
    require(len(code) == table - 38302, 'Dispatcher no longer fits')
    scm[38302:table] = code
    require(len(scm) == len(source) and not find_mismatches(scm, 35148), 'Invalid rebuilt SCM')
    require(hashlib.sha256(scm).hexdigest() == REPAIRED_SHA, 'Rebuilt SCM digest mismatch; check ScriptCommands.h')
    return bytes(scm)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--original-sha256', default='', help='only for a separately verified pre-whitelist original')
    args = parser.parse_args()
    result = repair_scm(args.source.read_bytes(), args.original_sha256)
    with args.output.open('xb') as out:
        out.write(result)
    print(args.output, hashlib.sha256(result).hexdigest())


if __name__ == '__main__':
    main()
