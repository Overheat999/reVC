"""Install git-tracked fixed-wing DFF/TXD models and companion assets from gamefiles/ into Release/."""

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from img_archive import (
    DEFAULT_GAMEFILES_DIR,
    DEFAULT_RELEASE_DIR,
    REFERENCE_INDEX_REL,
    copy_if_changed,
    install_img_entries,
    validate_rw_payload,
    verify_img_entries,
)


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
    """Collect runtime files under gamefiles/ excluding gta3_models/, docs (*.md), and vanilla data/paths/ backups."""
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
            # Sync only custom corridor routes (route_*.dat) under data/paths/; never overwrite vanilla flight*.dat / spath0.dat
            if rel_dir_norm == paths_rel and not (lower_name.startswith('route_') and lower_name.endswith('.dat')):
                continue
            rel = fname if rel_dir == '.' else os.path.join(rel_dir, fname)
            if os.path.normpath(rel).lower() == ref_norm:
                continue
            copies.append(rel)
    return copies


def main():
    parser = argparse.ArgumentParser(
        description='Install fixed-wing DFF/TXD models into gta3.img and sync gamefiles/ runtime assets into Release/.'
    )
    parser.add_argument('--release-dir', default=DEFAULT_RELEASE_DIR, help='Path to target Release runtime directory')
    parser.add_argument('--gamefiles-dir', default=DEFAULT_GAMEFILES_DIR, help='Path to git-tracked gamefiles directory')
    parser.add_argument('--models-only', action='store_true', help='Only inject gta3_models into gta3.img (skip file copies)')
    parser.add_argument('--verify-only', action='store_true', help='Verify gta3.img matches gamefiles/gta3_models without writing')
    parser.add_argument('--dry-run', action='store_true', help='Preview install changes without modifying Release/')
    args = parser.parse_args()

    img_path = os.path.join(args.release_dir, 'models', 'gta3.img')
    dir_path = os.path.join(args.release_dir, 'models', 'gta3.dir')
    addons_dir = os.path.join(args.gamefiles_dir, 'gta3_models')

    addons = collect_gta3_addons(addons_dir)
    if args.verify_only:
        verify_img_entries(img_path, dir_path, addons)
        print(f'Verified {len(addons)} fixed-wing DFF/TXD entries in {img_path} match {addons_dir} (1:1 SHA-256).')
        return

    stats = install_img_entries(img_path, dir_path, addons, dry_run=args.dry_run)
    print(
        f'IMG sync ({img_path}): total={len(addons)}, '
        f'unchanged={stats["unchanged"]}, in_place={stats["in_place"]}, appended={stats["appended"]}'
    )

    if not args.models_only:
        copied = 0
        unchanged = 0
        for rel in collect_gamefiles_runtime_copies(args.gamefiles_dir):
            src = os.path.join(args.gamefiles_dir, rel)
            dst = os.path.join(args.release_dir, rel)
            status = copy_if_changed(src, dst, dry_run=args.dry_run)
            if status == 'unchanged':
                unchanged += 1
            else:
                copied += 1
                print(f'  [{status.upper():10s}] {rel}')
        print(f'Runtime files sync: updated/would-copy={copied}, unchanged={unchanged}')


if __name__ == '__main__':
    main()
