# heddle-match report

- generated: 2026-12-15 20:13:34 (heddle-match 0.1.43)
- source: D:/Hermes/MV/scratch/match_assets/test1/source_room_a.wav (44100 Hz, 1 ch, 661500 frames)
- reference: D:/Hermes/MV/scratch/match_assets/test1/ref_overhead_l.wav (1 ch, 661500 frames)
- chain: D:/Hermes/MV/scratch/match_assets/chains/chain_tdr_test1.json (2 enabled slot(s))
- cost = 1.000000 * spectral + 1.000000 * dynamics
- level policy: render RMS-normalized to the reference (timbre-only cost; level is the trim's job - family R5)
- warmup: 1 s of silence per evaluation (state determinism caveat: plugins with long memories may show evaluation noise)

## Managed parameters

| slot | param | theta0 | theta_best |
|---|---|---|---|
| comp | Ratio | 0.5 | 0.837461 |
| comp | Threshold | 0 | 0.261106 |
| comp | Attack | 0.393277 | 0.419446 |
| comp | Release RMS | 0.520696 | 0.862321 |
| comp | Makeup | 0.5 | 0.638983 |
| comp | Dry Mix | 0 | 0 |
| eq | Band 1 Gain | 0.5 | 0.423682 |
| eq | Band 1 Frequency | 0.250715 | 0.318026 |
| eq | Band 2 Gain | 0.5 | 0.873243 |
| eq | Band 2 Frequency | 0.444762 | 0.179962 |
| eq | Band 3 Gain | 0.5 | 0.49549 |
| eq | Band 3 Frequency | 0.650301 | 0.639335 |

## Cost

| | spectral | dynamics | total |
|---|---|---|---|
| initial | 5.44763 | 7.77927 | 13.2269 |
| final | 2.14143 | 6.68343 | 8.82486 |

evaluations: 900 (budget 900 total, 450 per seed)
startStep 0.05, minStep 0.001

## Optimization

- optimizer: cma, seeds: 2, rng-seed: 20261215, cma-sigma0: 0.25
- per-seed final costs: 8.96198 8.82306
- best seed: 1 (BUDGET SPENT - not necessarily optimal)

## Statistical significance

- not computed (--rank-samples 0); the per-seed costs above are the only spread evidence

## Per-band spectrum (dB, 24 log bands)

| band | reference | rendered | delta |
|---|---|---|---|
| 0 | -19.2306 | -24.3309 | -5.10035 |
| 1 | -20.348 | -20.5352 | -0.1872 |
| 2 | -20.3908 | -18.3153 | 2.07555 |
| 3 | -17.2609 | -17.8375 | -0.576573 |
| 4 | -15.5296 | -18.0681 | -2.53853 |
| 5 | -17.3473 | -21.6304 | -4.28311 |
| 6 | -20.1947 | -23.5141 | -3.31934 |
| 7 | -22.3512 | -20.4165 | 1.93466 |
| 8 | -20.2224 | -16.3331 | 3.88935 |
| 9 | -19.505 | -18.9747 | 0.530286 |
| 10 | -22.3763 | -24.4076 | -2.03129 |
| 11 | -23.923 | -25.8521 | -1.92907 |
| 12 | -27.8572 | -27.2352 | 0.621954 |
| 13 | -29.5356 | -30.107 | -0.571446 |
| 14 | -31.9134 | -31.1179 | 0.795502 |
| 15 | -34.1215 | -32.4552 | 1.66625 |
| 16 | -36.4012 | -34.7249 | 1.67632 |
| 17 | -38.3565 | -37.3507 | 1.00579 |
| 18 | -39.2658 | -39.4493 | -0.183474 |
| 19 | -39.7883 | -41.2106 | -1.42229 |
| 20 | -41.8473 | -43.1292 | -1.28182 |
| 21 | -43.5012 | -45.2727 | -1.77147 |
| 22 | -46.1057 | -46.6991 | -0.593331 |
| 23 | -47.7105 | -46.5152 | 1.19531 |

## Caveats

- Feature-space validity is a PROXY: spectra + envelopes miss saturation, stereo width and transient character (family risk register).
- The search is LOCAL (compass descent / CMA-ES): the report states starts and convergence, never a global optimum.
- v0: static params only, stereo-downmix analysis.
