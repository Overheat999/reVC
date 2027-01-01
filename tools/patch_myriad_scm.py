#!/usr/bin/env python3
"""
Deterministic, in-place whitelist patcher for Myriad Islands data/maps_myriad/main.scm.

Source input:
  C:\\Program Files (x86)\\RockstarGames\\GTA Myriad Islands\\data\\main.scm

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
"""

import hashlib
import shutil
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ORIG = Path(r'C:\Program Files (x86)\RockstarGames\GTA Myriad Islands\data\main.scm')
OUT_GF = ROOT / 'gamefiles' / 'data' / 'maps_myriad' / 'main.scm'
OUT_RL = ROOT / 'bin' / 'win-amd64-librw_d3d9-oal' / 'Release' / 'data' / 'maps_myriad' / 'main.scm'

sc_lines = (ROOT / 'src' / 'control' / 'ScriptCommands.h').read_text(errors='ignore').splitlines()


def enum_val(name: str) -> int:
    val = -1
    for ln in sc_lines:
        s = ln.split('//')[0].strip()
        if s.startswith('COMMAND_'):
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
    assert bytes(scm[pos:pos + 7]) == expected, f'{label} mismatch @{pos}'
    assert scm[pos + 7] == 0x00, f'{label} missing trailing ARGUMENT_END 0x00 @{pos + 7}'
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


def main() -> None:
    scm = bytearray(ORIG.read_bytes())
    orig_len = len(scm)
    orig_sha = hashlib.sha256(scm).hexdigest()[:16]

    vars_sz = struct.unpack_from('<I', scm, 3)[0]
    mi = scm.find(bytes([0xA4, 0x03]) + b'MAIN', vars_sz)
    assert mi == 35150 - 2 or mi == 35148, f'Unexpected MAIN offset: {mi}'

    # 1. Fix conversion opcodes
    mismatches = find_mismatches(scm, mi)
    assert len(mismatches) == 18, f'Expected 18 mismatches, got {len(mismatches)}'
    for pos, op, kind, t1, v1, t2, v2 in mismatches:
        dst_op = BY_KIND_TYPES[(kind, t1, t2)]
        struct.pack_into('<H', scm, pos, dst_op)
    print(f'[1] Fixed {len(mismatches)} conversion opcode mismatches.')

    # 2. MAIN startup threads (keep only MAIN_3149)
    assert bytes(scm[35398:35405]) == struct.pack('<HBi', OP_START, 0x01, mi + 3149)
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
    assert kept == 10 and disabled == 14 or (kept == 9 and disabled == 15), f'Unexpected keep={kept}, disabled={disabled}'
    print(f'  Summary: kept={kept} sites, disabled={disabled} sites.')

    # 4. Disable 4 #PICKUPSAVE creation sites ($var = -1 + GOTO next)
    print('[4] #PICKUPSAVE sites:')
    for pos, expected in PICKUPSAVE_SITES:
        assert bytes(scm[pos:pos + len(expected)]) == expected, f'PICKUPSAVE mismatch @{pos}'
        var_off = struct.unpack_from('<H', expected, 22)[0]
        patch = (
            struct.pack('<HBHBb', OP_SET_V, 0x02, var_off, 0x04, -1) +
            struct.pack('<HBi', OP_GOTO, 0x01, pos + len(expected)) +
            b'\x00' * (len(expected) - 14)
        )
        assert len(patch) == len(expected)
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
        assert actual == expected, f'{desc} mismatch @{pos}: {actual.hex(" ")} != {expected.hex(" ")}'
        assert len(replacement) == len(expected)
        scm[pos:pos + len(expected)] = replacement
        print(f'  PATCHED  @{pos:6d}: {desc}')

    assert len(scm) == orig_len
    assert len(find_mismatches(scm, mi)) == 0

    OUT_GF.write_bytes(scm)
    if OUT_RL.parent.exists():
        shutil.copy2(OUT_GF, OUT_RL)
    new_sha = hashlib.sha256(scm).hexdigest()[:16]
    print(f'\nDONE! orig_sha={orig_sha} -> new_sha={new_sha} ({len(scm)} B)')


if __name__ == '__main__':
    main()
