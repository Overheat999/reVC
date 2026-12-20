import argparse
import hashlib
import os
import shutil
import struct
from pathlib import Path

SECTOR_SIZE = 2048
DIR_RECORD_SIZE = 32
RW_CLUMP = 0x0010
RW_TEXDICT = 0x0016

DEFAULT_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
DEFAULT_RELEASE_DIR = os.path.join(DEFAULT_ROOT, 'bin', 'win-amd64-librw_d3d9-oal', 'Release')
DEFAULT_GAMEFILES_DIR = os.path.join(DEFAULT_ROOT, 'gamefiles')

# Custom aircraft & helicopter models stored inside gta3.img (3 vanilla slot replacements + 9 custom IDs 4800..4808)
FIXEDWING_MODELS = (
    'fighter.dff', 'fighter.txd',
    'f18.dff', 'f18.txd',
    'skimmer.dff', 'skimmer.txd',
    'dodo.dff', 'dodo.txd',
    'su27.dff', 'su27.txd',
    'mig29.dff', 'mig29.txd',
    'shamal.dff', 'shamal.txd',
    'su25.dff', 'su25.txd',
    'f5f.dff', 'f5f.txd',
    'f15e.dff', 'f15e.txd',
    'uh60.dff', 'uh60.txd',
    'ah6.dff', 'ah6.txd',
)

# Companion runtime files under Release/ synced cleanly via gamefiles/ (excluding gta3.dir which is handled alongside gta3.img)
COMPANION_FILES = (
    os.path.join('models', 'coll', 'vehicles.col'),
    os.path.join('data', 'default.ide'),
    os.path.join('data', 'handling.ini'),
    os.path.join('data', 'carcols.dat'),
    os.path.join('data', 'aircraft.ini'),
    os.path.join('data', 'heli.ini'),
    os.path.join('models', 'particle.txd'),
    os.path.join('TEXT', 'american.gxt'),
)

REFERENCE_INDEX_REL = os.path.join('gta3_models', 'gta3.dir.ref')

COMPANION_FILES += (os.path.join('data', 'vehicle_handling.ini'), os.path.join('data', 'boats.ini'))
OPTIONAL_COMPANION_FILES = (os.path.join('data', 'ground_vehicles.ini'),)


def discover_tracked_img_models(gamefiles_dir, extra=()):
    folder = os.path.join(gamefiles_dir, 'gta3_models')
    names = {name.lower(): name for name in FIXEDWING_MODELS}
    if os.path.isdir(folder):
        for name in sorted(os.listdir(folder), key=str.lower):
            if name.lower().endswith(('.dff', '.txd')) and os.path.isfile(os.path.join(folder, name)):
                names[name.lower()] = name
    for name in extra:
        if (os.path.basename(name) != name or not name.lower().endswith(('.dff', '.txd'))
                or len(name.encode('ascii')) > 23):
            raise ValueError(f'Expected a single IMG entry name: {name!r}')
        names.setdefault(name.lower(), name)
    return tuple(names.values())


def read_dir(dir_path):
    """Parse all 32-byte GTA III / Vice City IMG directory records."""
    with open(dir_path, 'rb') as f:
        buf = f.read()
    if len(buf) % DIR_RECORD_SIZE != 0:
        raise ValueError(f'Corrupt DIR size ({len(buf)} bytes, not a multiple of 32): {dir_path}')

    entries = []
    for idx in range(len(buf) // DIR_RECORD_SIZE):
        off_sec, sz_sec, name_raw = struct.unpack_from('<II24s', buf, idx * DIR_RECORD_SIZE)
        name = name_raw.split(b'\x00', 1)[0].decode('ascii')
        entries.append({'index': idx, 'off_sec': off_sec, 'sz_sec': sz_sec, 'name': name})
    return entries


def write_dir(dir_path, entries):
    """Serialize 32-byte IMG directory records atomically."""
    out = bytearray()
    for e in entries:
        name_bytes = e['name'].encode('ascii')
        if len(name_bytes) > 23:
            raise ValueError(f"IMG entry name exceeds 23 bytes: {e['name']!r}")
        out.extend(struct.pack('<II24s', e['off_sec'], e['sz_sec'], name_bytes.ljust(24, b'\x00')))
    tmp_path = dir_path + '.tmp'
    with open(tmp_path, 'wb') as f:
        f.write(out)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp_path, dir_path)


def validate_rw_payload(name, data):
    """Verify a RenderWare DFF (Clump) or TXD (TexDictionary) buffer has an exact top-level chunk length."""
    if len(data) < 12:
        raise ValueError(f'{name}: file too small ({len(data)} bytes)')
    ctype, csize, cver = struct.unpack_from('<III', data, 0)
    expected_len = 12 + csize
    if expected_len != len(data):
        raise ValueError(f'{name}: RW chunk length mismatch (header={expected_len}, actual={len(data)})')

    lower = name.lower()
    if lower.endswith('.dff') and ctype != RW_CLUMP:
        raise ValueError(f'{name}: expected RW Clump (0x0010), got 0x{ctype:04x}')
    if lower.endswith('.txd') and ctype != RW_TEXDICT:
        raise ValueError(f'{name}: expected RW TexDictionary (0x0016), got 0x{ctype:04x}')
    return ctype, csize, cver


def extract_rw_entry(img_file, entry):
    """Read and validate the RenderWare payload for a single IMG directory record."""
    slot_bytes = entry['sz_sec'] * SECTOR_SIZE
    img_file.seek(entry['off_sec'] * SECTOR_SIZE)
    hdr = img_file.read(12)
    if len(hdr) < 12:
        raise ValueError(f"{entry['name']}: truncated RW header at sector {entry['off_sec']}")
    ctype, csize, _ = struct.unpack('<III', hdr)
    rw_len = 12 + csize
    if rw_len > slot_bytes:
        raise ValueError(f"{entry['name']}: RW payload ({rw_len}) exceeds slot ({slot_bytes})")
    rest = img_file.read(csize)
    if len(rest) != csize:
        raise ValueError(f"{entry['name']}: truncated RW payload ({12 + len(rest)} != {rw_len})")
    payload = hdr + rest
    validate_rw_payload(entry['name'], payload)
    return payload


def sha256_bytes(data):
    return hashlib.sha256(data).hexdigest()


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        while True:
            chunk = f.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def copy_if_changed(src, dst, dry_run=False):
    """Copy src to dst only when content differs; returns 'unchanged', 'copied', or 'would-copy'."""
    if not os.path.isfile(src):
        raise FileNotFoundError(f'Missing source file: {src}')
    if os.path.isfile(dst) and sha256_file(src) == sha256_file(dst):
        return 'unchanged'
    if dry_run:
        return 'would-copy'
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)
    return 'copied'


def install_img_entries(img_path, dir_path, files_by_name, dry_run=False):
    """
    Inject or update DFF/TXD payloads into gta3.img and gta3.dir.

    Existing entries that still fit inside their current 2048-byte sector slot are
    overwritten in place to avoid archive fragmentation; larger or new entries are
    appended at a 2048-byte aligned offset and registered in gta3.dir.
    """
    entries = read_dir(dir_path)
    dir_dirty = False
    target_keys = {name.lower() for name in files_by_name}
    seen_targets = set()
    deduped_rev = []
    for e in reversed(entries):
        k = e['name'].lower()
        if k in target_keys:
            if k in seen_targets:
                dir_dirty = True
                continue
            seen_targets.add(k)
        deduped_rev.append(e)
    if dir_dirty:
        entries = list(reversed(deduped_rev))
        for idx, e in enumerate(entries):
            e['index'] = idx
    by_lower = {e['name'].lower(): idx for idx, e in enumerate(entries)}
    stats = {'unchanged': 0, 'in_place': 0, 'appended': 0}

    mode = 'rb' if dry_run else 'r+b'
    with open(img_path, mode) as img:
        img.seek(0, os.SEEK_END)
        img_end = img.tell()

        for filename in sorted(files_by_name.keys(), key=str.lower):
            payload = files_by_name[filename]
            validate_rw_payload(filename, payload)
            needed_sec = (len(payload) + SECTOR_SIZE - 1) // SECTOR_SIZE
            key = filename.lower()

            if key in by_lower:
                entry = entries[by_lower[key]]
                slot_end = (entry['off_sec'] + entry['sz_sec']) * SECTOR_SIZE
                if needed_sec <= entry['sz_sec'] and slot_end <= img_end:
                    # Check if already identical in IMG (comparing exact RW bytes)
                    try:
                        current = extract_rw_entry(img, entry)
                        if sha256_bytes(current) == sha256_bytes(payload):
                            stats['unchanged'] += 1
                            continue
                    except ValueError:
                        pass

                    if not dry_run:
                        slot_bytes = entry['sz_sec'] * SECTOR_SIZE
                        padded = payload + b'\x00' * (slot_bytes - len(payload))
                        img.seek(entry['off_sec'] * SECTOR_SIZE)
                        img.write(padded)
                    stats['in_place'] += 1
                else:
                    aligned_off = ((img_end + SECTOR_SIZE - 1) // SECTOR_SIZE) * SECTOR_SIZE
                    new_off_sec = aligned_off // SECTOR_SIZE
                    if not dry_run:
                        if aligned_off > img_end:
                            img.seek(img_end)
                            img.write(b'\x00' * (aligned_off - img_end))
                        padded = payload + b'\x00' * (needed_sec * SECTOR_SIZE - len(payload))
                        img.seek(aligned_off)
                        img.write(padded)
                    img_end = aligned_off + needed_sec * SECTOR_SIZE
                    entry['off_sec'] = new_off_sec
                    entry['sz_sec'] = needed_sec
                    dir_dirty = True
                    stats['appended'] += 1
            else:
                aligned_off = ((img_end + SECTOR_SIZE - 1) // SECTOR_SIZE) * SECTOR_SIZE
                new_off_sec = aligned_off // SECTOR_SIZE
                if not dry_run:
                    if aligned_off > img_end:
                        img.seek(img_end)
                        img.write(b'\x00' * (aligned_off - img_end))
                    padded = payload + b'\x00' * (needed_sec * SECTOR_SIZE - len(payload))
                    img.seek(aligned_off)
                    img.write(padded)
                img_end = aligned_off + needed_sec * SECTOR_SIZE
                entries.append({
                    'index': len(entries),
                    'off_sec': new_off_sec,
                    'sz_sec': needed_sec,
                    'name': filename,
                })
                by_lower[key] = len(entries) - 1
                dir_dirty = True
                stats['appended'] += 1

        if not dry_run:
            img.flush()

    if dir_dirty and not dry_run:
        write_dir(dir_path, entries)

    if not dry_run:
        verify_img_entries(img_path, dir_path, files_by_name)
    return stats


def verify_img_entries(img_path, dir_path, files_by_name):
    """Read back and SHA-256 verify all expected entries inside gta3.img + gta3.dir."""
    entries = read_dir(dir_path)
    by_lower = {e['name'].lower(): e for e in entries}
    with open(img_path, 'rb') as img:
        for filename, expected_payload in sorted(files_by_name.items(), key=lambda kv: kv[0].lower()):
            key = filename.lower()
            if key not in by_lower:
                raise AssertionError(f'{filename} missing from {dir_path} after install')
            actual = extract_rw_entry(img, by_lower[key])
            if sha256_bytes(actual) != sha256_bytes(expected_payload):
                raise AssertionError(f'{filename} SHA-256 readback mismatch in {img_path}')


def audit_archive(folder):
    """Validate a VC IMG/DIR pair and measure gaps, including trailing sectors."""
    img = folder / 'gta3.img'
    entries = read_dir(folder / 'gta3.dir')
    sectors, remainder = divmod(img.stat().st_size, SECTOR_SIZE)
    if not entries or remainder:
        raise ValueError(f'{folder}: empty DIR or unaligned IMG')
    names = set()
    end = gaps = breaks = used = 0
    for e in sorted(entries, key=lambda item: item['off_sec']):
        name = e['name'].lower()
        start, size = e['off_sec'], e['sz_sec']
        if not name or len(name) > 23 or name in names:
            raise ValueError(f'Invalid or duplicate entry: {name!r}')
        names.add(name)
        if start < end or not size or start + size > min(sectors, 1 << 24) or size >= 1 << 20:
            raise ValueError(f'{name}: overlapping, invalid or out-of-range sector span')
        gaps += start > end
        end = start + size
        used += size
    gaps += end < sectors
    breaks = sum(a['off_sec'] + a['sz_sec'] != b['off_sec'] for a, b in zip(entries, entries[1:]))
    print(f'{folder}: entries={len(entries)}, gaps={gaps}, nonadjacent={breaks}, '
          f'unreferenced={(sectors-used)*SECTOR_SIZE} bytes, packed={used*SECTOR_SIZE} bytes')
    return entries, gaps, breaks


def copy_slot(source, entry, output=None):
    """Hash the entire allocated slot, even padding and non-RenderWare data."""
    source.seek(entry['off_sec'] * SECTOR_SIZE)
    remaining = entry['sz_sec'] * SECTOR_SIZE
    digest = hashlib.sha256()
    while remaining:
        chunk = source.read(min(remaining, 1024 * 1024))
        if not chunk:
            raise ValueError(f"Unexpected EOF: {entry['name']}")
        if output is not None:
            output.write(chunk)
        digest.update(chunk)
        remaining -= len(chunk)
    return digest.digest()


def verify_repack(source, output):
    original, _, _ = audit_archive(source)
    packed, gaps, breaks = audit_archive(output)
    if gaps or breaks or len(original) != len(packed):
        raise ValueError('Output is not contiguous or entry count changed')
    with (source / 'gta3.img').open('rb') as src, (output / 'gta3.img').open('rb') as dst:
        for a, b in zip(original, packed):
            if a['name'] != b['name'] or a['sz_sec'] != b['sz_sec']:
                raise ValueError(f"DIR mismatch at index {a['index']}")
            if copy_slot(src, a) != copy_slot(dst, b):
                raise ValueError(f"SHA-256 mismatch: {a['name']}")
    print(f'Verified {len(packed)} complete slots (SHA-256)')


def repack_archive(source, output):
    entries, _, _ = audit_archive(source)
    # Preserve the original record order and all bytes except the sector offsets.
    index = bytearray((source / 'gta3.dir').read_bytes())
    output.mkdir()  # refuse existing directories, especially the live models folder
    with (source / 'gta3.img').open('rb') as src, (output / 'gta3.img').open('xb') as dst:
        for e in entries:
            struct.pack_into('<I', index, e['index'] * DIR_RECORD_SIZE, dst.tell() // SECTOR_SIZE)
            copy_slot(src, e, dst)
        dst.flush()
        os.fsync(dst.fileno())
    with (output / 'gta3.dir').open('xb') as dst:
        dst.write(index)
        dst.flush()
        os.fsync(dst.fileno())
    verify_repack(source, output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Inspect or compact a Vice City IMG/DIR pair offline.')
    parser.add_argument('action', choices=('audit', 'repack', 'verify'))
    parser.add_argument('--source', type=Path, default=Path(DEFAULT_RELEASE_DIR) / 'models')
    parser.add_argument('--output', type=Path, help='new directory for repack; compacted directory for verify')
    parser.add_argument('--dry-run', action='store_true', help='estimate repack size without writing')
    args = parser.parse_args()
    if args.dry_run and args.action != 'repack':
        parser.error('--dry-run only applies to repack')
    if args.action == 'audit' or args.dry_run:
        audit_archive(args.source)
    elif not args.output:
        parser.error('--output is required')
    elif args.action == 'verify':
        verify_repack(args.source, args.output)
    else:
        repack_archive(args.source, args.output)
