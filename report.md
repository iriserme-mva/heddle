# heddle-match report

- generated: 2026-12-17 18:20:08 (heddle-match 0.1.44)
- source: D:/Hermes/MV/scratch/match_assets/reports/synth_mapping_risers/source_trimmed.wav (44100 Hz, 1 ch, 132300 frames)
- reference: (none - density-only cost)
- chain: D:/Hermes/MV/scratch/match_assets/chains/chain_surge_riser_det.json (1 enabled slot(s))
- cost = 1.000000 * density (kNN family membership)
- level policy: no reference; the density cost is level-invariant by construction (-18 dBFS both sides)
- source pre-gain: -0.997226 dB applied (source was -17.002774 dBFS RMS -> -18.000000 dBFS before the chain - standardized operating point, F1-v2; theta contract: level source to -18 dBFS RMS, apply theta)
- warmup: 0.5 s of silence per evaluation (state determinism caveat: plugins with long memories may show evaluation noise)

## Sound family (folder mode)

- folder: D:/Hermes/MV/scratch/match_assets/riser_family
- files used: 37, skipped: 0, k requested: 5, k effective: 5
- sample rates: 44100 Hz, 108.112 s total
- features (F1-v3): v2 space (168 dims) + per-band inter-channel envelope coherence (24) + M/S balance trajectory mean/std (2) + flux/centroid descriptor stats (6) + loudness meter LRA/crest/dBTP (3) + modulation spectrum (5) = 208 dims, per-dim z-scored across the family
  - used: Alarm Riser.wav
  - used: Atmos sweep.wav
  - used: Bandpass riser.wav
  - used: Birdie riser.wav
  - used: Long Ms20 Noise Sweep.wav
  - used: Long Noise Sweep.wav
  - used: Long Noisey Riser.wav
  - used: Short Ms20 Noise Sweep.wav
  - used: Static Riser.wav
  - used: Stuttered Sweep.wav
  - used: Tone Riser 01 (C1).wav
  - used: Tone Riser 01 (C2).wav
  - used: Tone Riser 01 (C3).wav
  - used: Tone Riser 02 (C1).wav
  - used: Tone Riser 02 (C2).wav
  - used: Tone Riser 02 (C3).wav
  - used: Tone Riser 03 (C1).wav
  - used: Tone Riser 03 (C3).wav
  - used: Tone Riser 04 (C1).wav
  - used: Tone Riser 04 (C2).wav
  - used: Tone Riser 04 (C3).wav
  - used: Tone Riser 05 (C1).wav
  - used: Tone Riser 05 (C2).wav
  - used: Tone Riser 05 (C3).wav
  - used: Tone Riser 06 (C1).wav
  - used: Tone Riser 06 (C2).wav
  - used: Tone Riser 06 (C3).wav
  - used: Virus LFO Sweep 01.wav
  - used: Virus LFO Sweep 02.wav
  - used: Virus LFO Sweep 03.wav
  - used: Virus LFO Sweep 04.wav
  - used: Virus LFO Sweep 05.wav
  - used: Virus LFO Sweep 06.wav
  - used: Virus LFO Sweep 07.wav
  - used: Virus LFO Sweep 08.wav
  - used: Virus LFO Sweep 09.wav
  - used: Virus LFO Sweep 10.wav

## Managed parameters

| slot | param | theta0 | theta_best |
|---|---|---|---|
| surge | A FM Depth | 0.333333 | 0.333333 |
| surge | A FM Routing | 0.005 | 0.005 |
| surge | A Noise Color | 0.5 | 0.5 |
| surge | A Octave | 0.5 | 0.5 |
| surge | A Osc 1 Type | 0.005 | 0.005 |
| surge | A Osc 2 Type | 0.005 | 0.005 |
| surge | A Osc Drift | 0 | 0 |
| surge | A Pitch | 0.5 | 0.5 |
| surge | A Pitch Bend Down Range | 0.0875 | 0.0875 |
| surge | A Pitch Bend Up Range | 0.0875 | 0.0875 |
| surge | A Filter 1 Cutoff | 0.484615 | 0.484615 |
| surge | A Filter 1 FEG Mod Amount | 0.5 | 0.5 |
| surge | A Filter 1 Keytrack | 0.5 | 0.5 |
| surge | A Filter 1 Resonance | 0 | 0 |
| surge | A Filter 1 Subtype | 0.005 | 0.005 |
| surge | A Filter 1 Type | 0.005 | 0.005 |
| surge | A Filter 2 Cutoff | 0.484615 | 0.484615 |
| surge | A Filter 2 FEG Mod Amount | 0.5 | 0.5 |
| surge | A Filter 2 Keytrack | 0.5 | 0.5 |
| surge | A Filter 2 Offset Mode | 0 | 0 |
| surge | A Filter 2 Resonance | 0 | 0 |
| surge | A Filter 2 Subtype | 0.005 | 0.005 |
| surge | A Filter 2 Type | 0.005 | 0.005 |
| surge | A Filter Balance | 0.5 | 0.5 |
| surge | A Filter Configuration | 0.995 | 0.995 |
| surge | A Filter EG Attack | 0 | 0 |
| surge | A Filter EG Attack Shape | 0.5 | 0.5 |
| surge | A Filter EG Decay | 0.461538 | 0.461538 |
| surge | A Filter EG Decay Shape | 0.5 | 0.5 |
| surge | A Filter EG Envelope Mode | 0.005 | 0.005 |
| surge | A Filter EG Release | 0.230769 | 0.230769 |
| surge | A Filter EG Release Shape | 0.995 | 0.995 |
| surge | A Filter EG Sustain | 1 | 1 |
| surge | A Highpass | 0 | 0 |
| surge | A Keytrack Root Key | 0.472717 | 0.472717 |
| surge | A VCA Gain | 0.5 | 0.5 |
| surge | A LFO 1 Rate | 0.4375 | 0.4375 |
| surge | A LFO 2 Rate | 0.4375 | 0.4375 |
| surge | A Feedback | 0.5 | 0.5 |
| surge | A Pan | 0.5 | 0.5 |
| surge | A VCA Gain | 0.5 | 0.5 |
| surge | A Volume | 0.890899 | 0.890899 |
| surge | A Width | 1 | 1 |

## Cost

| | density | total |
|---|---|---|
| initial | 42.0158 | 42.0158 |
| final | 44.778 | 44.778 |

family calibration: 666 pairwise spectrum distances min 6.48731 / median 15.8523 / mean 16.1634 / max 25.5253; initial cost = 100th percentile, final cost = 100th percentile of that spread (a final cost near/below the median means the render sits inside the family's own variation; far above it means the match missed)

evaluations: 100 (budget 1 total, 100 per seed)
startStep 0.05, minStep 0.001

## Optimization

- optimizer: cma, seeds: 1, rng-seed: 101, cma-sigma0: 0.25
- per-seed final costs: 51.5432
- best seed: 0 (BUDGET SPENT - not necessarily optimal)
- nearest family member: Alarm Riser.wav (z-L2 51.517050)

## Statistical significance

- not computed (--rank-samples 0); the per-seed costs above are the only spread evidence

## Per-band spectrum (dB, 24 log bands)

(no reference - rendered spectrum shown; levels are the render's own)

| band | rendered |
|---|---|
| 0 | -74.6098 |
| 1 | -71.7339 |
| 2 | -64.2953 |
| 3 | -32.8432 |
| 4 | -27.6703 |
| 5 | -63.8528 |
| 6 | -34.2387 |
| 7 | -41.395 |
| 8 | -42.3997 |
| 9 | -44.8939 |
| 10 | -46.8375 |
| 11 | -50.2353 |
| 12 | -52.0527 |
| 13 | -54.0097 |
| 14 | -57.423 |
| 15 | -59.4382 |
| 16 | -62.0747 |
| 17 | -64.4035 |
| 18 | -67.0727 |
| 19 | -69.5915 |
| 20 | -72.1252 |
| 21 | -74.9099 |
| 22 | -78.1133 |
| 23 | -82.6381 |

## Caveats

- Feature-space validity is a PROXY: spectra + envelopes miss saturation, stereo width and transient character (family risk register).
- The search is LOCAL (compass descent / CMA-ES): the report states starts and convergence, never a global optimum.
- v0: static params only, stereo-downmix analysis.
- family membership is a kNN PROXY on 24-band spectra (F3 v0): folder envelopes/dynamics are not yet in the cost; MP3/AAC/OGG need conversion (no decoder in the product path).
