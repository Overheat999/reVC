"""Install git-tracked fixed-wing DFF/TXD models and companion assets from gamefiles/ into Release/."""

import argparse
import os
import re
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from img_archive import (
    DEFAULT_GAMEFILES_DIR,
    DEFAULT_RELEASE_DIR,
    REFERENCE_INDEX_REL,
    copy_if_changed,
    install_img_entries,
    read_dir,
    sha256_file,
    validate_rw_payload,
    verify_img_entries,
)
from vehicle_tables import STOCK_IDS, V53_AIR, prepare_v53, validate_vehicles


def collect_gta3_addons(addons_dir):
    """Load and validate all .dff/.txd payloads under gamefiles/gta3_models/."""
    if not os.path.isdir(addons_dir):
        raise FileNotFoundError(f'Missing addons directory: {addons_dir}')
    files = {}
    for name in sorted(os.listdir(addons_dir), key=str.lower):
        path = os.path.join(addons_dir, name)
        if not os.path.isfile(path):
            continue
        if not name.lower().endswith(('.dff', '.txd')):
            continue
        with open(path, 'rb') as f:
            data = f.read()
        validate_rw_payload(name, data)
        files[name] = data
    return files


def collect_gamefiles_runtime_copies(gamefiles_dir):
    """Collect runtime files under gamefiles/ excluding gta3_models/, docs (*.md), data/main.scm, and vanilla data/paths/ backups."""
    copies = []
    ref_norm = os.path.normpath(REFERENCE_INDEX_REL).lower()
    paths_rel = os.path.join('data', 'paths')
    for root, dirs, files in os.walk(gamefiles_dir):
        rel_dir = os.path.relpath(root, gamefiles_dir)
        rel_dir_norm = os.path.normpath(rel_dir).lower() if rel_dir != '.' else ''
        # Skip raw IMG payloads (handled separately into gta3.img)
        top_part = rel_dir_norm.split(os.sep)[0] if rel_dir_norm else ''
        if top_part == 'gta3_models':
            dirs[:] = []
            continue
        for fname in sorted(files, key=str.lower):
            lower_name = fname.lower()
            if lower_name.endswith('.md'):
                continue
            if rel_dir_norm == 'data':
                if lower_name == 'main.scm':
                    continue
                stem, ext = os.path.splitext(lower_name)
                if stem == 'ground_handling' or (ext != '.ini' and stem in (
                        'handling', 'vehicle_handling', 'boats', 'aircraft', 'heli', 'ground_vehicles')):
                    print(f'Skipping obsolete vehicle config: {os.path.join(rel_dir, fname)}')
                    continue
            # Sync only custom corridor routes (route_*.dat) under data/paths/; never overwrite vanilla flight*.dat / spath0.dat
            if rel_dir_norm == paths_rel and not (lower_name.startswith('route_') and lower_name.endswith('.dat')):
                continue
            rel = fname if rel_dir == '.' else os.path.join(rel_dir, fname)
            if os.path.normpath(rel).lower() == ref_norm:
                continue
            copies.append(rel)
    return copies


NIMITZ_REQUIRED_RUNTIME_FILES = (
    os.path.join('data', 'maps', 'nimitz', 'nimitz.ide'),
    os.path.join('data', 'maps', 'nimitz', 'nimitz.ipl'),
    os.path.join('models', 'coll', 'nimitz.col'),
)

NIMITZ_MARKER_IDE = 'IDE DATA\\MAPS\\NIMITZ\\NIMITZ.IDE'
NIMITZ_MARKER_COL = 'COLFILE 0 MODELS\\COLL\\NIMITZ.COL'
NIMITZ_MARKER_IPL = 'IPL DATA\\MAPS\\NIMITZ\\NIMITZ.IPL'

_NIMITZ_TARGET_PATHS = {
    'IDE': 'DATA\\MAPS\\NIMITZ\\NIMITZ.IDE',
    'COLFILE': 'MODELS\\COLL\\NIMITZ.COL',
    'IPL': 'DATA\\MAPS\\NIMITZ\\NIMITZ.IPL',
}


def _loadline_preprocess(line):
    """Mirror CFileLoader::LoadLine: map control chars & commas to spaces, strip leading spaces only."""
    mapped = ''.join(' ' if (ord(ch) < 32 or ch == ',') else ch for ch in line)
    return mapped.lstrip(' ')


def _parse_engine_dat_line(line):
    """Parse one gta_vc.dat line using CFileLoader::LoadLevel exact case-sensitive & fixed-offset rules.

    Returns (directive, normalized_path_or_none) where directive is one of:
    'COMMENT', 'EXIT', 'IDE', 'COLFILE', 'IPL', 'OTHER'.
    """
    s = _loadline_preprocess(line)
    if not s or s[0] == '#':
        return ('COMMENT', None)
    if s.startswith('EXIT'):
        return ('EXIT', None)
    if s.startswith('IDE') and len(s) > 4 and s[3] == ' ':
        # LoadObjectTypes(line + 4): trailing spaces or inline '# comment' break filename lookup
        raw_path = s[4:]
        if raw_path and raw_path == raw_path.strip() and '#' not in raw_path:
            return ('IDE', raw_path.replace('/', '\\').upper())
        return ('IDE', None)
    if s.startswith('COLFILE') and len(s) > 10 and s[7] == ' ' and s[9] == ' ':
        # LoadCollisionFile(line + 10, 0)
        raw_path = s[10:]
        if raw_path and raw_path == raw_path.strip() and '#' not in raw_path:
            return ('COLFILE', raw_path.replace('/', '\\').upper())
        return ('COLFILE', None)
    if s.startswith('IPL') and len(s) > 4 and s[3] == ' ':
        raw_path = s[4:]
        if raw_path and raw_path == raw_path.strip() and '#' not in raw_path:
            return ('IPL', raw_path.replace('/', '\\').upper())
        return ('IPL', None)
    return ('OTHER', None)


def _is_any_nimitz_dat_line(line):
    """Detect any non-comment line referencing Nimitz IDE/COL/IPL (including malformed or lowercase directives)."""
    s = _loadline_preprocess(line)
    if not s or s[0] == '#':
        return False
    norm = s.replace('/', '\\').upper()
    return any(p in norm for p in _NIMITZ_TARGET_PATHS.values())


def _evaluate_nimitz_dat_lines(lines):
    """Validate gta_vc.dat lines strictly against engine load order invariants.

    Returns (is_valid, first_exit_idx).
    """
    counts = {'IDE': 0, 'COLFILE': 0, 'IPL': 0}
    pos = {}
    first_ipl = -1
    exit_idx = None
    has_malformed_nimitz = False

    for idx, line in enumerate(lines):
        directive, path = _parse_engine_dat_line(line)
        if directive == 'EXIT':
            exit_idx = idx
            break
        if directive == 'IPL' and first_ipl < 0:
            first_ipl = idx
        if directive in _NIMITZ_TARGET_PATHS and path == _NIMITZ_TARGET_PATHS[directive]:
            counts[directive] += 1
            if directive not in pos:
                pos[directive] = idx
        elif _is_any_nimitz_dat_line(line):
            has_malformed_nimitz = True

    is_valid = (
        not has_malformed_nimitz
        and all(counts[k] == 1 for k in ('IDE', 'COLFILE', 'IPL'))
        and pos['IDE'] < pos['COLFILE'] < pos['IPL']
        and first_ipl >= 0
        and pos['COLFILE'] < first_ipl
        and (exit_idx is None or pos['IPL'] < exit_idx)
    )
    return is_valid, exit_idx


def check_nimitz_source_bundle(gamefiles_dir):
    """Ensure USS Nimitz map trio under gamefiles/ is either completely present or completely absent."""
    present = []
    missing = []
    for rel in NIMITZ_REQUIRED_RUNTIME_FILES:
        if os.path.isfile(os.path.join(gamefiles_dir, rel)):
            present.append(rel)
        else:
            missing.append(rel)
    if not present:
        return False
    if missing:
        raise FileNotFoundError(
            'Incomplete USS Nimitz source assets under '
            f'{gamefiles_dir}; missing: {", ".join(missing)}'
        )
    return True


def plan_nimitz_dat_update(release_dir, gamefiles_dir):
    """Validate gta_vc.dat and compute the verified target lines in memory without touching disk.

    Returns (status, dat_path, final_lines) where status is 'skipped', 'unchanged', or 'updated'.
    """
    if not check_nimitz_source_bundle(gamefiles_dir):
        return ('skipped', None, None)

    dat_path = os.path.join(release_dir, 'data', 'gta_vc.dat')
    if not os.path.isfile(dat_path):
        raise FileNotFoundError(f'Missing target gta_vc.dat: {dat_path}')

    with open(dat_path, 'r', encoding='latin1') as f:
        lines = f.read().splitlines()

    is_valid, exit_idx = _evaluate_nimitz_dat_lines(lines)
    if is_valid:
        return ('unchanged', dat_path, lines)

    head = lines if exit_idx is None else lines[:exit_idx]
    tail = [] if exit_idx is None else lines[exit_idx:]
    filtered = [l for l in head if not _is_any_nimitz_dat_line(l)]

    first_ipl_f = last_ipl = -1
    last_ide = last_col = -1
    for i, line in enumerate(filtered):
        directive, _ = _parse_engine_dat_line(line)
        if directive == 'IPL':
            if first_ipl_f < 0:
                first_ipl_f = i
            last_ipl = i
        elif first_ipl_f < 0:
            if directive == 'IDE':
                last_ide = i
            elif directive == 'COLFILE':
                last_col = i

    if first_ipl_f < 0 or last_ide < 0:
        raise RuntimeError(f'Unexpected gta_vc.dat layout in {dat_path} (missing active IDE or IPL section)')

    ide_pos = last_ide + 1
    col_pos = max(last_col + 1, ide_pos) if last_col >= 0 else ide_pos
    ipl_pos = max(last_ipl + 1, col_pos)
    for ins_idx, _, marker in sorted(
        [
            (ide_pos, 0, NIMITZ_MARKER_IDE),
            (col_pos, 1, NIMITZ_MARKER_COL),
            (ipl_pos, 2, NIMITZ_MARKER_IPL),
        ],
        key=lambda item: (item[0], item[1]),
        reverse=True,
    ):
        filtered.insert(ins_idx, marker)

    final_lines = filtered + tail
    ok_after, _ = _evaluate_nimitz_dat_lines(final_lines)
    if not ok_after:
        raise RuntimeError(f'Planned gta_vc.dat rewrite failed self-verification for {dat_path}')
    return ('updated', dat_path, final_lines)


def commit_nimitz_dat_plan(status, dat_path, final_lines, dry_run=False):
    """Write a pre-validated gta_vc.dat plan to disk atomically (backing up once to .nimitz_bak)."""
    if status != 'updated':
        return status
    if dry_run:
        return 'would-update'

    bak_path = dat_path + '.nimitz_bak'
    if not os.path.exists(bak_path):
        shutil.copy2(dat_path, bak_path)

    tmp_path = dat_path + '.tmp'
    with open(tmp_path, 'w', encoding='latin1', newline='\r\n') as f:
        f.write('\n'.join(final_lines) + '\n')
    os.replace(tmp_path, dat_path)
    return 'updated'


def sync_nimitz_dat_entries(release_dir, gamefiles_dir, dry_run=False, verify_only=False):
    """Idempotently register USS Nimitz IDE/COLFILE/IPL in Release/data/gta_vc.dat when present in gamefiles/."""
    status, dat_path, final_lines = plan_nimitz_dat_update(release_dir, gamefiles_dir)
    if status in ('skipped', 'unchanged'):
        return status
    if verify_only:
        raise AssertionError(f'{dat_path} is missing, duplicated, malformed, or has misordered USS Nimitz registrations')
    return commit_nimitz_dat_plan(status, dat_path, final_lines, dry_run=dry_run)


def verify_runtime_copies(release_dir, gamefiles_dir, runtime_rels):
    """Verify every synced runtime asset (including Nimitz IDE/IPL/COL) exists in Release/ with matching SHA-256."""
    problems = []
    for rel in runtime_rels:
        src = os.path.join(gamefiles_dir, rel)
        dst = os.path.join(release_dir, rel)
        if not os.path.isfile(dst):
            problems.append(f'missing: {rel}')
        elif sha256_file(src) != sha256_file(dst):
            problems.append(f'mismatch: {rel}')
    if problems:
        raise AssertionError(
            f'Runtime asset verification failed under {release_dir} ({len(problems)} issue(s)): '
            + '; '.join(problems)
        )
    return len(runtime_rels)


def preflight_vehicle_models(release_dir, gamefiles_dir, runtime_rels, addons, dat_plan=None):
    staged = {os.path.normcase(os.path.normpath(rel)): os.path.join(gamefiles_dir, rel)
              for rel in runtime_rels}

    def effective(rel):
        return staged.get(os.path.normcase(os.path.normpath(rel)), os.path.join(release_dir, rel))

    files = {}
    for dat in ('default.dat', 'gta_vc.dat'):
        dat_rel = os.path.join('data', dat)
        path = effective(dat_rel)
        if dat == 'gta_vc.dat' and dat_plan and dat_plan[2] is not None:
            if os.path.normcase(dat_rel) in staged:
                raise ValueError('Do not stage gta_vc.dat and patch its map entries in the same install')
            lines = dat_plan[2]
        else:
            with open(path, encoding='latin-1') as src:
                lines = src.read().splitlines()
        for line in lines:
            op, rel = _parse_engine_dat_line(line)
            if op == 'EXIT':
                break
            if op != 'IDE':
                continue
            if not rel:
                raise ValueError(f'Invalid IDE directive in {path}: {line!r}')
            key = os.path.normcase(os.path.normpath(rel))
            if key in files:
                raise ValueError(f'Duplicate IDE load: {rel}')
            files[key] = effective(rel)
    if os.path.normcase(os.path.join('data', 'default.ide')) not in files:
        raise ValueError('Missing active DATA\\DEFAULT.IDE')

    cars = scan_vehicle_ide(files.values())
    validate_vehicles(cars, lambda name: effective(os.path.join('data', name)))
    assets = {e['name'].lower() for e in read_dir(os.path.join(release_dir, 'models', 'gta3.dir'))}
    assets.update(name.lower() for name in addons)
    tracked = set()
    for mid, name, parts, where in cars:
        if mid in STOCK_IDS and mid not in V53_AIR:
            continue
        for entry in (name + '.dff', parts[2].lower() + '.txd'):
            if entry not in assets:
                raise FileNotFoundError(f'Missing {entry} for {where}')
            if mid not in STOCK_IDS:
                tracked.add(entry)
    return len(cars), tuple(sorted(tracked))


def scan_vehicle_ide(paths):
    ids, names, keys, classes = {}, {}, {}, {}
    cars = []
    for path in paths:
        section = None
        with open(path, encoding='latin-1') as src:
            for number, raw in enumerate(src, 1):
                parts = []
                for part in _loadline_preprocess(raw).split():
                    if part.startswith('#'):
                        break
                    parts.append(part)
                if not parts or parts[0].startswith('#'):
                    continue
                if section is None:
                    section = parts[0]
                    continue
                if parts[0] == 'end':
                    section = None
                    continue
                if section not in ('objs', 'tobj', 'hier', 'weap', 'peds', 'cars'):
                    continue
                where = f'{path}:{number}'
                if len(parts) < 2:
                    raise ValueError(f'Incomplete {section} entry: {where}')
                mid, name = int(parts[0]), parts[1].lower()
                ids.setdefault(mid, []).append(where)
                names.setdefault(name, []).append(where)
                if section != 'cars':
                    continue
                layouts = {'car': 13, 'bike': 13, 'boat': 11, 'plane': 12, 'heli': 11, 'train': 11}
                if (len(parts) < 11 or len(parts) != layouts.get(parts[3]) or
                        len(raw.rstrip('\r\n')) > 253):
                    raise ValueError(f'Invalid vehicle layout or line length: {where}')
                cars.append((mid, name, parts, where))
                key = parts[5].replace('_', ' ').upper()
                keys.setdefault(key, []).append(where)
                rating = parts[7].lower()
                if rating != 'ignore':
                    classes[rating] = classes.get(rating, 0) + 1
                    if classes[rating] > 64:
                        raise ValueError(f'Traffic class {rating} exceeds 64: {where}')
        if section == 'cars':
            raise ValueError(f'Unclosed cars section: {path}')
    if len(cars) > 320:
        raise ValueError(f'Vehicle pool exceeded: {len(cars)} > 320')
    for mid, name, parts, where in cars:
        if len(ids[mid]) != 1 or mid in (4850, 4851):
            raise ValueError(f'Occupied vehicle ID {mid}: {ids[mid]}')
        stock = mid in STOCK_IDS
        key = parts[5].upper()
        if not stock and not 4810 <= mid <= 4949:
            raise ValueError(f'Invalid vehicle ID {mid}: {where}')
        if (len(name) > (20 if stock else 19) or len(parts[2]) > 19 or len(key) > 9 or
                len(parts[4]) > 15 or len(parts[6]) > 15 or len(parts[7]) > 11 or
                not all(re.fullmatch(r'[A-Za-z0-9_-]+', s) for s in parts[1:8]) or
                (not stock and (len(names[name]) != 1 or len(key) > 7 or '_' in key or len(keys[key]) != 1))):
            raise ValueError(f'Invalid or duplicate vehicle name/key: {where}')
        if (not all(re.fullmatch(r'[+-]?[0-9]+', parts[i]) for i in (0, 8, 9)) or
                not 1 <= int(parts[8]) <= 32767 or not -128 <= int(parts[9]) <= 127 or
                not re.fullmatch(r'(?:0[xX])?[0-9a-fA-F]+', parts[10]) or int(parts[10], 16) > 0xffffffff or
                (len(parts) >= 12 and (not re.fullmatch(r'[+-]?[0-9]+', parts[11]) or
                                       not -1 <= int(parts[11]) <= 32767)) or
                (len(parts) == 13 and ('_' in parts[12] or not 0.001 <= float(parts[12]) <= 100)) or
                (not stock and parts[3] == 'car' and int(parts[11]) not in (-1, 237, 238, 239, *range(250, 257)))):
            raise ValueError(f'Invalid traffic, steering, LOD or wheel fields: {where}')
    return cars


def main():
    parser = argparse.ArgumentParser(
        description='Install fixed-wing DFF/TXD models into gta3.img and sync gamefiles/ runtime assets into Release/.'
    )
    parser.add_argument('--release-dir', default=DEFAULT_RELEASE_DIR, help='Path to target Release runtime directory')
    parser.add_argument('--gamefiles-dir', default=DEFAULT_GAMEFILES_DIR, help='Path to git-tracked gamefiles directory')
    parser.add_argument('--models-only', action='store_true', help='Only inject/verify gta3_models in gta3.img (skip runtime files & gta_vc.dat)')
    parser.add_argument('--verify-only', action='store_true', help='Verify gta3.img, runtime files (incl. Nimitz IDE/IPL/COL), and gta_vc.dat without writing')
    parser.add_argument('--dry-run', action='store_true', help='Preview install changes and run full layout preflight without modifying Release/')
    parser.add_argument('--prepare-v53-physics', action='store_true',
                        help='Create the initial aircraft physics INIs in gamefiles only; never overwrite edits')
    args = parser.parse_args()
    if args.prepare_v53_physics:
        if args.models_only or args.verify_only:
            parser.error('--prepare-v53-physics cannot be combined with --models-only or --verify-only')
        folder = os.path.join(args.gamefiles_dir, 'data')
        cars = scan_vehicle_ide([os.path.join(folder, 'default.ide')])
        print(prepare_v53(cars, folder, args.dry_run))
        return

    img_path = os.path.join(args.release_dir, 'models', 'gta3.img')
    dir_path = os.path.join(args.release_dir, 'models', 'gta3.dir')
    addons_dir = os.path.join(args.gamefiles_dir, 'gta3_models')

    addons = collect_gta3_addons(addons_dir)
    runtime_rels = [] if args.models_only else collect_gamefiles_runtime_copies(args.gamefiles_dir)

    if args.verify_only:
        verify_img_entries(img_path, dir_path, addons)
        print(f'Verified {len(addons)} DFF/TXD entries in {img_path} match {addons_dir} (1:1 SHA-256).')
        if not args.models_only:
            preflight_vehicle_models(args.release_dir, args.gamefiles_dir, (), ())
            verified_cnt = verify_runtime_copies(args.release_dir, args.gamefiles_dir, runtime_rels)
            print(f'Verified {verified_cnt} runtime file(s) under {args.release_dir} (1:1 SHA-256).')
            dat_status = sync_nimitz_dat_entries(args.release_dir, args.gamefiles_dir, verify_only=True)
            print(f'Verified gta_vc.dat Nimitz entries: {dat_status}')
        return

    # Preflight all inputs, target IMG/DIR existence, and gta_vc.dat layout BEFORE any persistent write.
    if not os.path.isfile(img_path):
        raise FileNotFoundError(f'Missing target IMG archive: {img_path}')
    if not os.path.isfile(dir_path):
        raise FileNotFoundError(f'Missing target DIR index: {dir_path}')
    dat_plan = ('skipped', None, None)
    if not args.models_only:
        dat_plan = plan_nimitz_dat_update(args.release_dir, args.gamefiles_dir)
        count, _ = preflight_vehicle_models(args.release_dir, args.gamefiles_dir, runtime_rels, addons, dat_plan)
        print(f'Preflight: {count} vehicle entries in active IDE files')

    stats = install_img_entries(img_path, dir_path, addons, dry_run=args.dry_run)
    print(
        f'IMG sync ({img_path}): total={len(addons)}, '
        f'unchanged={stats["unchanged"]}, in_place={stats["in_place"]}, appended={stats["appended"]}'
    )

    if not args.models_only:
        copied = 0
        unchanged = 0
        for rel in runtime_rels:
            src = os.path.join(args.gamefiles_dir, rel)
            dst = os.path.join(args.release_dir, rel)
            status = copy_if_changed(src, dst, dry_run=args.dry_run)
            if status == 'unchanged':
                unchanged += 1
            else:
                copied += 1
                print(f'  [{status.upper():10s}] {rel}')
        dat_status = commit_nimitz_dat_plan(*dat_plan, dry_run=args.dry_run)
        if dat_status != 'skipped':
            print(f'  [{dat_status.upper():10s}] data\\gta_vc.dat (Nimitz registration)')
        print(f'Runtime files sync: updated/would-copy={copied}, unchanged={unchanged}')


if __name__ == '__main__':
    main()
