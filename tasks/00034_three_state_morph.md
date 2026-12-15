# 00034 — Three-state morph: manually configured VST states, interpolated with linear spectral movement and constant volume

Status: PLANNED (design discussion with user 2026-12-15; awaiting GO).
Family integration: **docs/MATCH_FAMILY.md** - shared substrate (F1-F4 core,
E1-E4 engines), what changes after integration, build order, risk register.

Companion to 00033 (auto-EQ match) — shares capture taps, the spectral
matcher, and the measurement culture; 00034 v1 does NOT require 00033.

## Concept (user's words, paraphrased)

Manually configure 3 states in a VST in the rack (e.g. three Pro-Q3 tones),
then interpolate between them (live, from the control surface). Two hard
requirements from the user:
1. **the spectral picture interpolates roughly LINEARLY** with the morph
   position (even, perceptual movement — not exponential/jumpy);
2. **volume stays CONSTANT** across the whole interpolation range
   (auto-gain compensation — morphing EQ must not pump the level).

## State selection (user decision D2, 2026-12-15)

Morph states are not hand-picked only. Given a sample dataset (folder),
the three anchor states are selected to be:
1. mutually **MOST DISTANT** - farthest-point (max-min) selection in
   feature space: s1 = medoid (most representative), s2 = farthest from
   s1, s3 = maximizing min-distance to {s1, s2} (Gonzalez FPS greedy);
2. **MOST ORTHOGONAL** in representation space - cosine penalty between
   anchor feature vectors (anchors span the simplex, not a line);
3. **CLOSEST TO the dataset** - anchors are REAL dataset members (not
   synthetic centroids), each the representative of its extreme region.
Selection runs on F1 features (24-band spectra v0; upgrade with F1-v2
envelope/coherence features - see the 00035 calibration section, which
also flags the position-artifact defect any selection must avoid). The
morph path then interpolates between the three anchors (E3 engine), with
the existing M1-M3 linearity/constant-volume checks.

## Mapping onto what exists

- **Per-block value pipeline**: the curve machinery already pushes
  sample-positioned waypoints through the raw queue every block. A morph is
  the same shape with *position* driven by the morph parameter instead of
  time: per block, evaluate the interpolated value at block start/end and
  push the pair -> smooth intra-block ramps for free.
- **State capture**: `backend_.paramValue` is O(1) (0.1.43) — a snapshot is
  one pass over the slot's surface. OSC commands `/morph/capture A|B|C`.
- **Managed set (auto-detected)**: the union of params that DIFFER between
  the three snapshots — no route configuration needed; params nobody
  touched stay untouched by the morph.
- **Constant volume — host-side trim**: the host owns the ring output write.
  Measure output RMS on a sliding window (~300 ms), smooth, and multiply the
  ring-out by a trim gain. Plugin-agnostic (works for ANY morphing VST, no
  reliance on Pro-Q3 exposing an output-gain param), zero-latency-cost at
  the parameter level. Loudness caveat: RMS is not perceptual loudness —
  dark->bright morphs sound louder at equal RMS; K-weighting approximation
  is the refinement if it matters in practice.
- **Persistence**: snapshots + managed list saved as a morph sidecar
  (`<chainName>.morph.json`), restored at launch like values sidecars.

## The linearity requirement — honest engineering

- **v1 (by construction, approximate)**: interpolate in the perceptually
  correct spaces — frequency GEOMETRICALLY (log), gain LINEARLY in dB,
  Q mildly (geometric), shape/enabled CATEGORICAL (snap at midpoint, or
  forbid: states must share band topology — capture validates and warns).
  For gentle bell-band morphs this is "roughly linear" spectrally, but it
  is NOT exact: the curve->spectrum response is nonlinear.
- **Verification (v1)**: ring taps make measurement free — at morph
  positions 0/0.25/0.5/0.75/1, capture a window, compute band spectra, and
  report the spectral-movement linearity error (dB deviation from the
  chord between endpoint spectra) via `/morph/status` + log. Instrumented,
  not hand-waved.
- **v2 (exact, via 00033's matcher)**: quantize the morph range into N
  positions (e.g. 16), FIT each position's target spectrum to the plugin's
  band surface with the 00033 matcher, and interpolate between the FITTED
  states — the morph then moves the spectrum linearly by construction
  (residual = fit error only). This is the fusion point of the two tasks.

## Morph control surface (open)

- Single fader: piecewise A->B (0..0.5), B->C (0.5..1).
- X/Y pad: barycentric weights over the 3 states (wA+wB+wC=1) — the
  natural 3-state surface; a corner = exactly that state.
- Position lives as an atomic float (OSC thread) read per audio block.

## Phasing

- **M1 Capture + storage**: OSC capture commands, sidecar, restore,
  topology validation (categorical mismatch warnings).
- **M2 Morph engine v1**: managed-set detection, log-f/dB-gain interpolation,
  per-block waypoint push, OSC position control, host-side RMS trim.
- **M3 Verification**: spectral linearity measurement at 5 positions +
  status reporting (this is what PROVES the user's requirement #1).
- **M4 Linearization (optional, needs 00033 P2)**: N-position fitted states.

## Limits (state to the user, always)

- Categorical params (band shapes, enable) cannot interpolate — the three
  states must share topology for a clean morph; capture enforces/warns.
- "Roughly linear" is exact only with M4; v1+M3 measures and reports the
  error instead of pretending.
- Constant volume = constant RMS (with smoothing); perceived loudness of
  extreme tonal shifts still varies — K-weighting is the upgrade path.
- Trim correction lags the morph by the smoothing window (~300 ms) —
  fast morphs get brief level deviation by design.

## Open questions for the user

1. Control surface: single fader (piecewise) vs x/y pad (barycentric)?
2. States: exactly 3, or N (the engine generalizes; UI effort grows)?
3. Managed set: auto-detect from differing params (proposal) vs an explicit
   allowlist?
4. Does M4 (exact linearization via the 00033 matcher) ride along, or is
   v1+verification enough?

## Decisions (user, 2026-12-15; family R7): defaults CONFIRMED

- Exactly 3 states (engine generalizes to N later): CONFIRMED.
- Faders first, x/y pad later: CONFIRMED.
- Managed set auto-detected (no allowlist): CONFIRMED.
