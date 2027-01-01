"""Reproduce the three v90 binary deltas from an untouched gamefiles directory."""

import argparse
import hashlib
import struct
import tempfile
from pathlib import Path

from patch_myriad_scm import repair_scm, require

MAP = Path('data', 'maps_myriad')
SCM = MAP / 'main.scm'
SUB = MAP / 'illcomSUB' / 'ILLCOMSUB.COL'
SW = MAP / 'illcomSW' / 'ILLCOMSW.COL'
IMG = Path('models', 'MYRIAD.IMG')
DIR = IMG.with_suffix('.DIR')
WATER = MAP / 'waterpro.dat'
INPUT = {
    SUB: 'c00ae6dca50b6f35ab5617c12de1b59c960da57a6f3e78bcbb564c33588770ce',
    SW: '436dbe39058d9025bcfdc4ed32e3ac918a516482a45b77e5b6b8b0ec5b6f4eb5',
    IMG: '0bd18abc8142ea2d27d92ac7b53986839220e617775b87f9d6d1df0fcf729b1d',
    DIR: '3bfed388ce92b24803746c9df09ce29ac02ea018e712cac3ef2b3b6263db0c60',
    WATER: '62e4378c64883236d5742913a425a7fa4e8c36876994af0f46946706b35ebaf5',
}


def records(data: bytes):
    pos = 0
    while pos < len(data):
        tag, size, field = struct.unpack_from('<4sI24s', data, pos)
        end = pos + size + 8
        require(tag == b'COLL' and size >= 84 and end <= len(data), f'Bad COL record at {pos}')
        yield field.split(b'\0')[0].lower(), data[pos:end]
        pos = end


def repair_sub(sub: bytes, sw: bytes) -> bytes:
    targets = {b'xmodesign_nt', b'xmodesign_dy'}
    good = {name for name, row in records(sw)
            if name in targets and struct.unpack_from('<III', row, 72) == (0, 0, 9)}
    require(good == targets, 'Missing earlier SW box collision')
    out = bytearray()
    for name, row in records(sub):
        if name in targets:
            require(len(row) == 92 and row[72:] == bytes(20), f'Nonempty collision: {name!r}')
            good.remove(name)
        else:
            out.extend(row)
    require(not good and len(out) == len(sub) - 184, 'Missing empty duplicates')
    return bytes(out)


def radar_offsets(image: bytes, directory: bytes) -> dict:
    offsets = {}
    sector = 0
    for start, count, field in struct.iter_unpack('<II24s', directory):
        name = field.split(b'\0')[0].lower()
        require(start == sector and count > 0, f'Unexpected DIR extent: {name!r}')
        sector += count
        require(sector * 2048 <= len(image), 'Truncated IMG')
        if not name.startswith(b'radar'):
            continue
        pos = start * 2048
        tile = int(name[5:7])
        require(name == f'radar{tile:02}.txd'.encode() and tile not in offsets, 'Invalid radar ID')
        # The pinned TXDs have one D3D8 native texture, one 128x128 DXT1 mip.
        for delta, expected in ((0, (22, 8348)), (12, (1, 4)), (28, (21, 8308)), (40, (1, 8284))):
            require(struct.unpack_from('<II', image, pos + delta) == expected, f'Bad TXD {tile}')
        native = pos + 52
        require(image[native + 8:native + 16] == name[:7] + b'\0', 'Mismatched TXD name')
        require(struct.unpack_from('<HH4BI', image, native + 80) == (128, 128, 16, 1, 4, 1, 8192)
                and native + 92 + 8192 <= sector * 2048, f'Bad mip {tile}')
        offsets[tile] = native + 92
    require(sector * 2048 == len(image) and set(offsets) == set(range(64)), 'Incomplete radar archive')
    return offsets


def repair_radar(image: bytes, directory: bytes, water: bytes) -> bytes:
    offsets = radar_offsets(image, directory)
    ocean = image[offsets[47]:offsets[47] + 8]
    require(image[offsets[47]:offsets[47] + 8192] == ocean * 1024, 'Nonuniform water sample')
    result = bytearray(image)
    # Whole 4x4 blocks only. Leave the title art, city, credits and all other assets alone.
    for by in range(160, 256):
        for bx in range(102):
            for px in (4 * bx, 4 * bx + 3):
                for py in (4 * by, 4 * by + 3):
                    x = -2000 + (px + 0.5) * 500 / 128
                    y = 2000 - (py + 0.5) * 500 / 128
                    cell = int((x + 2448) / 32) * 128 + int((y + 2048) / 32)
                    require(water[5060 + cell] == 0, f'Dry radar block {bx},{by}')
            tile = (by // 32) * 8 + bx // 32
            pos = offsets[tile] + ((by % 32) * 32 + bx % 32) * 8
            result[pos:pos + 8] = ocean
    return bytes(result)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('gamefiles', type=Path)
    parser.add_argument('output', type=Path, help='new directory, outside the input tree')
    args = parser.parse_args()
    root, dest = args.gamefiles.resolve(), args.output.resolve()
    require(not dest.exists() and root not in dest.parents, 'Use a new directory outside gamefiles')

    def read(name: Path) -> bytes:
        data = (root / name).read_bytes()
        require(hashlib.sha256(data).hexdigest() == INPUT[name], f'Not the v90 file: {name}')
        return data

    rebuilt = {
        SCM: repair_scm((root / SCM).read_bytes()),
        SUB: repair_sub(read(SUB), read(SW)),
        IMG: repair_radar(read(IMG), read(DIR), read(WATER)),
    }
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        stage = Path(tmp) / 'output'
        for name, data in rebuilt.items():
            file = stage / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(data)
            require(file.read_bytes() == data, f'Output mismatch: {name}')
            print(hashlib.sha256(data).hexdigest(), len(data), name)
        stage.rename(dest)


if __name__ == '__main__':
    main()
