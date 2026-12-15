# 00036 — Genre-valid parameter manifold → 6-axis producer macro surface

Status: PLANNED (design discussion with user 2026-12-15; "last example"
of the 00033/34/35/36 family; awaiting GO).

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