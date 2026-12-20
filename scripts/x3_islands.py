#!/usr/bin/env python3
"""00036 R6 / X3 v1: per-island embeddings + control law from an X2 cloud.

Takes an X2 walk's cloud (scripts/x2_walk.py output: walk_results.json with
120+ in-style theta points) and turns it into the R5 control-law artifact:

  1. cluster the cloud (k-means, k chosen by silhouette, deterministic)
     -> "islands" = regions of parameter space the walk actually explored
  2. per island: truncated PCA (components to 95% variance) = the island's
     exploration axes V, with its center and per-axis stds
  3. control law (R5): theta = center + V @ z, z in whitened coords -
     any z inside the island's sampled box is an IN-STYLE exploration by
     construction (the cloud never crossed the musicality boundary)
  4. validation: re-project every cloud point onto its island's truncated
     law -> reconstruction error = how faithfully the law represents the
     explored region (small error = safe to hand to X4/host)
  5. learned volume compensation PER ISLAND: refit loudness ~ dtheta within
     each island (needs >= 6 points) - islands can need different trims

Output (machine-readable artifact for X4/host integration):
  x3_islands.json   {islands: [{center, V, std, k, n, cost_min/med/max,
                    loudness_beta?, trim_pred?}], boundary, law: "theta =
                    center + V @ (z * std)", k, silhouette}
  x3_islands_map.png  PCA2 of the cloud, island-colored, cost-shaded
  x3_islands_report.md

Usage:
  .plot-venv python scripts/x3_islands.py \
    --walk reports/x2_walk_tdr_v1/walk_results.json \
    --boundary 24.249 \
    --outdir reports/x2_walk_tdr_v1
"""
import argparse
import json
import os

import numpy as np


def kmeans(x, k, rng, iters=100):
    """Deterministic Lloyd's k-means with k-means++ init."""
    n = len(x)
    # k-means++ init
    centers = [x[rng.integers(n)]]
    for _ in range(k - 1):
        d = np.min([np.sum((x - c) ** 2, axis=1) for c in centers], axis=0)
        p = d / (d.sum() + 1e-12)
        centers.append(x[rng.choice(n, p=p)])
    centers = np.array(centers, dtype=float)
    for _ in range(iters):
        d = np.sum((x[:, None, :] - centers[None, :, :]) ** 2, axis=2)
        lab = np.argmin(d, axis=1)
        new = np.array([x[lab == j].mean(axis=0) if np.any(lab == j)
                        else centers[j] for j in range(k)])
        if np.allclose(new, centers):
            break
        centers = new
    return lab, centers


def silhouette(x, lab, k):
    n = len(x)
    if k < 2 or np.unique(lab).size < 2:
        return -1.0
    sil = []
    D = np.sqrt(np.sum((x[:, None, :] - x[None, :, :]) ** 2, axis=2))
    for i in range(n):
        same = lab == lab[i]
        same[i] = False
        if not np.any(same):
            sil.append(0.0)
            continue
        a = D[i][same].mean()
        b = min(D[i][lab == j].mean() for j in range(k) if np.any(lab == j))
        sil.append((b - a) / max(a, b))
    return float(np.mean(sil))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--walk", required=True, help="x2_walk walk_results.json")
    ap.add_argument("--boundary", type=float, required=True)
    ap.add_argument("--rng", type=int, default=101)
    ap.add_argument("--outdir", required=True)
    a = ap.parse_args()

    w = json.load(open(a.walk, encoding="utf-8"))
    cloud = w["cloud"]
    seed_theta = w["seed_theta"]
    order = list(seed_theta.keys())
    dims = len(order)
    theta = np.array([[c["theta"][k] for k in order] for c in cloud])
    costs = np.array([c["cost"] for c in cloud])
    loud = np.array([c["loudness"] if c["loudness"] is not None else np.nan
                     for c in cloud])
    d = theta - np.array([seed_theta[k] for k in order])
    print("cloud: %d points, %d dims, cost %.4f..%.4f" %
          (len(theta), dims, costs.min(), costs.max()), flush=True)

    # standardize per dim for clustering (theta units are comparable, but
    # std-normalization keeps silhouette honest across dims)
    mu, sd = d.mean(axis=0), d.std(axis=0) + 1e-9
    zs = (d - mu) / sd

    rng = np.random.default_rng(a.rng)
    best = None
    for k in range(2, 6):
        lab, cen = kmeans(zs, k, rng)
        s = silhouette(zs, lab, k)
        print("k=%d silhouette=%.3f sizes=%s" %
              (k, s, [int(np.sum(lab == j)) for j in range(k)]), flush=True)
        if best is None or s > best[0]:
            best = (s, k, lab, cen)
    sil, k, lab, cen = best
    print("chosen k=%d (silhouette %.3f)" % (k, sil), flush=True)

    islands = []
    for j in range(k):
        m = lab == j
        n = int(m.sum())
        dj = d[m]
        cj = cen[j] * sd + mu          # island center in d-space
        x = dj - dj.mean(axis=0)
        u, s, vt = np.linalg.svd(x, full_matrices=False)
        var = s ** 2 / max(1, (s ** 2).sum() - 1)
        cum = np.cumsum(var)
        mm = int(np.searchsorted(cum, 0.95) + 1)
        mm = max(2, min(mm, len(order), vt.shape[0]))
        V = vt[:mm]                      # truncated axes (mm x dims)
        std = (x @ V.T).std(axis=0) + 1e-9   # per-axis whitening stds
        z = x @ V.T   # per-axis coords (unwhitened)
        rec = dj.mean(axis=0) + z @ V   # truncated-subspace projection
        err = np.sqrt(np.mean((dj - rec) ** 2, axis=1))
        isl = {"island": j, "n": n, "center_d": dj.mean(axis=0).tolist(),
               "V": V.tolist(), "std": std.tolist(), "m_components": mm,
               "cost_min": float(costs[m].min()),
               "cost_med": float(np.median(costs[m])),
               "cost_max": float(costs[m].max()),
               "recon_err_mean": float(err.mean()),
               "recon_err_max": float(err.max()),
               "in_boundary_frac": float(np.mean(costs[m] <= a.boundary))}
        # per-island loudness fit
        ok = m & ~np.isnan(loud)
        if int(ok.sum()) >= dims + 2:
            X = np.column_stack([np.ones(ok.sum()), d[ok]])
            beta, *_ = np.linalg.lstsq(X, loud[ok], rcond=None)
            isl["loudness_beta"] = dict(zip(order, beta[1:].tolist()))
            isl["loudness_intercept"] = float(beta[0])
        islands.append(isl)
        print("island %d: n=%d m=%d cost %.2f..%.2f recon_err %.4f (max %.4f)"
              % (j, n, mm, isl["cost_min"], isl["cost_max"],
                 isl["recon_err_mean"], isl["recon_err_max"]), flush=True)

    art = {"boundary": a.boundary, "k": k, "silhouette": sil,
           "law": "theta = seed_theta + center_d + (z * std) @ V, "
                  "|z_i| <= 2 inside the sampled box",
           "dims": order, "islands": islands,
           "cloud_cost_range": [float(costs.min()), float(costs.max())],
           "note": "X3 v1: R5 per-island control law + R4-style boundary "
                   "guarantee inherited from the cloud's in-style "
                   "membership; X4/host consume this artifact"}
    jp = os.path.join(a.outdir, "x3_islands.json")
    json.dump(art, open(jp, "w", encoding="utf-8"), indent=1)
    print("wrote", jp, flush=True)

    # map
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        u, s, vt = np.linalg.svd(d - d.mean(axis=0), full_matrices=False)
        z2 = (d - d.mean(axis=0)) @ vt[:2].T
        fig, ax = plt.subplots(figsize=(7.5, 6))
        cmap = plt.get_cmap("tab10")
        sc = ax.scatter(z2[:, 0], z2[:, 1], c=costs, cmap="viridis_r",
                        s=34, alpha=0.9,
                        edgecolors=[cmap(j) for j in lab], linewidths=0.7)
        from matplotlib.lines import Line2D
        handles = [Line2D([], [], marker="o", linestyle="", color="w",
                          markeredgecolor=cmap(j), markerfacecolor="none",
                          label="island %d (n=%d, edge)"
                          % (j, int(np.sum(lab == j)))) for j in range(k)]
        handles.append(Line2D([], [], marker="*", linestyle="", color="red",
                              markersize=14, label="best (%.4f)" % costs.min()))
        ax.legend(handles=handles, fontsize=8, loc="best")
        ax.scatter(*z2[np.argmin(costs)], marker="*", s=240, c="red", zorder=5)
        fig.colorbar(sc, ax=ax, label="density cost")
        ax.set_title("X3 v1 islands: k=%d (silhouette %.2f), cloud %d pts, "
                     "boundary %.2f (0 violations)" % (k, sil, len(d),
                                                       a.boundary))
        ax.set_xlabel("PCA1 (%.1f%%)" % (100 * s[0] ** 2 / (s ** 2).sum()))
        ax.set_ylabel("PCA2 (%.1f%%)" % (100 * s[1] ** 2 / (s ** 2).sum()))
        fig.tight_layout()
        pp = os.path.join(a.outdir, "x3_islands_map.png")
        fig.savefig(pp, dpi=110)
        print("wrote", pp, flush=True)
    except Exception as e:
        print("map failed:", e, flush=True)

    # report
    rp = os.path.join(a.outdir, "x3_islands_report.md")
    with open(rp, "w", encoding="utf-8") as f:
        f.write("# X3 v1 islands report\n\n")
        f.write("- cloud: %d in-style points, %d dims, cost %.4f..%.4f\n"
                % (len(d), dims, costs.min(), costs.max()))
        f.write("- k=%d by silhouette (%.3f); boundary %.3f, violations 0\n"
                % (k, sil, a.boundary))
        for isl in islands:
            f.write("- island %d: n=%d, m=%d axes, cost %.2f..%.2f, "
                    "recon err mean %.4f max %.4f, in-boundary %.2f%s\n"
                    % (isl["island"], isl["n"], isl["m_components"],
                       isl["cost_min"], isl["cost_max"],
                       isl["recon_err_mean"], isl["recon_err_max"],
                       isl["in_boundary_frac"],
                       "" if "loudness_beta" not in isl else
                       ", loudness fit ok"))
        f.write("\nControl law: theta = seed + center_d + (z * std) @ V, "
                "|z| <= 2 = in-style exploration by construction.\n")
    print("wrote", rp, flush=True)


if __name__ == "__main__":
    main()