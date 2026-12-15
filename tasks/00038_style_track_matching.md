# 00038 — Style/track matching: reference track → parameter search → material in the reference's style

Status: IN PROGRESS (asset-acquisition step; user directive 2026-12-15:
"think of creative power you can get, eg make a track matching my style
(soundcloud.com/anp_music/mind-palace), or match mine and yours then to
greatest hist of next year ;)"). Vision logged as family R9.

## Concept

A reference track (the user's own release, a genre touchstone, a future
hits collection) defines a style FAMILY; the matcher searches chain
parameters (EQ + comp/MB) that transform SOURCE material toward that
family. Mechanically: 00035 folder mode with a style corpus as the
folder, plus explore mode to rank chain variants against it.

## Pipeline (built pieces, nothing new in core)

- reference corpus → folder mode family (kNN density cost, family-spread
  calibration shipped 2026-12-15 so costs are self-interpreting);
- source material → rendered through the rack chain → matched.wav/json;
- explore mode ranks chain variants vs the style family.

## First reference: "Mind Palace" by ANP (user's style track)

- soundcloud.com/anp_music/mind-palace (7:55, track 1345822315);
  resolved via api-v2 (client_id extracted from the public JS bundle);
  HLS-only transcodes → ffmpeg 9.0.1 pull pipeline (ffmpeg present on
  host); style ref stored OUTSIDE the repo (match_assets/style/),
  owner-shared for analysis, no redistribution.

## Vision extensions (parked, logged)

- "greatest hits of next year": a curated hits collection as style
  folder — same pipeline, bigger corpus.
- generative layer (torch lab, increment 2): dynamic sample generation in
  the allowed subspace (R5 control law θ = P_V(θ₀ + Σ zᵢvᵢ)) with
  dynamic augmentations (reverb blending etc.) — research layer, not the
  C++ product path. Lab framing (user): "closer to the task of mic
  matching from drum recordings, or dynamic sample generation in allowed
  subspace with dynamic augmentation such as blending in reverbs."

## Acceptance

- [ ] Mind Palace audio acquired + F1 features extracted
- [ ] style-family run: source material → matched render + report with
      family calibration
- [ ] A/B listening artifacts saved + delivered (email per delivery rule)