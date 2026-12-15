# heddle-match report

- generated: 2026-12-15 19:57:09 (heddle-match 0.1.43)
- source: D:/Hermes/MV/scratch/match_assets/kicks/techno_kick_source.wav (44100 Hz, 2 ch, 30869 frames)
- reference: (none - density-only cost)
- chain: D:/Hermes/MV/scratch/match_assets/chains/chain_tdr_test2.json (2 enabled slot(s))
- cost = 1.000000 * density (kNN family membership)
- level policy: no reference; the density cost is level-invariant by construction (-18 dBFS both sides)
- warmup: 1 s of silence per evaluation (state determinism caveat: plugins with long memories may show evaluation noise)

## Sound family (folder mode)

- folder: D:/Hermes/MV/scratch/match_assets/kicks/house_family_real
- files used: 14, skipped: 1, k requested: 5, k effective: 5
- sample rates: 44100 Hz, 11.9474 s total
- features: 24 log bands, 20 - 20000 Hz (common fMax = min(20 kHz, 0.49 x lowest rate)); each file RMS-normalized to -18 dBFS
  - used: real_kick_01.wav
  - used: real_kick_02.wav
  - used: real_kick_03.wav
  - used: real_kick_04.wav
  - used: real_kick_05.wav
  - used: real_kick_06.wav
  - used: real_kick_07.wav
  - used: real_kick_08.wav
  - used: real_kick_09.wav
  - used: real_kick_10.wav
  - used: real_kick_11.wav
  - used: real_kick_12.wav
  - used: real_kick_13.wav
  - used: real_kick_14.wav
  - skipped: MANIFEST.txt (unsupported extension '.txt')

## Managed parameters

| slot | param | theta0 | theta_best |
|---|---|---|---|
| comp | Ratio | 0.5 | 0.725264 |
| comp | Threshold | 0 | 0.564992 |
| comp | Attack | 0.393277 | 0.625057 |
| comp | Release RMS | 0.520696 | 0.066786 |
| comp | Makeup | 0.5 | 0.346819 |
| comp | Soft Knee | 0.0625 | 0.255526 |
| comp | Dry Mix | 0 | 0.616363 |
| eq | Band 1 Gain | 0.5 | 0.462615 |
| eq | Band 1 Frequency | 0.250715 | 0.731308 |
| eq | Band 2 Gain | 0.5 | 1 |
| eq | Band 2 Frequency | 0.444762 | 0.516473 |
| eq | Band 3 Gain | 0.5 | 0.84875 |
| eq | Band 3 Frequency | 0.650301 | 0.422679 |
| eq | Band 4 Gain | 0.5 | 0.0154318 |
| eq | Band 4 Frequency | 0.771267 | 0.74243 |

## Cost

| | density | total |
|---|---|---|
| initial | 68.1289 | 68.1289 |
| final | 38.8037 | 38.8037 |

family calibration: 91 pairwise spectrum distances min 20.3209 / median 67.3426 / mean 77.1655 / max 173.896; initial cost = 52.7473th percentile, final cost = 12.0879th percentile of that spread (a final cost near/below the median means the render sits inside the family's own variation; far above it means the match missed)

evaluations: 900 (budget 900 total, 450 per seed)
startStep 0.05, minStep 0.001

## Optimization

- optimizer: cma, seeds: 2, rng-seed: 20261215, cma-sigma0: 0.25
- per-seed final costs: 38.8037 39.8858
- best seed: 0 (BUDGET SPENT - not necessarily optimal)

## Statistical significance

- not computed (--rank-samples 0); the per-seed costs above are the only spread evidence

## Per-band spectrum (dB, 24 log bands)

(no reference - rendered spectrum shown; levels are the render's own)

| band | rendered |
|---|---|
| 0 | -71.4893 |
| 1 | -53.6174 |
| 2 | -46.5954 |
| 3 | -49.1421 |
| 4 | -62.3179 |
| 5 | -77.4278 |
| 6 | -67.5677 |
| 7 | -67.8768 |
| 8 | -78.8535 |
| 9 | -81.6814 |
| 10 | -89.1707 |
| 11 | -90.1334 |
| 12 | -93.2291 |
| 13 | -99.8283 |
| 14 | -101.702 |
| 15 | -100.691 |
| 16 | -113.085 |
| 17 | -112.731 |
| 18 | -116.458 |
| 19 | -123.518 |
| 20 | -129.567 |
| 21 | -126.445 |
| 22 | -128.86 |
| 23 | -127.852 |

## Caveats

- Feature-space validity is a PROXY: spectra + envelopes miss saturation, stereo width and transient character (family risk register).
- The search is LOCAL (compass descent / CMA-ES): the report states starts and convergence, never a global optimum.
- v0: static params only, stereo-downmix analysis.
- family membership is a kNN PROXY on 24-band spectra (F3 v0): folder envelopes/dynamics are not yet in the cost; MP3/AAC/OGG need conversion (no decoder in the product path).
