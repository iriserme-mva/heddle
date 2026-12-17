#!/usr/bin/env python3
"""batch_render.py - point heddle-render at a whole folder.

00035 batch pipeline (Miha's huge-data workflow, voice 2026-12-16):
a match run exports the corrected chain (heddle-match --json matched.json);
this renders EVERY wav in a folder through that chain into an output folder,
serially and robustly (one bad file never stops the run; summary at the end).

Usage:
  python batch_render.py --chain chain.json --in DIR [--out DIR]
                         [--render PATH] [--ext .wav] [--recursive]
                         [--bits 16|24|32] [--dry]

Render resolution order: --render flag -> heddle-render.exe on PATH ->
MSI install (C:\\Program Files\\Heddle\\bin) -> repo build tree.
"""
import argparse
import os
import shutil
import subprocess
import sys
import time


def find_render(flag):
    if flag:
        if os.path.exists(flag):
            return flag
        sys.exit(f"batch_render: --render not found: {flag}")
    onpath = shutil.which("heddle-render") or shutil.which("heddle-render.exe")
    if onpath:
        return onpath
    cands = [
        r"C:\Program Files\Heddle\bin\heddle-render.exe",
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                     "build-msvc-perf2", "host", "RelWithDebInfo",
                     "heddle-render.exe"),
    ]
    for c in cands:
        if os.path.exists(c):
            return os.path.abspath(c)
    sys.exit("batch_render: heddle-render not found (pass --render)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--chain", required=True)
    ap.add_argument("--in", dest="indir", required=True)
    ap.add_argument("--out", dest="outdir", default=None)
    ap.add_argument("--render", default=None)
    ap.add_argument("--ext", default=".wav")
    ap.add_argument("--recursive", action="store_true")
    ap.add_argument("--bits", default=None)
    ap.add_argument("--dry", action="store_true")
    a = ap.parse_args()

    render = find_render(a.render)
    ext = a.ext.lower()
    files = []
    if a.recursive:
        for root, _dirs, names in os.walk(a.indir):
            for n in sorted(names):
                if n.lower().endswith(ext):
                    files.append(os.path.join(root, n))
    else:
        for n in sorted(os.listdir(a.indir)):
            p = os.path.join(a.indir, n)
            if os.path.isfile(p) and n.lower().endswith(ext):
                files.append(p)
    if not files:
        sys.exit(f"batch_render: no *{ext} files in {a.indir}")

    outdir = a.outdir or (a.indir.rstrip("\\/") + "_rendered")
    os.makedirs(outdir, exist_ok=True)
    print(f"batch_render: {len(files)} file(s) -> {outdir}")
    print(f"  chain:  {a.chain}")
    print(f"  render: {render}")

    ok = fail = 0
    t0 = time.time()
    failures = []
    for i, src in enumerate(files, 1):
        rel = os.path.relpath(src, a.indir)
        dst = os.path.join(outdir, rel)
        os.makedirs(os.path.dirname(dst) or ".", exist_ok=True)
        cmd = [render, src, a.chain, dst]
        if a.bits:
            cmd += ["--bits", a.bits]
        if a.dry:
            print(f"  [{i}/{len(files)}] DRY {rel}")
            ok += 1
            continue
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode == 0 and os.path.exists(dst):
            ok += 1
            print(f"  [{i}/{len(files)}] OK   {rel}")
        else:
            fail += 1
            failures.append((rel, (r.stderr or r.stdout or "")[-200:]))
            print(f"  [{i}/{len(files)}] FAIL {rel}: {failures[-1][1][:120]}")
    dt = time.time() - t0
    print(f"batch_render: done in {dt:.1f}s - {ok} ok, {fail} failed")
    if failures:
        print("failures:")
        for rel, err in failures:
            print(f"  {rel}: {err}")
    sys.exit(1 if fail else 0)


if __name__ == "__main__":
    main()