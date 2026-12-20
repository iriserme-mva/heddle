#!/usr/bin/env python3
"""Bump EVERY version location in one shot (the ship self-heal is the backstop).

The version lives in eight places; hand-bumping them has now been missed
twice (smoke plugin stuck at 0.1.16 for fourteen releases, then at 0.1.30
for the 0.1.31 bump -- both caught by make_ship_pkg.py's PE-version
self-heal, which HARD-FAILS the ship rather than letting a mislabeled
binary through). This script removes the luck from it.

Usage:  python scripts/dev/bump_version.py <old> <new>

Per location: <old> present -> replace; <new> already present -> skip
(idempotent, so a partially-bumped tree heals); NEITHER present -> abort
with the file listed (a location moved or the version is wrong somewhere).
Run a full rebuild after bumping; then ship as usual (the self-heal
verifies the PE resources independently).
"""
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]

# (path, old-substring, new-substring)
def locs(old, new):
    return [
        ("CMakeLists.txt",
         f"project(heddle_core VERSION {old} ",
         f"project(heddle_core VERSION {new} "),
        ("host/heddle_rack/CMakeLists.txt",
         f'VERSION "{old}"', f'VERSION "{new}"'),
        ("host/heddle_instrument/CMakeLists.txt",
         f'VERSION "{old}"', f'VERSION "{new}"'),
        ("host/heddle_control/CMakeLists.txt",
         f'VERSION "{old}"', f'VERSION "{new}"'),
        ("host/test_plugin/CMakeLists.txt",
         f'VERSION "{old}"', f'VERSION "{new}"'),
        ("host/src/host_main.cpp",
         f'kBuildTag[] = "{old}"', f'kBuildTag[] = "{new}"'),
        ("host/heddle_control/control_plugin.cpp",
         f'kBuildRevision = "{old}"', f'kBuildRevision = "{new}"'),
        ("installer/heddle.msi.wxs",
         f'Version="{old}.0"', f'Version="{new}.0"'),
        ("installer/heddle.msi.wxs",
         f'Value="{old}"', f'Value="{new}"'),
    ]

def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    old, new = sys.argv[1], sys.argv[2]
    failed = []
    bumped = skipped = 0
    for rel, o, n in locs(old, new):
        p = REPO / rel
        t = p.read_text(encoding="utf-8")
        if o in t:
            p.write_text(t.replace(o, n), encoding="utf-8", newline="")
            bumped += 1
            print(f"  bumped  {rel}")
        elif n in t:
            skipped += 1
            print(f"  skipped {rel} (already {new})")
        else:
            failed.append(rel)
            print(f"  MISSING {rel}: neither {old!r} nor {new!r} found")
    if failed:
        sys.exit(f"ABORT: {len(failed)} location(s) did not carry {old}: {failed}")
    print(f"OK: {bumped} bumped, {skipped} already at {new}. "
          "Rebuild all targets, then ship (self-heal verifies PEs).")

if __name__ == "__main__":
    main()