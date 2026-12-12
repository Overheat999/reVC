"""Validate and publish the in-game pose snapshot. Python 3.9+, no dependencies."""
import argparse
import math
import os
from pathlib import Path
import shutil
import tempfile
from datetime import datetime

ROOT = Path(__file__).resolve().parents[1]
OFFICIAL = ROOT / "gamefiles/data/weapon_pose.dat"
RELEASE = ROOT / "bin/win-amd64-librw_d3d9-oal/Release"
LIMITS = [(-.12, .65), (-.20, .20), (-.23, .30)] + [(-30, 30)] * 3
for bound in (.06, .12):
    LIMITS += [(-bound, bound)] * 3 + [(-30, 30)] * 3


def read(path):
    rows = {}
    for line in path.read_text(encoding="ascii").splitlines():
        key, _, raw = line.partition(":")
        values = tuple(map(float, raw.split()))
        limits = [(0, 1), (5, 50), (0, .08), (0, .12)] if key == "Settings" else LIMITS
        if key == "Settings" and values and values[0] not in (0, 1):
            raise ValueError("Bad NPC switch")
        if not key or key in rows or len(values) != len(limits) or any(
            not math.isfinite(v) or not lo <= v <= hi
            for v, (lo, hi) in zip(values, limits)
        ):
            raise ValueError(f"{path}: invalid or duplicate pose {key!r}")
        rows[key] = values
    return rows


def replace(path, data):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
        tmp = Path(stream.name)
        stream.write(data)
    try:
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)


def deploy(game, sync=False, check=False):
    target = game / "data/weapon_pose.dat"
    user = game / "weapon_pose_user.dat"
    official = read(OFFICIAL)
    if len(official) != 58 or "Settings" not in official or not target.parent.is_dir():
        raise ValueError("Incomplete release or pose table")
    merged = official.copy()
    if not sync:
        saved = read(user)
        baseline = read(target)
        # Old snapshots have only the original 38 poses and Settings.
        legacy = [k for k in official if k not in {
            "Colt45 Carry", "Python Carry", "MP5 Carry", "Tec9 Carry", "Silenced Ingram Carry"
        }][:38] + ["Settings"]
        for rows in (saved, baseline):
            if list(rows) == legacy:
                for key in official.keys() - rows.keys():
                    rows[key] = official[key]
            elif list(rows) != list(official):
                raise ValueError("Wrong pose schema")
        for key, value in saved.items():
            if value != baseline[key]:
                if official[key] not in (baseline[key], value):
                    raise ValueError(f"Conflicting edits: {key}")
                merged[key] = value
    data = "".join(k + ": " + " ".join(f"{x:.6f}" for x in v) + "\n"
                   for k, v in merged.items()).encode("ascii")
    print("Changed:", [k for k in merged if official[k] != merged[k]])
    if check:
        return
    backup = game / "pose_backups" / datetime.now().strftime("%Y%m%d_%H%M%S_%f")
    backup.mkdir(parents=True)
    paths = [target] if sync else [OFFICIAL, target, user]
    previous = {p: p.read_bytes() if p.exists() else None for p in paths}
    for i, p in enumerate(paths):
        if previous[p] is not None:
            shutil.copy2(p, backup / f"{i}_{p.name}")
    try:
        for p in paths:
            if p == user:
                p.unlink()
            else:
                replace(p, data)
                if read(p) != merged:
                    raise ValueError(f"Verification failed: {p}")
    except Exception:
        for p, old in previous.items():
            if old is None:
                p.unlink(missing_ok=True)
            else:
                replace(p, old)
        raise
    print("Backup:", backup)


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("--game", type=Path, default=RELEASE)
    args.add_argument("--sync", action="store_true", help="Install official data only")
    args.add_argument("--check", action="store_true")
    options = args.parse_args()
    deploy(options.game, options.sync, options.check)
