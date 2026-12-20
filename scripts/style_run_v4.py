#!/usr/bin/env python3
"""00038 v4 RELaunch (2026-12-20) - TDR Kotelnikov + Nova processor chain.

The original v4 launch (style_run_mp4.py, scratch) was killed silently and
its script lost to the 24h scratch pruner - lesson: run scripts live in the
repo, not scratch. Same design as the launch note in tasks/00038:
  chain_tdr_style.json (comp+eq, typed processor slots, factory params)
  x held-out source (mp_source10.wav) x style family (style_family10_ho,
  7 used / 2 skipped) x 2 runs of 1200 evals (seeds 2 and 101, parallel)
  --features v3 (208 dims), density-only cost, --eval-gap-sec 2.0
  (release-tail fix; TDR comps have moderate memory - gap keeps evals clean)
  --warmup-sec 0.5, source pre-gain to -18 dBFS RMS is match-side.

Pre-registered success (tasks/00038 v4 spec):
  initial ~11-24 and inside the family spread; final < initial;
  <= 16.58 = style-core direction found; <= 24.25 = inside variation.

Outputs: reports/style_mindpalace/mp4_tdr_s2.* and mp4_tdr_s101.*
Logs: scratch/v4_mp4_tdr_s2.log / v4_mp4_tdr_s101.log
"""
import os
import subprocess
import sys

ROOT = "D:/Hermes/MV"
MATCH = ROOT + "/projects/heddle/build-msvc-perf2/host/RelWithDebInfo/heddle-match.exe"
ASSETS = ROOT + "/scratch/match_assets"
OUTDIR = ASSETS + "/reports/style_mindpalace"

PARAMS = (
    "comp:Ratio,comp:Threshold,comp:Attack,comp:Release RMS,comp:Makeup,"
    "comp:Soft Knee,"
    "eq:Band 1 Gain,eq:Band 1 Frequency,eq:Band 2 Gain,eq:Band 2 Frequency,"
    "eq:Band 3 Gain,eq:Band 3 Frequency,eq:Band 4 Gain,eq:Band 4 Frequency"
)

BASE = [
    MATCH,
    "--source", ASSETS + "/style_source/mp_source10.wav",
    "--folder", ASSETS + "/style_family10_ho",
    "--chain", ASSETS + "/chains/chain_tdr_style.json",
    "--params", PARAMS,
    "--features", "v3",
    "--max-evals", "1200",
    "--eval-gap-sec", "2.0",
    "--warmup-sec", "0.5",
]

# NOTE: --seeds is a COUNT of CMA restarts (each gets max-evals/seeds
# evals), NOT a seed value - "s101" below therefore ran 101 x 100 =
# 10,100 evals (a useful accidental budget study; see tasks/00038).
RUNS = [("mp4_tdr_s2", "2"), ("mp4_tdr_s101", "101")]


def main():
    if not os.path.exists(MATCH):
        print("FATAL: match binary missing:", MATCH)
        return 2
    procs = []
    for stem, seed in RUNS:
        cmd = BASE + ["--seeds", seed, "--out", os.path.join(OUTDIR, stem)]
        log = open(os.path.join(ROOT, "scratch", "v4_%s.log" % stem), "w")
        print("launch", stem, "seed", seed, flush=True)
        procs.append((stem, subprocess.Popen(cmd, stdout=log,
                                             stderr=subprocess.STDOUT,
                                             cwd=OUTDIR)))  # CWD=reports dir: match drops report.md/matched.json there, never repo-root
    rc = 0
    for stem, p in procs:
        r = p.wait()
        print(stem, "rc", r, flush=True)
        rc |= r
    print("v4 relaunch done, rc", rc, flush=True)
    return rc


if __name__ == "__main__":
    sys.exit(main())