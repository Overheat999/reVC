"""Extract fixed-wing aircraft models and companion configs from Release/ into gamefiles/."""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from install_fixedwing_assets import preflight_vehicle_models
from img_archive import (
    COMPANION_FILES,
    DEFAULT_GAMEFILES_DIR,
    DEFAULT_RELEASE_DIR,
    OPTIONAL_COMPANION_FILES,
    REFERENCE_INDEX_REL,
    discover_tracked_img_models,
    copy_if_changed,
    extract_rw_entry,
    read_dir,
    sha256_bytes,
    sha256_file,
)


def main():
    parser = argparse.ArgumentParser(
        description='Export fixed-wing DFF/TXD models from gta3.img and companion data/coll files to gamefiles/.'
    )
    parser.add_argument('--release-dir', default=DEFAULT_RELEASE_DIR, help='Path to Release runtime directory')
    parser.add_argument('--gamefiles-dir', default=DEFAULT_GAMEFILES_DIR, help='Path to git-tracked gamefiles directory')
    parser.add_argument('--dry-run', action='store_true', help='Inspect actions without modifying gamefiles/')
    parser.add_argument('--extra-model', action='append', default=[], help='Additional IMG entry, repeatable')
    args = parser.parse_args()
    _, registered = preflight_vehicle_models(args.release_dir, args.gamefiles_dir, (), ())
    models = discover_tracked_img_models(args.gamefiles_dir, (*registered, *args.extra_model))

    img_path = os.path.join(args.release_dir, 'models', 'gta3.img')
    dir_path = os.path.join(args.release_dir, 'models', 'gta3.dir')
    models_out_dir = os.path.join(args.gamefiles_dir, 'gta3_models')

    entries = read_dir(dir_path)
    by_lower = {e['name'].lower(): e for e in entries}

    if not args.dry_run:
        os.makedirs(models_out_dir, exist_ok=True)

    exported = 0
    unchanged = 0
    total_bytes = 0

    with open(img_path, 'rb') as img:
        for name in models:
            key = name.lower()
            if key not in by_lower:
                raise FileNotFoundError(f'Missing entry in {dir_path}: {name}')
            entry = by_lower[key]
            payload = extract_rw_entry(img, entry)
            total_bytes += len(payload)

            dst = os.path.join(models_out_dir, entry['name'])
            if os.path.isfile(dst) and sha256_file(dst) == sha256_bytes(payload):
                unchanged += 1
                print(f'  [OK]       {entry["name"]:14s} ({len(payload):9d} B) unchanged')
            else:
                if not args.dry_run:
                    with open(dst, 'wb') as f:
                        f.write(payload)
                exported += 1
                tag = '[DRY-EXP]' if args.dry_run else '[EXPORTED]'
                print(f'  {tag:10s} {entry["name"]:14s} ({len(payload):9d} B) -> {dst}')

    print(
        f'Tracked models summary: {len(models)} files '
        f'({total_bytes / (1024 * 1024):.2f} MB), exported={exported}, unchanged={unchanged}'
    )

    # Export companion configs/collisions + reference gta3.dir index
    optional = tuple(rel for rel in OPTIONAL_COMPANION_FILES
                     if os.path.isfile(os.path.join(args.release_dir, rel)))
    for rel in (*COMPANION_FILES, *optional):
        src = os.path.join(args.release_dir, rel)
        dst = os.path.join(args.gamefiles_dir, rel)
        status = copy_if_changed(src, dst, dry_run=args.dry_run)
        print(f'  [{status.upper():10s}] {rel}')

    ref_src = os.path.join(args.release_dir, 'models', 'gta3.dir')
    ref_dst = os.path.join(args.gamefiles_dir, REFERENCE_INDEX_REL)
    ref_status = copy_if_changed(ref_src, ref_dst, dry_run=args.dry_run)
    print(f'  [{ref_status.upper():10s}] {REFERENCE_INDEX_REL}')


if __name__ == '__main__':
    main()
