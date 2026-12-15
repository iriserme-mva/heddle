# 00035 — Offline match: spectrum + dynamics, find parameters, save transformed audio

Status: PLANNED (design discussion with user 2026-12-15; awaiting GO).
Family integration: **docs/MATCH_FAMILY.md** - shared substrate (F1-F4 core,
E1-E4 engines), what changes after integration, build order, risk register.

Family: 00033 (real-time in-chain spectral match), 00034 (3-state morph).
Shares the spectral matcher core (00033 P2) and the band-analysis code;
00035 is OFFLINE and adds DYNAMICS - no ring capture needed anywhere.

## Concept (user's words, paraphrased)

Two recordings: source S (the one to transform) and reference R (the goal).
Adjust S through the rack's chain - Pro-Q3 (EQ) + Pro-MB (multiband
dynamics) - until S matches R in BOTH spectrum and dynamics. Everything
runs OFFLINE. Aim: **find the parameters and save the transformed audio**.

Offline removes 00033's whole capture layer: heddle-render IS the tap -
render S through the chain with candidate parameters, measure, adjust,
repeat. No real-time constraints, no ring buffers, hundreds of
iterations practical (each = one render pass).

## What already exists

- **heddle-render**: offline audio->audio through the real VST3 chain
  (JUCE backend), per-block parameter evaluation - the iteration engine.
- **Config `params` block**: load-time values per param - the injection
  mechanism (generate a config with candidate theta, render, measure).
- **Parameter enumeration**: Pro-Q3's 517-param surface (ids logged in the
  field); Pro-MB's bands enumerate the same way - names/ids discoverable,
  no hardcoding.
- **Persistence formats**: values sidecar / config JSON - discovered
  parameters save in a format the LIVE rack chain loads directly.
- **00033 P2 (shared)**: log-band spectra, correction curves, band fit -
  the spectral half of the cost function.

## Algorithm (the "model" - deterministic, no ML in v1)

1. **Prep**: level-normalize S and R (RMS), same SR; decide comparison mode
   (see open questions: same-performance frame-wise vs different-take
   statistical profiles).
2. **Analyze**:
   - Spectral: log-band spectra of R vs S -> correction curve (00033 core)
     -> initial Pro-Q3 band fit (freq/gain/Q).
   - Dynamics: per-band short-term envelopes of R and S; per-band
     gain-vs-input-level profile g_b(x) = env_R,b / env_S,b -> the
     compression/expansion each Pro-MB band needs (threshold, ratio, knee);
     envelope time structure -> attack/release estimates.
3. **Optimize** (coordinate descent over theta, each evaluation = one
   render + measure):
   - cost = w_spec * spectral distance + w_dyn * per-band envelope/profile
     distance (+ optional RMS/loudness term);
   - analytic init (step 2) then local refinement until convergence or
     budget; report residual (dB) - instrumented, not hand-waved.
4. **Outputs**:
   - theta -> parameter file (names -> values) in the sidecar/config
     format the live rack loads;
   - rendered S(theta) -> WAV saved next to it;
   - before/after report: residual spectra + envelope distances.

CLI shape: `heddle-match --source s.wav --ref r.wav --chain chain.json
--out matched.wav --params matched.json [--iters N] [--w-dyn X]`.

## Phasing

- **O1 Analysis core (core/, unit-tested on synthetic signals)**: band
  spectra (shared with 00033 P2), per-band envelopes, gain-vs-level
  profiles, distance functions. Pure C++, no plugins.
- **O2 Render loop**: config generation from theta -> heddle-render/JUCE
  pass -> WAV measurement -> cost. The iteration skeleton + CLI shell.
- **O3 Optimizer**: analytic init (EQ from spectra; dynamics from
  profiles) + coordinate descent; convergence + residual reporting.
- **O4 Outputs**: param file in live-chain format, WAV save, report.

## Honest limits

- EQ reshapes existing content; it cannot ADD harmonics - if R differs
  from S by saturation/tape character, the residual stays (report it).
- Pro-MB's knobs are finite: band count, threshold/ratio/knee ranges,
  attack/release bounds. Dynamics the processor cannot express stay
  unmatched - the report quantifies what's left.
- Different performances (two takes) need statistical/profile-based cost
  (envelope quantiles, gain-vs-level curves), not frame-wise differencing;
  same-performance material (two mixes of one song) can be stricter.
- Global optimum is not guaranteed - coordinate descent from an analytic
  init is the practical answer; convergence + residual are reported.

## Open questions for the user

1. Same-performance or different-take material? (Sets the cost function:
   frame-wise vs statistical profiles - proposal: support both, default
   statistical.)
2. Cost weighting: spectrum-heavy or dynamics-heavy default? (Proposal:
   equal, CLI-tunable.)
3. Pro-MB bands: fit the bands the chain already has enabled, or let the
   optimizer choose band count/split? (Proposal: v1 = existing bands.)
4. Does the rendered WAV need to be bit-exact chain output, or is a
   dithered/mastered save fine? (Proposal: chain output as-is.)
5. Build order vs 00033: O1 shares 00033's P2 core - if both are wanted,
   build the shared core once (00033 P2 + 00035 O1 together), then split.

## Addendum R1 (user, 2026-12-15; family R3): EXPLORATION mode

The stated main use case is offline exploratory work - trying different
plugin setups. First-class CLI mode: `heddle-match --explore` batch-
generates chain/parameter VARIANTS (plugin choices, fits, budgets),
renders the same source through each via the E1 loop, ranks by feature
distance to the target(s), saves top candidates (params + WAVs + ranked
report). Each variant = one render pass, so exploration is cheap by
construction. (Family doc R3: MCP deferred; the CLI is the agent surface
for offline work - a shell-capable agent drives this mode directly.)

## Decisions (user, 2026-12-15; family R7): defaults CONFIRMED + absorbs 00033

- Different-take/statistical matching: CONFIRMED (default).
- Equal spectral/dynamics weights, CLI-tunable: CONFIRMED.
- No dithering: CONFIRMED.
- Fixed Pro-MB bands in v1; band-count variants only in --explore mode:
  CONFIRMED.
- 00033 FOLDED in: this task gains the live capture mode (ring-tap
  window + one-shot fit-and-apply) alongside offline matching.

## Progress (2026-12-15): O2/O3/CLI BUILT - heddle-match v0, E2E proven

- heddle-match (host tool, this task's CLI shape) built on the existing
  render machinery: chain loaded ONCE, per-evaluation theta push via
  JuceBackend::setParams, in-memory renders (no plugin reloads), F1
  measurement (level-normalized band spectra + envelope distances), F2
  compass search. Outputs: matched.wav (32-bit float) + matched.json
  (config with the best theta - loads into the live rack directly) +
  report.md (managed-param table, cost breakdown, per-band deltas,
  caveats).
- Level policy: the render is RMS-normalized to the reference before
  measuring (timbre-only cost; level is the trim's job - family R5).
  Consequence, by design: level-only params are invisible to the cost.
- Determinism: 1 s silence warmup per evaluation (plugin state at the
  window start then depends only on theta for decaying memories;
  long-memory plugins caveated in the report).
- Test plugin gained "Tilt" (one-pole lowpass, fc = 40*(12000/40)^x Hz,
  default 0.0 = EXACT bypass so every CI ratio assertion is unchanged)
  - the loop proves E2E on a JUCE-made plugin with ZERO commercial
  plugins (family R7 licensing decision in action).
- E2E harness (scratch/match_e2e.py), 2026-12-15, ALL PASS: source
  (110+470 Hz sines + noise, 3 s stereo 44.1k) -> reference rendered at
  Tilt=0.55 -> matcher recovers 0.5500 from start 0.0 (35 evals, cost
  19.5808 -> 0.0000) AND from start 0.10 (31 evals, 18.8591 -> 0.0000)
  - the control proves the search MOVES, not stays; matched.wav frame
  count exact (132300); report content asserted.
- Next increments (family order): F3 density + folder/explore mode (R6
  headline), then the live capture mode (folded 00033), then 00034.

## Progress (2026-12-15, second increment): high-dim optimizer toolkit

User direction: "appropriate optimisation tools in high dim space with
sampling, and stat significance estimates" (+ the RAVE latent-knob
input -> family R8). Landed in core (heddle::mo, dependency-free,
deterministic, cross-platform-stable RNG via mt19937 raw-word mapping):
- mo_sampler: Latin hypercube (stratified, seeded) + Halton sequence.
- mo_stats: percentile bootstrap CI, Wilson score interval, multi-start
  summary (best/median/worst/IQR + theta-space spread).
- mo_cma: compact CMA-ES (Hansen-tutorial defaults, Jacobi
  eigendecomposition per generation - validated to ~1e-15 recon error at
  cond 1e9 - Box-Muller normals, repair-clipped bounds).
  FOUND + FIXED via instrumented probe: the tutorial's h_sigma noise
  guard misreads a genuinely drifting path on a deterministic objective
  as noise -> sigma lockout -> premature freeze (Rosenbrock n=5 stalled
  at 1.436 forever). h_sigma is now a config knob, OFF by default
  (deterministic renders are our objectives; the guard stays available
  for stochastic costs). With it off, Rosenbrock converges.
- heddle-match integration: --optimizer compass|cma, --seeds k
  (multi-start; compass alternates LHS starts), --rng-seed,
  --rank-samples n (sampling-rank significance: best theta vs LHS draws,
  Wilson 95% CI + verdict), --cma-sigma. Report gains "## Optimization"
  and "## Statistical significance" sections.
Research grounding (domain-neutral per protocol): GP-based BO is weak
beyond ~10-20 dims (ACM CSUR survey); high-dim BO scales via latent
embeddings (REMBO/VAE) or BNN surrogates + trust regions - our whitened
direction basis is the linear, analytically invertible member of that
family, and RAVE (family R8) is the performance-proven latent-knob
precedent. Suite: 126 cases / 3858 assertions, green.
- E2E re-run with the toolkit (2026-12-15, harness RUN3): CMA mode,
  2 seeds, 30 rank-samples - recovered Tilt 0.5500 from start 0.0;
  per-seed costs 0.0013/0.0004; sampling rank: best beats 100% of 30
  LHS draws (Wilson 95% CI [88.6, 100.0]) -> SIGNIFICANT verdict in the
  report. Harness: ALL PASS (3 runs, 8 assertions).
