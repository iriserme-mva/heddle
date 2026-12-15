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
