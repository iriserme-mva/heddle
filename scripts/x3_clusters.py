#!/usr/bin/env python3
"""00036 R6 / X3 v1.5: methodology-correct clustering (user guidance
2026-12-20):

  1. Cluster in the ORIGINAL high-dim space (standardized theta deltas)
     AND in a UMAP embedding when umap-learn is available - never on a
     2-D PCA shadow (PCA/UMAP-2D is for VIEWING only).
  2. Per-cluster axis count from LOCAL INTRINSIC DIMENSION: KNN-MLE
     estimator d_i = 1 / mean_j log(r_k / r_j) (k=10 neighbors),
     per-cluster 76th percentile (~1-sigma style heuristic per user),
     clipped by the sample-size guard (>= 10 samples per axis).
  3. Sample-size audit per cluster: n vs 10 x dims - clusters that are
     thin are flagged, not trusted.
  4. --walk-multi accepts several x2_walk walk_results.json files ->
     UNION cloud (multi-basin) clustering.

Output: x3_clusters.json (control-law artifact, superset of
x3_islands.json fields + local_dim stats) + x3_clusters_map.png
(UMAP-2D or PCA-2 viewing map, cluster-colored) + report md.

Usage:
  .plot-venv python scripts/x3_clusters.py \
    --walk-multi reports/x2_walk_tdr_v1/walk_results.json \
                  reports/x2_walk_compass_v1/walk_results.json \
                  reports/x2_walk_cma_v1/walk_results.json \
    --boundary 24.249 --outdir reports/x3_union_v1
"""
import argparse
import json
import os

import numpy as np


# ---------- clustering primitives (pure numpy; scipy/umap optional) ----

def kmeans(x, k, rng, iters=100):
    n = len(x)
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


def silhouette(X, lab, k):
    n = len(X)
    if k < 2 or np.unique(lab).size < 2:
        return -1.0
    D = np.sqrt(np.sum((X[:, None, :] - X[None, :, :]) ** 2, axis=2))
    sil = []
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


def best_k(X, rng, kmax=5):
    out = []
    for k in range(2, kmax + 1):
        lab, _ = kmeans(X, k, rng)
        s = silhouette(X, lab, k)
        out.append((s, k, lab))
    return max(out, key=lambda t: t[0])


def local_dim_mle(X, k=10):
    """Per-point intrinsic-dimension MLE from kNN distance scaling:
    under d-dim uniformity E[log(r_k/r_j)] = 1/d, so d_i = 1/mean(...)."""
    n = len(X)
    k = min(k, n - 1)
    D = np.sqrt(np.sum((X[:, None, :] - X[None, :, :]) ** 2, axis=2))
    np.fill_diagonal(D, np.inf)
    idx = np.argsort(D, axis=1)[:, :k]
    rk = D[np.arange(n)[:, None], idx[:, -1:]]
    rj = D[np.arange(n)[:, None], idx[:, :-1]]
    with np.errstate(divide="ignore", invalid="ignore"):
        logs = np.log(np.maximum(rk, 1e-12) / np.maximum(rj, 1e-12))
    d = 1.0 / np.maximum(np.mean(logs, axis=1), 1e-9)
    return np.clip(d, 0.5, X.shape[1])


def try_umap(X, n_comp, seed):
    try:
        import umap
        m = umap.UMAP(n_components=n_comp, random_state=seed,
                      n_neighbors=15, min_dist=0.0)
        return m.fit_transform(X), "umap"
    except Exception as e:
        print("umap unavailable (%s) - theta-space only" % e, flush=True)
        return None, "none"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--walk-multi", nargs="+", required=True)
    ap.add_argument("--boundary", type=float, required=True)
    ap.add_argument("--rng", type=int, default=101)
    ap.add_argument("--outdir", required=True)
    a = ap.parse_args()

    os.makedirs(a.outdir, exist_ok=True)
    clouds, tags = [], []
    seed_theta = None
    for i, p in enumerate(a.walk_multi):
        w = json.load(open(p, encoding="utf-8"))
        if seed_theta is None:
            seed_theta = w["seed_theta"]
        order = list(w["seed_theta"].keys())
        for c in w["cloud"]:
            clouds.append([c["theta"][k] for k in order])
            tags.append("w%d:%s" % (i, c["name"]))
        print("loaded %s: %d pts (seed cost-best %.4f)" %
              (os.path.basename(os.path.dirname(p)), len(w["cloud"]),
               w["best_cost"]), flush=True)
    dims = len(order)
    theta = np.array(clouds)
    w0 = json.load(open(a.walk_multi[0], encoding="utf-8"))
    costs = np.array([c["cost"] for p in a.walk_multi
                      for c in json.load(open(p, encoding="utf-8"))["cloud"]])
    loud = np.array([c["loudness"] if c.get("loudness") is not None else np.nan
                     for p in a.walk_multi
                     for c in json.load(open(p, encoding="utf-8"))["cloud"]])
    d = theta - np.array([seed_theta[k] for k in order])
    mu, sd = d.mean(axis=0), d.std(axis=0) + 1e-9
    zs = (d - mu) / sd
    n = len(d)
    print("union cloud: %d pts, %d dims" % (n, dims), flush=True)

    rng = np.random.default_rng(a.rng)
    report = {"n": n, "dims": dims, "boundary": a.boundary, "spaces": {}}

    # ---- space 1: standardized theta (original high-dim) ----
    s1, k1, lab1 = best_k(zs, rng)
    report["spaces"]["theta14"] = {"best_k": k1, "silhouette": s1}
    print("theta14: best k=%d silhouette=%.3f" % (k1, s1), flush=True)

    # ---- space 2: UMAP embedding (if available) ----
    lab_umap, s_umap, k_umap = None, None, None
    emb2d = None
    U, umap_kind = try_umap(zs, min(10, n - 1), a.rng)
    if U is not None:
        s_umap, k_umap, lab_umap = best_k(U, rng)
        report["spaces"]["umap%d" % U.shape[1]] = {"best_k": k_umap,
                                                   "silhouette": s_umap}
        print("umap: best k=%d silhouette=%.3f" % (k_umap, s_umap), flush=True)
        try:
            import umap as _u
            m2 = _u.UMAP(n_components=2, random_state=a.rng,
                         n_neighbors=15, min_dist=0.0)
            emb2d = m2.fit_transform(zs)
        except Exception:
            emb2d = None
    if emb2d is None:
        u, s, vt = np.linalg.svd(d - d.mean(axis=0), full_matrices=False)
        emb2d = (d - d.mean(axis=0)) @ vt[:2].T

    # ---- clustering used for artifacts: theta14 (primary) ----
    lab, k = lab1, k1
    ld = local_dim_mle(zs, k=10)
    islands = []
    for j in range(k):
        m = lab == j
        nj = int(m.sum())
        dj = d[m]
        # axis count: 76th pct of local dim, guarded by 10x sample rule
        p76 = float(np.percentile(ld[m], 76))
        cap = max(2, min(dj.shape[1], nj // 10))
        m_axes = int(max(2, min(round(p76), cap)))
        thin = nj < 10 * m_axes
        x = dj - dj.mean(axis=0)
        uu, ss, vvt = np.linalg.svd(x, full_matrices=False)
        V = vvt[:m_axes]
        std = (x @ V.T).std(axis=0) + 1e-9
        z = x @ V.T
        rec = dj.mean(axis=0) + z @ V
        err = np.sqrt(np.mean((dj - rec) ** 2, axis=1))
        isl = {"island": j, "n": nj, "axes": m_axes,
               "axes_source": "local_dim_p76=%.2f (10x-rule cap %d)" % (p76, cap),
               "thin_cluster": bool(thin),
               "local_dim_p50": float(np.percentile(ld[m], 50)),
               "local_dim_p76": p76,
               "center_d": dj.mean(axis=0).tolist(),
               "V": V.tolist(), "std": std.tolist(),
               "cost_min": float(costs[m].min()),
               "cost_med": float(np.median(costs[m])),
               "cost_max": float(costs[m].max()),
               "in_boundary_frac": float(np.mean(costs[m] <= a.boundary)),
               "recon_err_mean": float(err.mean()),
               "recon_err_max": float(err.max()),
               "tag_mix": sorted(set(t.split(":")[0] for t in
                                     [tags[i] for i in range(n) if m[i]]))}
        ok = m & ~np.isnan(loud)
        if int(ok.sum()) >= dims + 2:
            X = np.column_stack([np.ones(ok.sum()), d[ok]])
            beta, *_ = np.linalg.lstsq(X, loud[ok], rcond=None)
            isl["loudness_beta"] = dict(zip(order, beta[1:].tolist()))
        islands.append(isl)
        print("cluster %d: n=%d axes=%d(p76=%.2f) thin=%s cost %.2f..%.2f "
              "recon %.4f/%.4f tags=%s" %
              (j, nj, m_axes, p76, thin, isl["cost_min"], isl["cost_max"],
               isl["recon_err_mean"], isl["recon_err_max"], isl["tag_mix"]),
              flush=True)

    art = {"boundary": a.boundary, "k": k, "silhouette_theta": s1,
           "silhouette_umap": s_umap,
           "cluster_space": "theta14 standardized (primary); umap silhouette "
                            "reported for structure comparison",
           "law": "theta = seed + center_d + (z * std) @ V, |z_i| <= 2",
           "dims": order, "islands": islands,
           "walks": [os.path.basename(os.path.dirname(p))
                     for p in a.walk_multi]}
    jp = os.path.join(a.outdir, "x3_clusters.json")
    json.dump(art, open(jp, "w", encoding="utf-8"), indent=1)
    print("wrote", jp, flush=True)

    # ---- viewing map (2-D projection ONLY for viewing, per guidance) ----
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(figsize=(7.5, 6))
        sc = ax.scatter(emb2d[:, 0], emb2d[:, 1], c=costs, cmap="viridis_r",
                        s=30, alpha=0.9,
                        edgecolors=[plt.get_cmap("tab10")(lab[i])
                                    for i in range(n)], linewidths=0.6)
        from matplotlib.lines import Line2D
        handles = [Line2D([], [], marker="o", linestyle="", color="w",
                          markeredgecolor=plt.get_cmap("tab10")(j),
                          markerfacecolor="none",
                          label="cluster %d (n=%d)" % (j, int(np.sum(lab == j))))
                   for j in range(k)]
        ax.legend(handles=handles, fontsize=8)
        ax.scatter(*emb2d[np.argmin(costs)], marker="*", s=220, c="red",
                   zorder=5)
        fig.colorbar(sc, ax=ax, label="density cost")
        ax.set_title("X3 v1.5 union cloud: n=%d, %s-space clusters, "
                     "theta14 silhouette %.3f%s" %
                     (n, "umap" if s_umap is not None else "theta14", s1,
                      "" if s_umap is None else
                      ", umap silhouette %.3f" % s_umap))
        ax.set_xlabel("2-D projection (viewing only)")
        ax.set_ylabel("2-D projection (viewing only)")
        fig.tight_layout()
        pp = os.path.join(a.outdir, "x3_clusters_map.png")
        fig.savefig(pp, dpi=110)
        print("wrote", pp, flush=True)
    except Exception as e:
        print("map failed:", e, flush=True)


if __name__ == "__main__":
    main()