# 00042 — Match optimizer: averaged-cost evaluation for stochastic plugins

Status: **IMPLEMENTED + PROVEN 2026-12-17** — `--avg-renders N` in match.cpp
(evaluateOnce + averaging wrapper; R renders per eval, each with a fresh
note onset = independent plugin random state; cost components averaged;
default 1 = legacy path untouched). Acceptance probe (pinned riser chain,
300 evals, R=5): initial 51.49 -> final 45.96 = **-10.7%, VERDICT DESCENDS**
(vs the R=1 probe diverging 51.2 -> 166.9 and the unpinned 43-param run
moving nothing). Full run launched: 2500 evals, R=5, seed 101, pinned
43-param chain -> reports/synth_mapping_risers/seed101avg.*.

**Postscript - full run FAILED, R-scaling math closes the Surge track:**
2500-eval run (R=5) converged at 601 evals WORSE than start (45.12 -> 55.41;
history: best == initial, never improved). Repro test at fixed theta0 with
R=5: 51.41 vs 42.02 = spread 9.4 (20% of mean). Single-draw cost spread
was 19-52 => per-render sigma ~12-15 => sigma_mean ~5-7 at R=5 (matches).
Reaching sigma ~1.5 needs R ~ 64 renders/eval (~32 s/eval -> ~5 h for a
500-eval run): impractical. Pinning (noise/LFO/unison/drift) did NOT remove
the variance -> the randomness is deeper (per-note phase/seed inside Surge).
VERDICT: Surge's stochasticity cannot be averaged away at practical cost.
Pivot: deterministic engine (Dexed FM - releases probe; earlier 404 was
releases/latest -> use /releases list or /tags). Meanwhile the FX-chain
engine remains the proven mapper (deterministic: 11.03, 13.19th pct run).
--avg-renders stays shipped (default 1; useful for mildly stochastic
plugins / FX chains with any randomness) but is NOT the synth-mapping fix.

## Problem (evidence, 2026-12-17)

- Cross-process: two fresh heddle-match runs, identical theta0/seed/chain ->
  initial cost 49.77 vs 19.14 (unpinned), 45.92 vs 51.77 (pinned).
- Pinned chain (noise vol 0 + mute, LFO amps 0, unison detune 0 + voices
  min, drift 0): bare heddle-render x2 -> DIFFERENT wav hashes. FX-only
  chain x2 -> IDENTICAL hashes. => randomness is Surge-internal, not host.
- Within-run: riser run with 43 params, all dims reported unchanged, cost
  30.59 -> 62.99; 300-eval pinned probe: 51.22 -> 166.92 (diverging).
  Same theta re-evaluated gives different costs => per-eval state (likely
  per-note random phase/seed inside Surge) injects noise >> signal.
- Kick-mapping run (12 dims) numbers carry the same caveat (its miss
  verdict stands: cost far above family median either way).

## Design: --avg-renders N (default 1 = legacy, byte-identical behavior)

Per evaluation: render + feature-extract R times, AVERAGE the feature
vectors, then compute the density cost on the mean. Statistically this is
the expected cost under the plugin's randomness; gradients emerge once
R x noise-variance < signal-variance (R=3-5 expected for Surge).

- match.cpp: wrap the existing render+features block in an R loop;
  accumulate feature vectors (mean), single distance evaluation after.
- CLI: `--avg-renders N` (>=1; 1 skips the loop entirely - zero behavior
  change for every existing run/test).
- Report line records the R value; json echoes it.
- Cost: R x render time (riser eval ~0.7 s -> ~2.1-3.5 s at R=3-5;
  4500 evals ~ 2.6-4.4 h background - acceptable; budget study says gains
  front-load, so R matters more than eval count at fixed wall time:
  consider 1500 evals x R=5 over 4500 x R=1).
- Tests: core suite untouched (host-only change); E2E = rerun the 300-eval
  riser probe with --avg-renders 5: cost must DESCEND from its own initial
  (gradient proof) and theta must move.

## Alternative track (parallel, cheaper): deterministic engine

Dexed (FM, official GitHub releases, GPLv3, no per-instance randomness
expected) as a mapping engine: probe running (scratch/dexed_probe.py) -
double-render hash test. If deterministic: riser mapping runs there today
with zero repo change; Surge stays the runtime/augmentation synth where
per-instance variation is a feature.

## Decision rule

- Dexed probe deterministic AND riser match improves there -> run Dexed
  mapping now; avg-renders stays PROPOSAL (implement when a stochastic
  plugin is unavoidable).
- Dexed probe also stochastic (or space too poor for the material) ->
  implement --avg-renders per this doc.

## Lineage

Depends on: 00041 (note feed - renders must carry notes), 00035 (cost/
density machinery), riser mapping artifacts (reports/synth_mapping_risers).