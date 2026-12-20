#!/usr/bin/env python3
"""00036 D1: manifold viewer - PCA 2D of a heddle-match --dump-features JSON.

Env: D:/Hermes/MV/scratch/.plot-venv (numpy + matplotlib, Agg backend).
Usage:
  python manifold_viewer.py --features feats.json [--manifest CLOUD_MANIFEST.json]
      [--mark champion_substr] --out map.png

Colors: manifest-matched names -> cloud group; the rest -> family group.
--mark highlights matching points (e.g. the champion render). Prints the
explained-variance of the first two axes + group counts.
"""
import argparse
import json

import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--features", required=True)
    ap.add_argument("--manifest", default="")
    ap.add_argument("--mark", default="")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    d = json.load(open(a.features, encoding="utf-8"))
    pts = d["points"]
    names = [p["name"] for p in pts]
    X = np.array([p["features"] for p in pts], dtype=float)
    print("points:", X.shape[0], "dims:", X.shape[1],
          "| featureMode:", d.get("featureMode"), "| k:", d.get("k"))
    if X.shape[0] < 3:
        raise SystemExit("need >= 3 points for PCA")

    # z-score per dim (density-model convention), then PCA via SVD
    mu = X.mean(axis=0)
    sd = X.std(axis=0)
    sd[sd == 0.0] = 1.0
    Z = (X - mu) / sd
    Zc = Z - Z.mean(axis=0)
    U, S, Vt = np.linalg.svd(Zc, full_matrices=False)
    Y = Zc @ Vt[:2].T
    var = (S ** 2) / (S ** 2).sum() * 100.0
    print("PC1 %.1f%%  PC2 %.1f%%  (cum %.1f%%)" % (var[0], var[1], var[0] + var[1]))

    cloud = set()
    if a.manifest:
        try:
            man = json.load(open(a.manifest, encoding="utf-8"))
            cloud = {m.get("file", "").replace(".wav", "") for m in man}
        except Exception as e:
            print("manifest unreadable:", e)

    fam_x, fam_y, clo_x, clo_y = [], [], [], []
    for i, nm in enumerate(names):
        stem = nm.replace("\\", "/").split("/")[-1]
        if stem.replace(".wav", "") in cloud or any(c in stem for c in cloud if c):
            clo_x.append(Y[i, 0]); clo_y.append(Y[i, 1])
        else:
            fam_x.append(Y[i, 0]); fam_y.append(Y[i, 1])
    print("family:", len(fam_x), " cloud:", len(clo_x))

    fig, ax = plt.subplots(figsize=(9, 7))
    ax.scatter(fam_x, fam_y, s=18, c="#4a7dbf", alpha=0.8, label="family", linewidths=0)
    if clo_x:
        ax.scatter(clo_x, clo_y, s=18, c="#e0a640", alpha=0.8, label="augmentation cloud", linewidths=0)
    if a.mark:
        for i, nm in enumerate(names):
            if a.mark.lower() in nm.lower():
                ax.scatter(Y[i, 0], Y[i, 1], s=90, facecolors="none",
                           edgecolors="#ff5555", linewidths=1.6, zorder=5)
                ax.annotate(nm.split("/")[-1], (Y[i, 0], Y[i, 1]),
                            textcoords="offset points", xytext=(6, 4), fontsize=7)
    ax.set_xlabel("PC1 (%.1f%%)" % var[0])
    ax.set_ylabel("PC2 (%.1f%%)" % var[1])
    ax.set_title("manifold viewer - %s (mode %s, k=%s)" % (d.get("sourceFolder", "?"), d.get("featureMode"), d.get("k")))
    ax.legend(loc="best", framealpha=0.4)
    ax.grid(alpha=0.2)
    fig.tight_layout()
    fig.savefig(a.out, dpi=140)
    print("wrote", a.out)


if __name__ == "__main__":
    main()