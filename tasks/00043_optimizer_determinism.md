# 00043 — Optimizer determinism for note-driven chains: theta0 candidacy, key-sync pins, release-tail gap

Status: **SHIPPED 2026-12-18** (match.cpp, commits ba67891-range + a3a3f39).
Result: first genuine synth-space match — Dexed riser mapping 24.6862
(99.5th pct) -> **17.4791 (68.2nd pct)**, converged 1149 evals, family
median 15.85 = remaining target. Artifacts:
scratch/match_assets/reports/synth_mapping_risers/dexed4_seed101.* +
compare_dexed4.mp3 (sent to user).

## The three state bugs (each found by measurement, in order)

1. **theta0 never competed as a candidate.** match.cpp evaluated theta0 once
   for the "initial cost" report line; CMA's internal best tracks only
   population samples (theta0 + sigma*z). With wide sigma every sample can
   be worse than the untouched start — observed: initial 24.69 vs shipped
   artifact 84.36 ("converged" to a patch worse than the start; the start's
   score dangled unused). Fix: initial.cost competes with the best run;
   winner -> bestTheta (+ "keeping theta0" log line). The downstream
   `finalEv = evaluate(bestTheta)` propagates it to wav/json/report.
2. **Free-running LFO/osc phases = cross-run nonreproducibility.** Same
   theta0 scored 49.77 vs 19.14 in two fresh processes (Surge, unpinned);
   pinning noise/LFO-amps/unison/drift did NOT fix Surge (per-note
   randomness is deeper -> 00042 avg-renders postscript: R~64 needed,
   impractical). For Dexed: pinning `Lfo Key Sync=1` + `Osc Key Sync=1`
   (unmanaged chain params) made two 300-eval runs BIT-IDENTICAL
   (24.6862 / 132.2425, spread 0.000000).
3. **Release tails poison subsequent evals.** Post-loop re-evaluation of
   the SAME theta0 scored 132.24 vs 24.69 fresh — deterministic (same
   trajectory -> same value) but cumulative: each eval's noteOff tail is
   still ringing into the next eval's warmup/measure (0.5 s warmup cannot
   clear a multi-second release). Warmup sweep (0.5 -> 4.0 s) moved it
   132.24 -> 86.03 but also shifted the envelope-in-window (init moved
   24.69 -> 102.54), so warmup is NOT the fix. Fix: `--eval-gap-sec N`
   (default 0 = legacy byte-identical) processes N seconds of silence with
   the note RELEASED after each eval, so tails decay before the next
   trigger. Proof: 50-eval probe reached 19.61 with final ==
   optimizer best-tracking (first run in project history where the
   post-loop state matches the in-loop state); full run kept the property
   at 1149 evals.

## Evidence chain (all reproducible from the artifacts)

- Host engine exonerated: FX-chain double-render bit-identical across
  processes (hashes equal); synth chains varied -> plugin-internal state.
- Surge stochasticity quantified: R=5 averaged-cost repro spread 9.4 (20%);
  single-draw spread 19-52 -> needs R~64 for sigma~1.5 (00042 postscript).
- Dexed determinism: 2x1-eval fresh runs identical (24.6862); with
  key-sync pins, 2x300-eval runs identical end-to-end.
- Final mapping run: keysync chain + gap 2.0 + theta0-candidate fix,
  36-dim curated FM subset, v3 features, CMA seed 101, 2500 budget,
  converged 1149: 24.6862 (99.5th pct) -> 17.4791 (68.2nd pct),
  nearest Alarm Riser z-L2 19.89.

## Shipped changes (match.cpp)

- theta0 vs best-run comparison + "keeping theta0" log (bug 1).
- `--eval-gap-sec` (bug 3): args struct, parse, usage line, gap block
  after the noteOff in the per-eval render (silence through the chain).
- (`--avg-renders` from 00042 stays: default 1, useful for mildly
  stochastic plugins; NOT the synth fix - see 00042 postscript.)

## Engine roles settled

- **Dexed = optimization engine** (deterministic with key-sync pins).
- **Surge = runtime/augmentation synth** (per-note stochasticity = natural
  variation for augmentation clouds; its space stays out of the optimizer).

## Next iterations (queue)

- Push below the 15.85 median: multi-seed CMA, sigma tuning (0.25
  converged early at 1149; wider budget + moderate sigma), finer op params
  (Frequency Fine, EG stages 2-4), post-synth FX slot (Dragonfly/Surge FX
  — the FX-chain engine's 11.03 shows the headroom).
- Augmentation cloud on the mapped space (notes x params x FX).
- Host-side: key-sync pins are chain-json-level; a plugin-capability probe
  (does this synth need key-sync for determinism?) could automate the pin.