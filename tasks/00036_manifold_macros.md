# 00036 — Genre-valid parameter manifold → 6-axis producer macro surface

Status: **D1 SHIPPED 2026-12-20** (viewer diagnostic live; R6 amendments
below; X2-X4 remain designed-not-built). Design discussion 2026-12-15;
"last example" of the 00033/34/35/36 family.

D1 result (2026-12-20): --dump-features (Release build; folder-only gate,
44.1k rate default) dumped risers_aug = **102 points x 208 dims** (v3,
k=5, 303.1 s audio, 1 file skipped); manifold_viewer.py PCA: PC1 39.5% +
PC2 10.9% (cum 50.4%), family 37 vs cloud 65 colored, champion marked.
Artifacts: scratch/risers_aug_feats.json + scratch/manifold_risers_aug.png.
Regenerate: Release heddle-match.exe --folder
.../families/risers_aug --features v3 --dump-features risers_aug_feats.json
then .plot-venv python scripts/manifold_viewer.py --features
risers_aug_feats.json --manifest
match_assets/reports/augment_cloud_v1/CLOUD_MANIFEST.json --mark
chain_036_v0 --out manifold_risers_aug.png.
- **X2 v1 RESULT (2026-12-20, scripts/x2_walk.py on the v4 champion
  seed):** 120/120 proposals rendered+scored, cloud=120, **rejected=0**
  (boundary 24.249 never fired - at step 0.05 the champion's neighborhood
  is entirely in-style; cloud max 21.57 approached it). Greedy walk
  improved the champion: best **12.4520** (prop039) vs seed 12.6935
  (-1.9%); cloud cost min/med/max = 12.4520/14.0494/21.5682. Learned
  volume compensation (ungated K-weighted loudness, exact mo_loudness
  biquads): loudness-hot axes = eq Band 3 Gain +0.83, Band 3 Freq +0.62,
  Band 4 Gain +0.34, Band 1 Gain -0.33 LU per unit theta (the K-weighting
  peak region dominates, as physics says); seed->best predicted dL =
  +0.02 LU -> trim -0.02 dB (the walk stayed loudness-neutral - the
  compensation mechanism measures, correction near zero). theta moves of
  the best: comp Ratio +0.105, Release +0.086, Threshold -0.049; eq B4
  Gain +0.045, B2 Freq -0.042. A/B x2_walk_compare.mp3 (target|raw|
  seed|walk-best) + walk_map.png (PCA2 of cloud deltas, cost-colored)
  delivered. Caveat: measured with eval-gap 0 (same conditions as the
  original v4 run; the s2 replication suggests a +0.41 gap-shift on
  finals - same-conditions comparison 12.4520 vs 12.6935 is apples-to-
  apples).
- **X3 v1 RESULT (2026-12-20, scripts/x3_islands.py over the X2 cloud):**
  k-means + silhouette over the 120-point walk cloud: **silhouette
  negative for every k=2..5 (-0.017..-0.043) - the cloud is ONE
  CONTINUOUS manifold region, not discrete islands.** Honest negative
  result: per-island decomposition is not structure here; the k=2 split
  (41/79) is kept only as a control-law decomposition. Truncated control
  laws are faithful: island 0 = 4 axes (95% var), recon err mean 0.031 /
  max 0.057; island 1 = 7 axes, 0.028 / 0.049 (theta units).
  PER-ISLAND LOUDNESS SIGNATURES DIFFER (the R6 argument for per-island
  compensation): island 1 B3 Gain +1.01 LU/unit (~2x the pooled +0.83),
  B3 Freq +0.68, B4 Gain +0.45; island 0 B1 Freq -0.72, B3 Gain +0.57,
  B1 Gain -0.40 - pooling masks island-specific sensitivities. Artifact
  x3_islands.json = machine-readable control law for X4/host
  ("theta = seed + center_d + (z * std) @ V, |z| <= 2 in-style by
  construction"). X3 v2 (queued, cheap): real islands need a MULTI-BASIN
  cloud - walk from the compass basin (repl202) and cma basin
  (repl202cma) theta exports, union with the original-basin walk, then
  re-cluster; three distinct near-core basins already observed (00038).
- **X3 v1.5 methodology upgrade (2026-12-20, user guidance):** clustering
  moved OFF any 2-D PCA shadow - scripts/x3_clusters.py clusters in the
  standardized theta14 space AND a UMAP(10) embedding (umap-learn 0.6.1
  installed in .plot-venv via uv+ensurepip, python 3.14.7); per-cluster
  axis counts from LOCAL INTRINSIC DIMENSION (KNN-MLE
  d_i = 1/mean_j log(r_k/r_j), k=10; per-cluster 76th percentile,
  10x-sample-rule cap); sample-size audit per cluster; --walk-multi
  union mode for the multi-basin cloud. Single-cloud result: theta14
  silhouette -0.017 AND UMAP silhouette -0.017 - the continuous-manifold
  negative result is SPACE-ROBUST, not a projection artifact.
  Local-dim surprise: p76 = 9.95 / 12.17 (clusters 0/1) - the explored
  neighborhood is nearly FULL-dimensional (10-12 of 14 axes), so the
  capped 4/7-axis laws are deliberately conservative compressions;
  n-per-local-dim = 4.1 / 6.5 - the union cloud (360 pts) is what makes
  per-cluster laws statistically meaningful. 2-D projections are
  viewing-only, per guidance.
- **X3 v2 RESULT (2026-12-20, multi-basin union, x3_clusters.py
  --walk-multi):** three 120-pt basin walks unioned to a 360-pt cloud -
  original/tdr basin (seed repl202, best 12.4520), compass basin
  (repl202 rng202, best 11.8205), cma basin (repl202cma rng303, best
  **11.5313** = new walk best, same eval-gap-0 conditions); 120/120
  rendered, rejected=0, all 360 pts inside boundary 24.249. k=2 split:
  the COMPASS basin separates as its own cluster (n=120, cost
  11.82-16.26, med 13.00) while tdr+cma merge (n=240, cost 11.53-21.57,
  med 13.86) - REAL basin structure at union scale, but silhouette only
  -0.006 in BOTH theta14 and UMAP(10) (vs -0.017 single-cloud): basins
  are shallow connected regions, not discrete islands - the continuity
  verdict is refined, not overturned. Local dim p76 = 9.12 / 9.10 (~9 of
  14 axes; 10x-sample cap active for island 1), n-per-axis 26.7 / 13.3
  -> per-cluster laws now statistically meaningful (the union's purpose).
  Truncated-law recon err mean/max: 0.026/0.059 (island 0), 0.019/0.043
  (island 1). PER-ISLAND LOUDNESS SIGNATURES DIVERGE HARDER at union
  scale - island 0 B3 Gain +0.73 dominates (matches pooled +0.83);
  island 1 (compass) B3 Gain only +0.16, carried instead by B2 Gain
  -0.26 / B4 Gain +0.24 / B1 Gain +0.20: a single pooled compensation
  law would mis-trim the compass basin by design. R6 per-island (later
  host-side) compensation validated on real distinct basins, not just a
  k=2 control split. Artifact reports/x3_union_v1/ (x3_clusters.json +
  x3_clusters_map.png; A/B of the 11.5313 champion (walk prop070) vs
  11.8642 in ab_115313.mp3; walks in reports/x2_walk_{tdr,compass,cma}
  _v1/; seed self-verifies exact both: compass 12.0310, cma 11.8642).
  Next: X3 host-side trim integration (apply per-cluster law at render
  time), then H2, 00042.
Family integration: **docs/MATCH_FAMILY.md** - shared substrate (F1-F4 core,
E1-E4 engines), what changes after integration, build order, risk register.


## Concept (user's words, paraphrased)

Select 10–100 parameters across the chain (e.g. Pro-Q3 bands + Pro-MB
bands). Find the REGIONS of parameter space whose rendered output stays
within the genre's sample distribution. UMAP/PCA them onto 6 parameters -
under the 00034 constraints (roughly LINEAR scale per axis, CONSTANT
volume across each axis's range) - so the producer gets controllability
along 6 key directions of a 10–100-dimensional space.
User's own sketch: "a-la PCA after filtering out not realistic and
UMAPing the remaining?"

## The honest hard part (design around this first)

**Uniform sampling of 10–100 dims never lands in the valid region** - it
is a thin subset. So validity sampling cannot be a global sweep; it must
be a LOCAL WALK: start from curated seeds (the producer's own good
presets, the 00034 morph states, factory sounds), perturb parameters
slightly, render, keep the perturbation if the output features stay
inside the genre distribution (Metropolis-style accept/reject), repeat -
a random walk that grows a cloud of valid samples around the seeds.
Sample budget: thousands of offline renders (the 00035 O2 loop) - an
overnight batch, not interactive.

## Pipeline

1. **Genre model (X1)**: corpus of genre reference tracks (user-provided
   WAVs) -> feature vectors via the 00035 O1 analysis core (log-band
   spectra + per-band envelope profiles). Density model: kNN /
   Mahalanobis in feature space. (Shared with 00033/00035 - one core.)
2. **Validity sampler (X2)**: seed set -> local walk (above) -> cloud of
   valid parameter samples + their feature vectors. Output: the manifold
   sample set.
3. **Reduction (X3)**:
   - v1 = **PCA in a feature-weighted, whitened space**: whiten so equal
     movement = equal PERCEPTUAL movement (this is what makes the "linear
     scale" constraint tractable), project the valid cloud, keep 6 axes.
     PCA's gift: ANALYTIC inverse (projection + pseudo-inverse) - the
     producer's 6 knob positions map back to parameters in closed form.
   - v2 refinement = **UMAP** where the manifold is curved (discovers
     nonlinear structure) - but UMAP has NO native inverse, so the
     control mapping needs kNN-weighted interpolation or a local quadratic
     fit around the embedding. Verdict: PCA skeleton first (invertible,
     linear), UMAP only if the residual shows curvature that matters.
   - **Volume constraint**: renders are RMS-normalized before feature
     extraction (axes are level-neutral by construction), and the live
     surface re-applies the 00034 M2 host-side ring-output trim (constant
     volume at play time, plugin-agnostic).
   - **Axis calibration**: per-axis scale curves mapping knob travel to
     feature-space travel (the whitening gets this ~right; residual
     nonlinearity reported per axis).
4. **Inverse map + live surface (X4)**: z (6 floats, OSC) -> inverse map
   -> parameter vector -> per-block push through the 00034 M2 morph
   engine (smooth intra-block ramps) + trim. OSC surface: 6 macro faders
   (`/macro/<axis>`) or pad layouts - phone-realistic. Axis definitions +
   genre model + inverse map persist as files (sidecar family).

## What already exists

- 00035 O2 render loop = the sampler's engine (offline, config injection).
- 00035 O1 / 00033 P2 analysis core = features for BOTH the genre model
  and the validity test (one codebase, three consumers).
- 00034 M2 morph engine + host trim = the live 6-axis surface rides on it
  (per-block interpolation, constant volume).
- O(1) paramValue + set paths = live apply; sidecar formats = persistence;
  OSC = control plane.

## Honest limits

- Feature-space validity is a PROXY for perceptual validity: genre
  membership via spectra+envelopes misses saturation/stereo-image/
  transient character differences.
- 6 axes from 10–100 dims = lossy by design; the manifold is only covered
  near the seeds (local walk) - move far from known-good material and
  validity is unproven.
- UMAP inverse is approximate (kNN/quadratic) - smoothness of the
  producer's control is guaranteed only locally.
- Compute: the validity batch is hours-to-overnight; axis discovery
  one-shot; live surface cheap.
- "Roughly linear" and "constant volume" carry 00034's honest caveats
  (perceptual uniformity is approximate; RMS != loudness; trim lags the
  smoothing window).

## Phasing

- **X1** Genre model + feature pipeline (shares 00035 O1).
- **X2** Validity sampler (local walk over the render loop) + sample cloud
  export.
- **X3** Whitened PCA axes + calibration + level-neutrality; optional
  UMAP comparison report (curvature diagnostics).
- **X4** Inverse map + live 6-axis surface (00034 engine + trim + OSC +
  persistence).

## Open questions for the user

1. Genre corpus: which tracks, how many per genre? (Proposal: 10–50,
   user-curated folder.)
2. Seed set: your existing presets / 00034 morph states / factory?
   (Seeds define where the manifold is explored - garbage seeds, garbage
   axes.)
3. Surface: 6 faders vs 2x3 pads vs "select axis pair on pad, fine-tune
   on fader"? (Phone-realistic constraint.)
4. PCA-only v1 (invertible, linear) with UMAP as a later diagnostic -
   agree, or do you want UMAP in v1 despite the inverse problem?
5. Which parameters are in the 10–100: per-plugin selection UI, or a
   config file listing them? (Proposal: config file first.)

## Revision R1 (user, 2026-12-15): islands - the manifold is disconnected

The valid region is expected to be MULTIPLE DISCONNECTED ISLANDS (distinct
sound families - e.g. vintage-DI vs modern-extended vs synth-like - each
valid, separated by invalid ridges). A single global 6D projection smears
them; the design becomes:

1. **Discover**: multi-seed local walks (X2) naturally land in different
   basins - seed diversity matters; record walk provenance (which seed
   basin each sample came from) during sampling.
2. **Cluster the islands**: density/connectivity clustering of the sample
   cloud (feature space or whitened combined space), cross-checked against
   walk provenance. Islands get stable ids + labels.
3. **Per-island embedding at ~max local dim**: estimate each island's
   LOCAL intrinsic dimensionality (practical proxy: whitened per-island
   PCA eigen-spectrum - components above the noise floor / to 95% variance;
   TwoNN-style estimator as a diagnostic) and embed each island AT that
   dimension, capped for surface practicality (proposal: cap 6 per island).
   Per-island UMAP is its sweet spot (dense LOCAL clouds - the global-
   UMAP objection does not apply here), and per-island inverses are
   easier (kNN/quadratic on small dense local data).
4. **Surface**: island selector + that island's local axes. The linearity
   and constant-volume constraints apply PER ISLAND (whitening is
   per-island PCA; level-neutral by RMS-normalized features; trim
   unchanged).
5. **Island transitions ride 00034 - with a caveat**: direct interpolation
   between islands crosses the invalid ridge (that is WHAT makes them
   islands), so a morph would briefly pass through non-genre sound. Two
   legal options: (a) BRIDGES only where the sampler actually found valid
   crossings (the walk records them); (b) fast discrete switch (snap via
   the morph engine) with no intermediate state. No silent invalid
   traversal - transitions are explicit.

Revised phasing: X1 unchanged; X2 = multi-seed walks + provenance +
bridge recording; X3 = clustering + per-island dimension estimation +
per-island embeddings; X4 = island-selector surface + per-island inverse
maps + transitions (bridges/snap).

### Added open questions (R1)

6. Axis cap per island: 6 (phone-realistic, proposal) or the true local
   dim when higher?
7. Transition behavior default: snap (safe) vs bridge-follow (musical)
   when both exist?
8. Island naming/labels: auto from cluster centroid sound (nearest seed /
   user-tagged) or manual only?

## Clarification R2 (user, 2026-12-15): "that will be the params"

The per-island ~max-local-dim embedding coordinates ARE the producer's
control parameters - the surface is the params, not a view onto them.
Consequences:
- No separate macro-mapping layer to design: knob position z (per island)
  IS the operating point; the inverse map (z -> the 10–100 underlying
  params) is an internal implementation detail of the axis.
- Open question 6 answered: axes run at the island's true local dim; any
  cap is a UI-presentation constraint (how many faders the phone surface
  shows per island), not a design constraint - excess dims can be exposed
  as a secondary "advanced" row or the surface can paginate.
- Open question 5 (which 10–100 params) is demoted: the input selection
  is pipeline-internal (what the sampler walks), not producer-facing.

## Revision R3 (user, 2026-12-15): valid-region highlight on the 2D pads

Reading: the touch controls are 2D squares (pads) - highlight the VALID
REGION inside them, since a pad only shows a 2D slice of the manifold and
the producer cannot otherwise see where the sound stays genre-valid.
"Tough" controls (narrow valid bands / high sensitivity) matter most.

Design:
1. **Mask from the sample cloud, not new renders**: each 2D pad = a pair
   of the island's local axes; project the island's valid sample cloud
   onto that plane -> density/convex-hull mask (free, already computed).
   Uncertain/sparse spots optionally refined by rendering a coarse grid
   (the accept/reject test from X2, reused).
2. **Exposure**: OSC command returns the mask as a grid (e.g. 16x16 of
   booleans/weights per pad); rendered as a TouchOSC pad background image
   (layouts support per-pad backgrounds) and/or in the rack editor's own
   surface view.
3. **Tough-pad ranking**: valid-area fraction + sensitivity per pad;
   pads with small valid area or steep gradients get flagged (visual
   warning tint + sorted first), so the producer knows which squares to
   move in cautiously - the perceptual companion to the linearity and
   constant-volume constraints.
4. Static per island (mask depends on the OTHER axes' settings: computed
   at the island centroid by default; optional re-computation around the
   producer's current position later).

## Revision R4 (user, 2026-12-15): OSC inputs clipped to the cluster's valid coords; pads deferred

- **Pads (R3 visualization) DEFERRED** - "forget pads for now"; R3 stands
  as a later perceptual layer, not in v1 scope.
- **Runtime input constraint (new, v1)**: touch-OSC inputs to the island
  axes are CLIPPED at the host entry point (`/macro/<axis>` handler) to
  the remapped valid coordinates of the UMAPped cluster (the island's
  embedding + sample cloud, persisted with the axis definitions). The
  producer physically cannot command sound outside the genre-valid
  region (within cloud resolution) - safe by construction.
- **"At least" tiering**:
  - MINIMUM: axis-aligned clamp to the cloud's per-axis valid ranges
    (robust min/max, e.g. 1st-99th percentile or density-threshold
    bounds) - cheap, but bounding-box corners leak (a square pad around
    a round valid region has invalid corners).
  - PROPER ("remapped valid coords"): nearest-point projection onto the
    island's cloud/hull - z outside the support maps to the closest valid
    point in embedding space (kNN over the persisted cloud; the cloud is
    already an artifact, so this is a table lookup + distance scan, no
    renders at play time). v1 target = projection; clamp is the fallback
    for oversized clouds.
- Interactions: projection makes the axis ranges = the valid ranges, so
  the linearity calibration and the constant-volume trim operate entirely
  inside the safe region; the tough-control problem (R3's masks) is
  largely dissolved at the INPUT level - the producer cannot steer into
  invalid territory at all.

## Revision R5 (user, 2026-12-15; family R5): axes = directions in the allowed space

Amends X3/X4: the axes are DIRECTION VECTORS in parameter space (whitened
PCA directions of each island's valid cloud), not embedding coordinates.
Control law: theta = P_V(theta_0 + sum_i z_i * v_i) with P_V = nearest-
point projection onto the island's valid support (the R4 tier). No
inverse map machinery (kNN/UMAP inversion) exists or is needed; z_i are
distances along named directions. Curvature: LOCAL TANGENT REFIT -
re-PCA the cloud around the current position when travel accumulates, so
directions stay on the manifold; UMAP is diagnostic-only. The X4 live
surface, E4 input constraint, per-island linearity/volume constraints and
the X2 sampler are unchanged - they all feed or bound this one equation.

## Decisions (user, 2026-12-15; family R7)

- Seeds: CONFIRMED as a mix - the user's presets PRIMARY, plus factory
  sounds and morph states; walk provenance recorded.
- STILL OPEN (gates X1/sampler only): genre corpus - which genre, where
  the tracks come from (user's call).

## v1 slice D1 scoped (2026-12-20, watchdog resume of the dropped turn)

Status line updated to: PLANNED - v1 slice D1 scoped, implementation
not started (MSVC build slice -> attended session; no formal GO yet).

**D1 = manifold viewer diagnostic** - see what the production density
model sees, using 00047's existing artifacts (no new renders, no X1/X2
dependency): PCA 2D of the 102-point risers_aug space in the SAME
z-scored feature space the density model uses.

Steps (machine-executable):

1. **match.cpp dump flag** (only product change; diagnostic-only):
   - args struct (anchor: `int featureMode = 0;`): add
     `std::string dumpFeatures;`
   - arg parsing (anchor: `if (fv == "v0") a.featureMode = 0;` chain):
     add `--dump-features <out.json>` branch (requires --folder).
   - folder block (anchor: the `heddle-match: folder '%s': %d file(s)
     used` printf, after `feats`/`folderUsed` are final): `folderUsed[i]`
     <-> `feats[i]` are PARALLEL (the `fMax <= fMin` skip `continue`s
     before both pushes - verified in source). Write JSON
     `{"featureMode": N, "k": K, "sourceFolder": ..., "points":
     [{"name": ..., "features": [...]}]}`, then exit 0 (dump mode needs
     no chain/render).
2. **Build** heddle-match (JUCE target -> MSVC recipe per skill:
   Enter-VsDevShell 05b31e49 -Arch amd64; warm dir: build-msvc-perf2,
   last heddle-match.exe 2026-12-20 10:23 - ninja incremental; tee log
   to logs/build.log).
3. **Dump**: `heddle-match --folder
   D:/Hermes/MV/scratch/match_assets/families/risers_aug --features v2
   --dump-features <scratch>/risers_aug_feats.json` -> expect 102
   points (37 family + 65 cloud; CLOUD_MANIFEST.json labels chain_*).
4. **Viewer**: `scripts/manifold_viewer.py` (IN REPO - scratch prunes
   ~24h idle): numpy PCA (SVD) -> 2D; matplotlib Agg; family vs cloud
   colors from CLOUD_MANIFEST; `--mark <name>` highlights the champion
   (dexed5 seed101 export); `--out <png>`. Env:
   D:/Hermes/MV/scratch/.plot-venv (numpy 2.5.4 + matplotlib 3.11.2
   verified present 2026-12-20).
5. **Acceptance**: PNG shows 102 points, cloud cluster around the
   champion visible, family spread legible; viewer script committed
   (code-only policy: the dump JSON stays in scratch - data, not code);
   regeneration command recorded here.
6. Docs: STATUS entry + this doc's Status line.

NOT in D1 (documented as planned, not built): the real X1-X4 pipeline
(genre corpus, multi-seed validity walks, island clustering, live
surface) - D1 is the diagnostic that validates the feature-space view
before that investment. Open questions 1-8 above still gate X1.

## Revision R6 (user, 2026-12-20): musicality-defined neighborhood + learned volume compensation

User feature request (verbatim): "As for manifold learning- add another
feature: given current VSP Params set but user, explore their variation,
learn to compensate for volume, map in reduced dimension, preventing very
out-or-style areas by default. Neighbourhood is defined as becoming not
really musical at all (very out of style)"

Mapping onto the existing design (AMENDS X2/X3 semantics; no new X1/X4):

1. **Explore from the user's CURRENT parameter set**: theta_0 = the live
   user params is the walk CENTER (R5's control law already centers on
   theta_0; R6 makes the live session's params the DEFAULT seed -
   presets/factory/morph-states remain the wider seed mix per R7).
2. **LEARNED volume compensation** (amends X3's "RMS-normalized renders"):
   beyond per-render normalization, the walk FITS the loudness response
   across the explored cloud: K-weighted loudness (BS.1770 core shipped
   61907a9) ~ linear model in theta -> per-dimension sensitivities
   d(L)/d(theta_i) reported per axis; the 00034 M2 trim can pre-compensate
   the dominant direction; the calibration report flags loudness-hot axes.
   Normalization stays the floor; the learned model is the report+trim
   upgrade.
3. **Musicality-defined neighborhood** (THE key semantic): the valid
   region's boundary - X2's accept/reject test and R4's projection support
   - is DEFINED by musicality collapse: "becoming not really musical at
   all (very out of style)" = the rendered sample's density cost leaves
   the reference family's own variation. Operational threshold = the
   family calibration line every match report already prints (min /
   median / max of pairwise distances): median = inside the style's core,
   max = "still plausibly the style", beyond max = out-of-style. The
   genre corpus (X1) IS the musicality reference, and 00038's content-class
   law applies: the reference family must be content-comparable to the
   renders (synth renders need a synth family for a meaningful musicality
   test).
4. **Preventing out-of-style areas BY DEFAULT** = R4's nearest-point
   projection stays the default runtime constraint (commands outside the
   valid support map to the closest valid point). R6 confirms default-on;
   no opt-out in v1.

D1 (viewer diagnostic) unaffected; R6's learned-compensation report is a
D2+ viewer addition (loudness overlay on the PCA map - manifest/loudness
columns make it a plotting-only change once X2 records loudness per
sample).
