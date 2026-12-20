# 00047 — Augmentation cloud + density-model integration

Status: **SHIPPED 2026-12-20**. Cloud v1 rendered, audited, integrated as
first-class density-model training material; integration proof run green.

## Cloud v1 (local-walk material around a match point)

- Source: dexed5 champion chain (reports/synth_mapping_risers/
  dexed5_seed101.json — best theta baked into the export).
- Grid: 13 note keys (24..72) x 5 variants (base + 4 deterministic
  +-0.03 jitters on continuous dims; keysync pins + discrete knobs like
  Algorithm untouched; seed 101) = **65 renders** x 3 s, heddle-render on
  silence input (source-only chain -> synthetic cloud, no input material).
- Audit: 0 silent, 0 clipped; peaks 0.0215-0.1038 (median 0.062).
- Location: scratch/match_assets/reports/augment_cloud_v1/
  (chain_<note>_v<var>.wav + per-render chain json + CLOUD_MANIFEST.json).
  Every render reproducible from its chain file.

## Density integration ("training" = the fed folder)

mo_density is INSTANCE-BASED: buildDensityModelZ(features, k) z-scores the
fed feature vectors and answers kNN queries — there is no separate fit
step, so augmentation integrates by FEEDING:

- Union folder: scratch/match_assets/families/risers_aug/ = 37 riser family
  + 65 cloud = **102 points** (5151 pairwise distances).
- Proof run: the CHAMPION re-scored against the augmented model
  (dexed5 export chain as --chain, --max-evals 1 -> initial cost IS the
  champion's cost; artifacts aug_rescore_champion.*).

| model            | champion cost | percentile | calibration                  |
|------------------|---------------|------------|------------------------------|
| pure family (37) | 12.8575       | 12.46th    | min 6.49 / med 15.85 / max 25.53 |
| augmented (102)  | **8.8355**    | **2.35th** | min 4.10 / med 17.05 / max 29.53 |

VERDICT: AUGMENTATION_HOLDS_OR_IMPROVES (-31% cost; deeper inside the
spread in percentile terms).

## Honest caveat

The cloud is generated AROUND the champion, so closer kNN neighbours are
partly by construction (self-similarity bias). The percentile recalibration
is the fairer comparator, and the real test of augmentation value is
held-out: renders from OTHER theta regions (or the Surge stochastic synth)
should tighten the landscape without trivially hugging one point. Next
iteration: multi-point clouds (one per family member region) or a
champion-independent walker.

## Usage

Any match run can train on the augmented space today:
`--folder D:/Hermes/MV/scratch/match_assets/families/risers_aug`
(family-only runs remain valid; the report's calibration line always
describes the fed folder).