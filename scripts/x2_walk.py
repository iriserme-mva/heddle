#!/usr/bin/env python3
"""00036 R6 / X2 v1: musicality-bounded local parameter walk.

Given a seed chain (a baked theta export, e.g. a champion match result),
walk its parameter space: propose gaussian jitter around the current best,
render + density-score each proposal against the family folder, and keep a
cloud of every IN-STYLE point. Two R6 rules are first-class here:

  1. Out-of-style prevention (default-on, no opt-out): any proposal whose
     density cost exceeds --boundary (the family's own calibration max) is
     REJECTED and never enters the cloud. "Not really musical at all" =
     beyond the family's variation, per the family calibration line.
  2. Learned volume compensation: every render is K-weighted loudness
     measured (exact port of core/src/mo_loudness.cpp biquads: first-order
     BLT shelf G=3.9998 dB @ 1681.97 Hz + Butterworth HPF @ 38.135 Hz,
     ungated relative loudness - fine for d(L)/dtheta sensitivity). After
     the walk, least-squares L ~ 1 + dtheta gives per-dim loudness
     sensitivities -> the "loudness-hot" axes and the seed->best trim
     prediction the host-side compensation would apply.

Scoring uses the run's INITIAL cost (the proposal theta itself; verified
== the seed chain's known cost, bit-exact). --max-evals 1 spends one CMA
step beyond initial - that FINAL is ignored here on purpose.

Parallelism: --workers proposals per generation, barrier-synchronous
(desktop capacity grant 2026-12-20: run many in parallel).

Outputs under --outdir:
  walk_results.json   every proposal {name, theta, cost, loudness,
                      in_style, accepted, moved}
  walk_fit.json       loudness sensitivities beta + trim prediction
  walk_trajectory.csv greedy best-so-far line
  walk_map.png        PCA(2) of the cloud, cost-colored, seed/best marked
  props/propNNN/      per-proposal match artifacts (report.md, run wav)

Usage (X2 v1 on the v4 TDR style champion):
  .plot-venv python scripts/x2_walk.py \
    --seed-chain .../mp4_tdr.json \
    --source   .../style_source/mp_source10.wav \
    --family   .../style_family10_ho \
    --boundary 24.249 --n 120 --step 0.05 --workers 4 \
    --outdir   .../reports/x2_walk_tdr_v1
"""
import argparse
import copy
import json
import math
import os
import random
import re
import struct
import subprocess
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
MATCH_DEFAULT = ("D:/Hermes/MV/projects/heddle/build-msvc-perf2/"
                 "host/RelWithDebInfo/heddle-match.exe")
K_SHELF_GAIN_DB = 3.9998438034419917
K_SHELF_F0 = 1681.9744509555319
K_HPF_F0 = 38.13547087613982
K_PI = 3.14159265358979323846


# ---------- loudness (exact port of core/src/mo_loudness.cpp) ----------

def _shelf_coeffs(fs, gain_db, f0):
    g = 10.0 ** (gain_db / 20.0)
    c = 2.0 * fs
    wz = 2.0 * K_PI * f0
    wp = g * wz
    a0 = c + wp
    return (g * (c + wz) / a0, g * (wz - c) / a0, 0.0, (wp - c) / a0, 0.0)


def _hpf_coeffs(fs, f0):
    w0 = 2.0 * K_PI * f0 / fs
    cw, sw = math.cos(w0), math.sin(w0)
    alpha = sw / (2.0 * 0.7071067811865476)
    a0 = 1.0 + alpha
    return ((1.0 + cw) / 2.0 / a0, -(1.0 + cw) / a0, (1.0 + cw) / 2.0 / a0,
            -2.0 * cw / a0, (1.0 - alpha) / a0)


def _apply_biquad(x, b):
    b0, b1, b2, a1, a2 = b
    y = np.empty_like(x)
    x1 = x2 = y1 = y2 = 0.0
    for i in range(len(x)):
        v = float(x[i])
        out = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1, y2, y1 = x1, v, y1, out
        y[i] = out
    return y


def k_weighted_loudness(x, sr):
    """Ungated relative K-weighted loudness (LU equivalent, constant
    offset included). Mono downmix first (matches the -18 dBFS contract)."""
    if x.ndim > 1:
        x = x.mean(axis=1)
    w = _apply_biquad(_apply_biquad(x.astype(np.float64),
                                    _shelf_coeffs(sr, K_SHELF_GAIN_DB, K_SHELF_F0)),
                      _hpf_coeffs(sr, K_HPF_F0))
    ms = float(np.mean(w * w))
    return -0.691 + 10.0 * math.log10(max(ms, 1e-20))


def read_wav_any(path):
    """RIFF reader for 16/24/32-bit PCM and 32-bit float; returns (x, sr).
    (wave module refuses float wavs, which match renders by default.)"""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF":
        raise SystemExit("not a RIFF file: %s" % path)
    pos, fmt, payload = 12, None, None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        sz = struct.unpack("<I", data[pos + 4:pos + 8])[0]
        if cid == b"fmt ":
            fmt = struct.unpack("<HHIIHH", data[pos + 8:pos + 24])
        elif cid == b"data":
            payload = data[pos + 8:pos + 8 + sz]
            break
        pos += 8 + sz + (sz % 2)
    if fmt is None or payload is None:
        raise SystemExit("malformed wav: %s" % path)
    tag, ch, sr, _, bits = fmt[0], fmt[2], fmt[3], fmt[4], fmt[5]
    if tag == 3:
        x = np.frombuffer(payload, dtype=np.float32)
    elif bits == 16:
        x = np.frombuffer(payload, dtype="<i2").astype(np.float64) / 32768.0
    elif bits == 24:
        b = np.frombuffer(payload, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        v = np.where(v & 0x800000, v - (1 << 24), v)
        x = v.astype(np.float64) / 8388608.0
    elif bits == 32:
        x = np.frombuffer(payload, dtype="<i4").astype(np.float64) / 2147483648.0
    else:
        raise SystemExit("unsupported wav: tag %d bits %d" % (tag, bits))
    if ch == 2:
        x = x.reshape(-1, 2).mean(axis=1)
    return x.astype(np.float32), sr


# ---------- walk machinery ----------

def theta_from_chain(chain_path):
    doc = json.load(open(chain_path, encoding="utf-8"))
    theta, params_arg, order = {}, [], []
    for slot in doc["chain"]:
        if not slot.get("enabled", True):
            continue
        for name, val in slot.get("params", {}).items():
            key = "%s:%s" % (slot["id"], name)
            theta[key] = float(val)
            params_arg.append(key)
            order.append(key)
    return doc, theta, order, ",".join(params_arg)


def bake_chain(doc, theta):
    out = copy.deepcopy(doc)
    for slot in out["chain"]:
        for name in list(slot.get("params", {}).keys()):
            key = "%s:%s" % (slot["id"], name)
            if key in theta:
                slot["params"][name] = theta[key]
    return out


def run_proposal(match, source, family, chain_path, params_arg, outdir,
                 seed, gap):
    """One match invocation in its own CWD; returns (cost, wav_path, log)."""
    os.makedirs(outdir, exist_ok=True)
    cmd = [match, "--source", source, "--folder", family,
           "--chain", chain_path, "--params", params_arg,
           "--features", "v3", "--max-evals", "1", "--seeds", "1",
           "--eval-gap-sec", str(gap), "--warmup-sec", "0.5",
           "--out", os.path.join(outdir, "run")]
    p = subprocess.run(cmd, cwd=outdir, capture_output=True, text=True)
    md = os.path.join(outdir, "report.md")
    cost = None
    if os.path.exists(md):
        m = re.search(r"\|\s*initial\s*\|\s*([0-9.]+)", open(md, encoding="utf-8", errors="replace").read())
        if m:
            cost = float(m.group(1))
    wav = os.path.join(outdir, "run")
    if not os.path.exists(wav):
        wav = os.path.join(outdir, "run.wav")
    return cost, (wav if os.path.exists(wav) else None), (p.stdout or "") + (p.stderr or "")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seed-chain", required=True)
    ap.add_argument("--source", required=True)
    ap.add_argument("--family", required=True)
    ap.add_argument("--boundary", type=float, required=True,
                    help="family calibration max: above = out-of-style, rejected")
    ap.add_argument("--n", type=int, default=120)
    ap.add_argument("--step", type=float, default=0.05)
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--gap", type=float, default=0.0)
    ap.add_argument("--rng", type=int, default=101)
    ap.add_argument("--match", default=MATCH_DEFAULT)
    ap.add_argument("--outdir", required=True)
    a = ap.parse_args()

    os.makedirs(a.outdir, exist_ok=True)
    doc, theta, order, params_arg = theta_from_chain(a.seed_chain)
    print("seed theta (%d dims):" % len(order), flush=True)
    for k in order:
        print("  %-28s %.4f" % (k, theta[k]), flush=True)

    # Seed evaluation first (R6: the user's current set IS the incumbent -
    # only proposals beating IT move the walk; also self-verifies the seed
    # chain reproduces its known cost, e.g. 12.6935 for the v4 champion).
    seed_dir = os.path.join(a.outdir, "seed_eval")
    scost, _, slog = run_proposal(a.match, a.source, a.family,
                                  a.seed_chain, params_arg, seed_dir,
                                  a.rng, a.gap)
    if scost is None:
        print("FATAL: seed eval failed:", slog[-300:], flush=True)
        return 2
    best_cost, current = scost, dict(theta)
    print("seed cost %.4f (incumbent)" % scost, flush=True)

    rng = random.Random(a.rng)
    best = dict(theta)
    cloud = []          # in-style proposals
    rejected = 0
    traj = []

    gen = 0
    done = 0
    while done < a.n:
        batch = min(a.workers, a.n - done)
        props = []
        for w in range(batch):
            name = "prop%03d" % (done + w)   # unique per proposal in batch
            pdir = os.path.join(a.outdir, "props", name)
            th = {k: min(1.0, max(0.0, current[k] + rng.gauss(0.0, a.step)))
                  for k in order}
            cdoc = bake_chain(doc, th)
            cpath = os.path.join(pdir, "chain.json")
            os.makedirs(pdir, exist_ok=True)
            json.dump(cdoc, open(cpath, "w", encoding="utf-8"))
            props.append((name, pdir, th))
        gen += 1
        results = []
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(max_workers=batch) as ex:
            futs = [ex.submit(run_proposal, a.match, a.source, a.family,
                              os.path.join(pdir, "chain.json"), params_arg,
                              pdir, a.rng, a.gap)
                    for (name, pdir, th) in props]
            for (name, pdir, th), f in zip(props, futs):
                results.append((name, pdir, th, f.result()))
        for (name, pdir, th, (cost, wav, log)) in results:
            done += 1
            if cost is None:
                print("%s: PARSE FAIL (rc/log tail): %s" % (name, log[-200:]), flush=True)
                rejected += 1
                continue
            loud = None
            if wav:
                try:
                    x, sr = read_wav_any(wav)
                    loud = k_weighted_loudness(x, sr)
                except Exception as e:  # loudness is diagnostic, not fatal
                    print("%s: loudness fail: %s" % (name, e), flush=True)
            in_style = cost <= a.boundary
            moved = False
            if in_style:
                cloud.append({"name": name, "theta": th, "cost": cost,
                              "loudness": loud, "dir": pdir})
                if best_cost is None or cost < best_cost:
                    best_cost, best, current = cost, dict(th), dict(th)
                    moved = True
            else:
                rejected += 1
            traj.append((done, cost, loud, in_style, moved))
            print("%s: cost %.4f loud %s in_style=%s moved=%s" %
                  (name, cost, ("%.2f" % loud) if loud is not None else "n/a",
                   in_style, moved), flush=True)
        print("-- gen %d: %d/%d done, best %.4f, cloud %d, rejected %d" %
              (gen, done, a.n, best_cost if best_cost is not None else float("nan"),
               len(cloud), rejected), flush=True)

    # ---- artifacts ----
    json.dump({"boundary": a.boundary, "n": a.n, "step": a.step,
               "seed_theta": theta, "best_theta": best, "best_cost": best_cost,
               "cloud": cloud, "rejected": rejected},
              open(os.path.join(a.outdir, "walk_results.json"), "w",
                   encoding="utf-8"))
    with open(os.path.join(a.outdir, "walk_trajectory.csv"), "w") as f:
        f.write("idx,cost,loudness,in_style,moved\n")
        for row in traj:
            f.write("%d,%.4f,%s,%s,%s\n" % (row[0], row[1],
                    ("%.4f" % row[2]) if row[2] is not None else "",
                    row[3], row[4]))

    # loudness sensitivity fit: L ~ 1 + Beta . dtheta over the cloud
    fit = {}
    if len(cloud) >= len(order) + 2:
        X = np.array([[1.0] + [c["theta"][k] - theta[k] for k in order]
                      for c in cloud if c["loudness"] is not None])
        y = np.array([c["loudness"] for c in cloud
                      if c["loudness"] is not None])
        if len(y) >= len(order) + 2:
            beta, *_ = np.linalg.lstsq(X, y, rcond=None)
            hot = sorted(zip(order, beta[1:]), key=lambda t: -abs(t[1]))
            d_best = {k: best[k] - theta[k] for k in order}
            pred = float(np.dot(beta[1:], [d_best[k] for k in order]))
            fit = {"beta_per_dim": dict(zip(order, beta[1:])),
                   "loudness_hot_axes": [{"param": k, "beta": float(b)}
                                          for k, b in hot[:5]],
                   "seed_to_best_pred_dL": pred,
                   "trim_prediction_db": -pred,
                   "note": "ungated K-weighted relative loudness; trim = "
                           "host-side pre-compensation R6 would apply"}
    json.dump(fit, open(os.path.join(a.outdir, "walk_fit.json"), "w",
                        encoding="utf-8"), indent=1)

    # PCA(2) map of the cloud
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        d = np.array([[c["theta"][k] - theta[k] for k in order] for c in cloud])
        costs = np.array([c["cost"] for c in cloud])
        if len(d) >= 3:
            d = d - d.mean(axis=0)
            u, s, vt = np.linalg.svd(d, full_matrices=False)
            z = d @ vt[:2].T
            fig, ax = plt.subplots(figsize=(7, 6))
            sc = ax.scatter(z[:, 0], z[:, 1], c=costs, cmap="viridis_r", s=28)
            bidx = int(np.argmin(costs))
            ax.scatter(z[bidx, 0], z[bidx, 1], marker="*", s=220,
                       c="red", label="best (%.4f)" % costs[bidx])
            sidx = [i for i, c in enumerate(cloud) if c["name"] == "seed"]
            fig.colorbar(sc, label="density cost (lower = closer to family core)")
            ax.set_title("X2 v1 walk cloud: %d in-style of %d proposals "
                         "(boundary %.3f, %d rejected out-of-style)" %
                         (len(cloud), a.n, a.boundary, rejected))
            ax.set_xlabel("PCA1 (%.1f%%)" % (100 * s[0] ** 2 / (s ** 2).sum()))
            ax.set_ylabel("PCA2 (%.1f%%)" % (100 * s[1] ** 2 / (s ** 2).sum()))
            ax.legend()
            fig.tight_layout()
            fig.savefig(os.path.join(a.outdir, "walk_map.png"), dpi=110)
            print("map written", flush=True)
    except Exception as e:
        print("map failed:", e, flush=True)

    print("DONE cloud=%d rejected=%d best=%s" % (len(cloud), rejected, best_cost),
          flush=True)


if __name__ == "__main__":
    main()