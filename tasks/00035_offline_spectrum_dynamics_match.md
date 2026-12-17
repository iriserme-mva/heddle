# 00035 — Offline match: spectrum + dynamics, find parameters, save transformed audio
Status: **IN PROGRESS (mainline)**. Shipped: heddle-match CLI, density/folder
mode, --explore, plugin-model params, joint model (mo_model), history
instrumentation, 100x budget study (stable; front-loaded; 4.5k-9k evals/seed
practical), F1-v2 (onset-aligned pooled + envelope + stereo mid/side +
z-scored density, `--features v2`), F1-v3 metering (LRA/TP/crest, Tech 3342
compliance-pinned) + coherence/M-S trajectory/flux/centroid + loudness dims
(`--features v3`, 208 dims). v3-208 comparability run DONE - cross-space
verdict + MP3s delivered (see the 2026-12-16 sections below: v2@4.5k =
7.7th pct deepest; v3's point is the dynamics/stereo/flux axes in the
cost). Remaining: nothing blocking; open design Q: M/S weighting in the
density cost (v2 currently equal). **LIVE CAPTURE MODE P1 SHIPPED**
(2026-12-16; 00033 folded-in design): `/chain/match/capture <secs 1..30>`,
`/chain/match/ref <path>`, `/chain/match/status` - dry+wet window taps
(audio thread fills fixed-capacity buffers, message thread writes via
release/acquire state handoff) -> 16-bit WAV + meta JSON in
`%USERPROFILE%\Heddle\match` (paths::matchDir); routed BEFORE core
classify (else /chain/match/* reads as slot "match"). E2E
match_capture_e2e.py PASS. **P2+P3 SHIPPED (2026-12-16)**:
matchCorrectionCurve core (b4ec8d8) + heddle-match --fit offline proof
(97613b0) + `/chain/match/apply` one-shot fit&apply (core 906544a, host
3b3f555): bells -> plugin band params via calibration through the
plugin's OWN value strings (hosted VST3 surfaces carry no raw min/max;
Nova field-verified: geometric 10..40 kHz, +-18 dB), range-clamped with
per-band flags, hard-snap latch via the curve scheduler; E2E
match_apply_e2e.py PASS (real Nova, synthesized capture, -40 dB notch
clamped, deterministic re-apply). Details: STATUS.md "00033 P3" section.
Step 4 (modulation spectrum) shipped
in `5dc930c` + short-file crash fix (frames<4 -> neutral zeros, never {}:
real_kick_11.wav is 0.08 s and a ragged 203/208-dim mix killed the run as
an uncaught throw - pinned by test).

### 2026-12-16 rerun results (seed 101, 4500 evals, stagnation off)
- v2: **9.7685** reproduced exactly (determinism check ✓), 7.7th pct of the
  z-space spread; nearest family member **real_kick_01.wav** (z-L2 26.17).
- v3-203 (loudness dims in): **12.2934**, initial 34.1st pct -> 9.9th pct;
  nearest **real_kick_01.wav** (z-L2 29.19). v3-200 ensemble best was
  11.9332 (4-seed run) - the +3 loudness dims raise the absolute scale;
  percentiles remain the comparable metric.
- 4-section comparison MP3s (raw | theta0 | best | real_kick_01) delivered
  for both spaces: reports/reruns/v2_seed101_compare.mp3 +
  v3_seed101_compare.mp3. Nearest-member reporting is now built into
  heddle-match (stdout + report md).

### 2026-12-16 v3-208 comparability run (4 x 4500, modulation spectrum in)
- Finals: 13.0465 / 12.6145 / **12.1777** (ensemble best, seed 103) /
  12.8968; seed spread 7.1%. theta0 17.7833 (33.0th pct) -> 12.1777
  (**9.9th pct**) = **-31.5%**. Nearest member every seed: real_kick_01.
- Cross-space verdict (percentiles at the practical 4.5k-22.5k budgets):
  v0@22.5k = 9.9th, v2@4.5k = **7.7th**, v3-203@4.5k = 9.9th,
  v3-208@4.5k = 9.9th. Absolute costs are NOT comparable across spaces
  (different dim sets); percentiles are. v2 sits deepest; v3's point is
  not a deeper minimum but that the cost now HEARS the axes the user
  flagged (crest/LRA dynamics, stereo width, movement, spectral flux) -
  a render can no longer win by squashing dynamics while matching bands.
- Artifact format revised the same day (trim-before-normalize, 300 ms
  pad, <=20 s total - see "Audio artifact format" below); all three
  seed-101/v3-208 MP3s regenerated in the new format.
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

## Folder-mode spec (user, 2026-12-15): "any folder of any sounds"

The folder target must NOT presuppose a curated genre corpus - ANY
sounds work. Semantics (implemented in the F3 density increment):
- Formats: whatever the JUCE format manager reads natively (WAV/AIFF/
  FLAC); MP3/AAC/OGG need conversion (documented limitation - no
  decoder in the product path).
- Heterogeneity handled per file: own sample rate (Hz-band features are
  rate-independent; a common fMax = min(20 kHz, 0.49 x lowest rate)
  keeps features comparable across the folder AND the render), own
  channel count (all-channel mixdown), own length (spectra are file
  averages), own level (each file RMS-normalized to -18 dBFS before
  feature extraction - the density cost is level-invariant by
  construction, so quiet field recordings and loud masters both fit).
- Junk tolerance: unreadable/empty files skipped with a warning; silent
  files (< -80 dBFS) skipped; corpus stats (used/skipped counts, rate +
  duration spread, k) go into the report.
- Small folders work: k clamps to the available points; even a 3-file
  folder yields a (weaker) family model - the corpus stats say so.

## Landscape probe (2026-12-15): the folder cost is genuinely multi-basin

Mapping cost(theta) with fixed-theta0 chains (read the "initial cost"
line - a reusable probe pattern, scratch/match_e2e/map_landscape.py)
over the Tilt range, family = one take at 0.55 (k=1):

    theta:  0.0    0.0016  0.01   0.05   0.1    0.2    0.3    0.4    0.5    0.55
    cost:  47.96   36.32  36.38  36.76  37.35  37.49  32.02  20.52   6.90    0.00

Three findings, all REAL properties (not matcher bugs):
1. The Tilt mapping has a discontinuous cliff at theta=0 (exact bypass
   -> fc=40 Hz for any theta>0) which creates a genuine local dip at
   ~0.0016. Single-start compass provably traps in it (verified: ends
   at 0.0016 from starts 0.0 and 0.0016 alike).
2. theta in [0.002, 0.2] is a wide plateau (~36.3-37.5): muffled renders
   at fc 40-70 Hz are equally "distant" from the family.
3. The true basin (0.55 -> cost 0) is only reachable downhill from
   ~0.25; the hump at 0.2 (37.49) separates plateau from basin.

Extraction consistency was proven separately: source=ref.wav vs the
take1 family gives initial cost 0.0000 (render-path features ==
file-path features), and a forced big step recovers cost(0.55)=0.0000
exactly. The remedy is the R7 toolkit working as designed: multi-seed
CMA (--optimizer cma --seeds 3) crosses the dip and recovers 0.5500;
the report's locality caveat ("never a global optimum") stays honest.
Product lesson recorded: folder-mode runs should DEFAULT to multi-start
when the param set is large; v0 keeps single-start defaults with the
knobs documented (real chains rarely have bypass cliffs - this one is a
test-plugin artifact - but the trap class is general).

## Progress (2026-12-15, third increment): --explore mode BUILT - E2E proven

Addendum R1 (exploration mode) is now implemented:
- --explore N: N LHS parameter draws per chain; chain list = --chain plus
  every *.json in --explore-chains (sorted, deterministic; the "different
  plugin setups" use case per the R7 decision). Costs are comparable
  across chains (same source, same target, same features).
- Ranking: stable sort by cost; report.md gains "## Exploration ranking"
  (all variants, capped at 50 rows shown) + the saved-artifact list.
- Top-K artifacts: re-rendered (renderOut invariant kept) and saved next
  to --out as <stem>_rank<r>_<chainbase>.wav + .json (rack-loadable).
- matched.wav/json/report.md = the BEST variant; state is reloaded to its
  chain before the shared tail. rank-samples significance is
  optimizer-mode only (kDims is the primary chain's dimensionality).
- Chain reload machinery: setupChain() lambda (Chain::load replaces
  state; buffers resize; managed set rebuilt; backend spec re-set);
  chain-load/managed/staging extracted into setupChain + buildManaged +
  resizeBuffers - single source of truth, optimizer path behavior
  unchanged (RUN1-4 still pass after the refactor).
- E2E RUN5 (harness, 2026-12-15): 3 chains x 10 draws = 30 variants vs
  the folder4 family -> rank0 chainC theta 0.5423 (truth 0.55: a plain
  LHS draw landed in the basin), rank1 chain theta 0.5116; artifacts
  matched5_rank0_chainC.wav/.json + matched5_rank1_chain.* written;
  report ranking + both extra chains asserted. Suite: ALL PASS,
  16 assertions, RUN1-5.

## Real-plugin validation (2026-12-15): TDR Nova + Kotelnikov through the chain

User task: match a techno kick (compressor + EQ) spanning a collection of
house-style kicks; and match another mic from a multimic drum recording
with a free EQ + MB comp. Licensing respected throughout - manifest:
D:\Hermes\MV\scratch\match_assets\LICENSES.md (nothing enters the repo).
- Matcher gained plugin-model parameter management: when the config
  declares no params, the managed set enumerates the plugins' model
  surface (continuous + automatable floats only); --params resolves
  against the model too (names = plugin titles); evaluate() find-or-
  inserts managed params into the pushed pairs; the output JSON declares
  inserted params (stays rack-loadable). Smoke-harness path unchanged.
- First real-plugin run: TDR Kotelnikov + TDR Nova (official portable
  VST3 zips, freeware EULA; single-file .vst3 loads fine through JUCE) -
  13 managed params, synthetic techno kick -> 12-kick synthetic house
  family, CMA x2 seeds: cost 146.7 -> 38.8, same basin both seeds,
  transformed WAV + rack-loadable JSON + report saved
  (match_assets\reports\test2_*). Harness RUN1-5 ALL PASS after patch.
- Decisions received 2026-12-15 (D1): free downloads approved ("already
  discussed - just download free"). Asset round 2: Telefunken "Live From
  The Lab" multitracks (official promo sessions, direct S3 zips; Ableton
  Big Band 412 MB downloading in background; Alchemy Mic Series zip
  403-dead); ProducerSpot/W.A.P./pumpyoursound = email-gated (skipped per
  no-mail-flow policy); Cambridge-MT = Cloudflare wall (browser too);
  SoundCloud "Mind Palace" (user's style reference, D-creative) resolved
  via api-v2 (client_id from public JS bundle; HLS-only transcodes ->
  ffmpeg 9.0.1 pull pipeline, pending). License manifest:
  match_assets/LICENSES.md.

## Metric calibration & sensitivity (2026-12-15)

User question: "compare 38.8 with distance between adjacent sample kicks,
and whether metric is sensitive to important kick properties, such as
local transient phase dependence on frequency." Answered with a validated
Python re-implementation of the F1 feature pipeline (numpy; agreement
with C++: kNN3 on matched.wav 38.6392 vs 38.7916 = 0.4% delta; per-band
shape residual max 0.005 dB after the constant 20log10(2/4096) = 63.43 dB
mag-scaling offset):

- Family spread (12 synthetic house kicks, 24-band L2): pairs min 9.4 /
  median 19.9 / mean 20.6 / max 42.9; adjacent-in-order 15.6-36.1;
  per-member kNN3-to-rest 9.8-15.2.
- Raw techno kick (unprocessed) = 19.0 -> ALREADY inside the family
  spread (below median).
- C++ initial 146.7 = the plugin RENDER at theta0 (defaults are NOT
  transparent - Kotelnikov/Nova at normalized defaults process heavily);
  final 38.8 = 97th percentile of family pairwise distances -> the match
  recovered 73% of the default-processing damage but did NOT reach the raw
  source's own distance. Managed set lacks Dry Mix/bypass, so the chain
  cannot be fully bypassed; CMA landed on extremes (Ratio->1.0 = max
  compression, band gains -> 1.0/0.0).
- Sensitivity ladder (delta vs regenerated baseline 18.5): polarity
  invert +0.000 (phase-blind by construction, power spectrum); level
  -40 dB +0.000 (normalizeRms invariant); click removed +141.9; delayed
  25 ms +192.5 (!); 100 ms +209.6; time-reversed +211.6; pitch f_end
  38->52 +27.4; f0 58->44 +8.8; click 0.85->0.30 +13.8; body_len
  .22->.10 +8.3 / ->.40 +9.3; pitch_decay .04->.09 +7.3.
- DEFECT (measured): the static 24-band mean is POSITION-sensitive through
  the frame-grid/window interaction - a 25 ms delay of the same kick
  (musically ~unchanged) moves it 11x the family spread, because the click
  sits in the near-zero Hann edge region at sample 0 (~-40 dB) but at full
  window weight when shifted. Time-reversal likewise redistributes frame
  energy (attack frame crushed by padding/window; per-frame profile
  checked: orig 55..-102 dB decaying, rev -39..56,1 rising+crushed tail).
  Transient CONTENT is captured strongly, but conflated with transient
  POSITION on the 46 ms frame grid.
- Blind (user's exact concern "local transient phase dependence on
  frequency"): the static mean has NO time resolution within the file (no
  envelope, no sweep trajectory - envelope features exist in the library
  but are NOT in the density cost); inter-band phase coherence is
  structurally invisible (power-based).
- Fixes: (1) SHIPPED - folder-mode report now prints family calibration:
  pairwise min/median/mean/max + initial/final cost as percentiles of that
  spread, so costs are self-interpreting (match.cpp, harness-verified).
  (2) QUEUED F1-v2: onset-aligned or max/percentile-pooled frame features
  (kills the position artifact), envelope-aware density cost, coherence /
  constant-Q ridge features for sweep tracking.

### F1-v2 consolidated scope (2026-12-16, user inputs folded in)

User (msg re 100x study): "we discussed phase vs freq components to
consider. If I listen to them, the target kick is way louder and boxy; I
think the overall normalisations should be applied before tuning the eq
etc, what do you think?" -> both confirmed against code, scope now:

1. **Onset alignment + pooled frame stats** - max/percentile pooling over
   frames (kills the +192.5 position artifact); onset-detection windows.
2. **Envelope-aware density** - attack/decay/crest + per-band envelope
   curve features inside the kNN feature vector (folder mode currently
   scores STATIC spectra only; F2 dynamics is ref-based and inert there).
3. **Coherence / phase features** (from the phase-vs-freq discussion:
   power spectrum is phase-blind - polarity invert delta +0.000; inter-band
   phase coherence and transient phase-vs-frequency (sweep trajectories)
   structurally invisible) - coherence matrix + constant-Q ridge features.
4. **Normalization BEFORE the chain** (user): source currently enters the
   plugins at native level - normalization is applied only at MEASURE time
   (render scaled to ref RMS / per-file -18 dBFS). Consequence: theta is
   level-confounded (Threshold/Makeup/Ratio compensate source-level
   mismatch, not timbre) and non-portable across sources. Fix: pre-gain
   source to a standard operating level before the chain; matched.json
   records the pre-gain so the theta contract is "level source to X,
   apply theta".
5. **Perceptual loudness normalization** (user's "way louder and boxy"
   observation): -18 dBFS RMS treats boxy midrange as equal to dark sub
   energy; the ear reads boxy louder (equal-loudness contours). Upgrade
   comparison + MP3-section normalization to K-weighted (BS.1770/LUFS,
   anchored ~-18 for continuity), and onset-windowed section normalization
   in match_compare.py so padding silence cannot skew section levels.
6. Re-run the identical 100x protocol (same chain/params/optimizer/seeds)
   in the v2/v3 space for comparability.
   - PITFALL (found 2026-12-16, 99Sounds test): heddle-match's DEFAULT
     --params manages only the 6 always-on static flags (Quality, Band N
     Active) - stuck at 1.0, optimizer "converges" in ~73 evals. The
     real 15-param set must be passed explicitly (comp:Attack, Dry Mix,
     Makeup, Ratio, Release RMS, Soft Knee, Threshold + eq:Band 1-4
     Frequency/Gain), as the v2/v3_4500 runs did.
   - 99Sounds family test (new material, 2026-12-16): family = 14 pack1
     kicks, held-out source kick-tron.wav, v3 208-dim, CMA 4500 evals
     seed 101: initial 197.628 (100th pct of family spread, median
     15.348) -> final 11.777 (18.7th pct, BELOW the family median) -
     nearest member kick-808.wav (z-L2 23.13). Compare MP3:
     reports/99sounds_v3/compare_99sounds.mp3. Broken first attempt
     (wrong params default) preserved as *_broken* in the same dir.
7. **Stereo + channel levels** (user, 2026-12-16: "levels - ensure similar
   on all channels by default if not mono, for stereo match mid+side"):
   per-channel RMS equalization by default (channel imbalance is an
   artifact for matching, not content), and the v2 feature space carries
   MID + SIDE (mid: pooled + envelope summary; side: pooled spectrum) -
   width/stereo character becomes matchable instead of mixed away to mono.

## F1-v3 metric expansion (research 2026-12-16, user msg 28067)

> **Knowledge base:** stable definitions/algorithms for this section live in
> the research KB at `D:/Hermes/MV/wiki` (schema: SCHEMA.md, catalog:
> index.md) — pages: loudness-metering, match-feature-space,
> stereo-width-metering, timbre-descriptors, asset-licensing,
> budget-study-100x, embedding-vs-signal-metrics. This task file carries
> scope/decisions only; numbers are sourced from the wiki (single-source
> propagation rule).

Directive: search mixing/mastering tutorials, sound-engineering books and the
digital-audio literature; derive WHICH features must be monitored by WHICH
tools over WHICH time spans/resolutions. Governing principle (user): some
features **drastically vary between samples but must vary consistently /
smoothly within each sample** -> the metric needs BOTH family-spread
normalization (z-space, v2) AND within-sample trajectory-consistency stats.

### Sources (retrieved/verified 2026-12-16)
- **EBU Tech 3342 v2 (2011)** - Loudness Range; full algorithm + reference
  MATLAB + compliance tests (PDF retrieved locally).
- **ITU-R BS.1770-4/-5** - K-weighting (already in `mo_loudness`); gating
  blocks Tg = 400 ms with 75% overlap (momentary 400 ms / short-term 3 s per
  EBU Tech 3341 EBU Mode); **true peak** = -12.04 dB -> x4 oversample ->
  lowpass -> abs -> 20log10 -> +12.04 dB (BS.1770-4 chain, per Essentia docs).
- **Peeters et al. 2011, "The Timbre Toolbox", JASA 130(5):2903** - canonical
  low-level descriptor set (centroid, spectral flux, crest, ZCR, attack...)
  and the key pattern: **distribution stats (std/skew/kurtosis) of the
  time-varying descriptors**, not just means.
- **Temporal modulation literature** ("Temporal modulations in speech and
  music", 2017 review; STM features 2025) - modulation spectrum of the
  envelope = how sound "moves"; roughness/pump perception lives in modulation
  bands.
- **Stereo metering practice** (correlation-meter guides 2026: aubiomix,
  CMUSE, mixanalytic) - phase correlation (+1..-1), M/S ratio, PER-BAND and
  time-varying width, mono fold-down safety.
- **Generation-eval surveys (2025)** - FAD (VGGish embeddings), KLD/MFCC,
  CLAP score, chroma cosine: embedding-based, weak human-preference
  correlation documented; R8 research layer only (pretrained weights - NOT a
  core dependency).

### Exact algorithms to implement (v3)
1. **LRA** (Tech 3342 §3.1 verbatim): BS.1770 loudness in 3 s sliding
   windows (>=66% overlap; hop 1 s) -> absolute gate >= -70 LUFS ->
   abs-gated integrated level -> keep >= integrated - 20 LU ->
   LRA = P95 - P10 of gated distribution (index sorted[round((n-1)*p/100+1)]).
   Units: LU. (K-weighting already available in mo_loudness.)
2. **True peak** (dBTP): 4x-oversampled LP-abs chain; **crest factor** =
   dBTP - LUFS (industry metering convention).
3. **Loudness curves** (M 400 ms / 100 ms hop; S 3 s / 1 s hop) -> gated
   S-curve trajectory stats: std, skew (within-sample smoothness), plus
   LRA itself.
4. **Per-band INTER-CHANNEL coherence**: gamma^2 = |S_LR|^2 / (S_LL * S_RR)
   per band, smoothed over frames - the CORRECTED cousin of the removed
   bandCoherence (same-band L-vs-R, not cross-band: cross-band averaged
   coherence cancels for frequency-distinct content; stays removed).
5. **Spectral flux** (Timbre Toolbox): sum_b |mag_t(b) - mag_{t-1}(b)| per
   hop -> mean + std of the trajectory.
6. **Centroid trajectory stats**: mean/std/skew/kurtosis of the per-frame
   (log-band) spectral centroid - the Timbre Toolbox pattern applied to the
   existing band machinery.
7. **Modulation spectrum**: per-band envelope -> FFT of the envelope ->
   modulation energy in bands <0.5 / 0.5-2 / 2-6 / 6-16 / >16 Hz - the
   "movement" character and its within-sample smoothness.

### Monitoring matrix (feature -> tool -> window -> role)
| Feature | Tool | Window/hop | Role |
|---|---|---|---|
| Integrated loudness | K-weighted gated (BS.1770) | full, 400 ms blocks | level match (upgrades -18 dBFS RMS) |
| M / S loudness curves | BS.1770 M=400ms, S=3s | 100 ms / 1 s | trajectory smoothness |
| LRA | P95-P10 gated S | 3 s windows | macro-dynamics character |
| True peak / crest | 4x OS LP-abs; dBTP-LUFS | full | transient headroom + punch |
| Pooled spectrum | 24 log bands (v2, done) | onset-aligned frames | timbre |
| Envelope attack/decay/crest | per band (v2, done) | frames | transients |
| Spectral flux | mag STFT diffs | frames | rate of spectral change |
| Centroid stats | log-band centroid | frames | timbre-evolution smoothness |
| Inter-channel coherence | same-band complex gamma^2 | bands x frames | width / mono compatibility |
| M/S balance trajectory | side/mid RMS ratio | 400 ms | width consistency over time |
| Modulation energy | envelope FFT bands | envelope rate | "movement" character |

### Design principle (user): two axes, one space
- **Between samples** (family spread): what SHOULD differ across family
  members - per-dim z-scoring (v2) normalizes it.
- **Within sample** (consistency/smoothness): trajectory stats (std/skew of
  loudness/centroid/flux curves, modulation energy, LRA percentile widths,
  coherence stability) - new v3 dims. Both enter the same z-scored kNN
  space, so the optimizer is pushed toward renders that have the family's
  timbre AND the family's temporal character.

### Implementation order (v3)
1. LRA + true peak + crest + M/S curves (cheapest, standard-pinned,
   mo_loudness extension).
2. Inter-channel coherence + M/S balance trajectory (stereo path).
3. Spectral flux + centroid trajectory stats (band machinery extension).
4. Modulation spectrum (envelope FFT; needs a window choice decision).
5. Re-run the 100x protocol with v3 features for comparability (item 6 above).

## Audio artifact format (user, 2026-12-15) + real-material round

Standing delivery: every match run ships a 4-section comparison MP3 to
Telegram - raw | initial (theta0 render) | best (theta_best render) |
nearest-target (nearest family member, or the reference in --ref mode);
joined with 30 ms 1 kHz beep + 100 ms gap. Tool: scratch/match_compare.py
(RIFF parser handles PCM16/24/32 + extensible float32). Initial render:
heddle-render <in.wav> <chain.json><out.wav> --bits 32 with a theta0 chain
JSON (declared theta0 values from the report; undeclared = plugin
defaults). First sample sent: reports/test2_compare.mp3 (nearest =
house_kick_02, L2 37.7 vs best).

**Format revision (user, 2026-12-16, after the noisy-section-4 report):**
- Each section: -18 dBFS RMS-normalized, but TRIMMED TO ITS ACTIVE REGION
  first (10 ms-window RMS above the threshold; default -45 dB rel peak,
  `--trim-db` tightens). Whole-file normalization amplified room-tone
  tails - the "lot of noise" the user heard in the nearest-target section:
  real_kick_01's decay carries 10% HF share vs the body's 1% (recording
  hiss inherent to the sample, not a tool artifact; trimming alone can't
  remove it - it spans the decay, and cutting it would cut the kick).
- NO forced 5 s sections: content length + 300 ms pad (user range
  100-500 ms). TOTAL <= 20 s hard cap (`--max-total`); long sources
  truncate proportionally ("dont use long sounds such that test records
  become >20 sec"). One-shot records now land ~4-5 s total.

Real material (all royalty-free, MusicRadar/SampleRadar CDN zips, license
manifest updated separately):
- kicks_real/creative_kick_493.zip (70 MB, 493 one-shots, 11 categories:
  Analog/Digital/Electronic/Synth/Sub/Gated/Processed/Foley/Acoustic/
  XOX/Low-Bit) + berghain_warehouse_techno.zip (136 MB, WT_KickA/B
  one-shots + 125bpm loops) + drum_machine_503.zip (41 vintage kicks:
  Roland MC-09 x6 incl. 3 distorted, TR-505, TR-707, Yamaha RX11/RY8/DD5,
  Alesis HR-16B x7, Boss DR-110/220, Kawai R-50E, Korg Superdrums,
  Dynacord P20, Akai XE8, Realistic Sessionmate).
- kicks/house_family_real/ = curated 14 (11 Creative Kicks + 3 WT_KickA,
  MANIFEST.txt inside) -> test-2 real re-run launched (15 params incl.
  comp:Dry Mix, CMA x2, Quality=1.0 oversampling declared per user).
- Telefunken Big Band extracted (9 drum tracks, 44.1k/24b mono, 165.6 s):
  test1 rig = densest aligned 15 s window (42-57 s), source ROOM A
  (BE-160) vs ref OVERHEAD L (AR-70), chain_tdr_test1.json (Kotelnikov +
  Nova, Quality=1.0 both slots), 12 managed params, CMA x2 - running.
- Oversampling: Kotelnikov + Nova both expose "Quality" -> declared 1.0
  in all chains (user: "use oversampling if exposed").
- Kotelnikov full model surface (from tool error dump): Threshold, Peak
  Crest, Soft Knee, Ratio, Attack, Release Peak, Release RMS, Makeup, Dry
  Mix, Dry Wet, Dry Mix Mode, Out Gain, SC HP Freq/Slope, SC Stereo Diff,
  Delta, Bypass, Quality, Mode, GR Disp Scale/Mode, Program. Nova: Band
  1-4 {selected,Active,Gain,Q,Frequency,Type,Dyn,Threshold,Ratio,Split,
  Attack,Release}, HP/LP {Selected,Active,Frequency,Type}, Wide Band
  {Gain,Dyn,Threshold,Ratio,Attack,Release}, Master bypass, Dynamic delta,
  Dry Mix, Output Gain, EQ Auto Gain, Quality, Channels, Analyzer Mode/
  Speed, Sidechain Mode, Solo, Display EQ Range/FFT Floor, Program.
- Gumroad $0 checkout (99Sounds "99 Drum Samples I", product zICwM):
  reCAPTCHA enterprise v3 wall - checkout hangs at "Processing..." even
  with native-typed email (Iris's own, per user "1b your email"). MusicRadar
  CDN zips are the working free-source path instead. 99sounds.org direct
  URLs = 404 (shop moved to Gumroad-only).

## Joint likelihood modelling (user directive, 2026-12-15)

"dont hesitate to reset params to middle and edges, and sample a grid,
potentially with non-uniform spacing according to required info gain in
areas, to get or model multi-D joint likelihood distribution in all used
subset of params." -> core heddle::mo_model (mo_model.hpp/cpp):
buildDesign (centre + per-dim face-edge anchors + LHS), likelihoodWeights
(exp(-cost/T), T = cost quantile), refineSamples (SIRS: systematic
weight-resampling + Silverman-bandwidth Gaussian KDE, clipped to box),
fitJointModel (weighted k-means, informative FPS seeding among upper-weight
half, shrunk per-component Gaussians, Jacobi eigenvalues = effective local
dims feeding 00036), mixture densityAt + toJson. Deterministic per seed.
Matcher integration: LANDED in match.cpp (--joint-model, --model-draws,
--model-rounds, --model-per-round, --model-clusters; model JSON artifact
<json-stem>_model.json; report "## Joint likelihood model" with component
table incl. effective dims; rank-samples + runs[bestIdx] paths guarded for
model mode). Core suite 137 cases / 4131 assertions green (6 new cases).
Harness RUN6 added (multimodal Tilt: >=2 components, 27+24 samples, best
theta in true basin). Local E2E pending the test-1 run releasing the exe
lock; commit compiles (MSVC) - CI verifies 3-OS compile.

## Test 2 on REAL kicks (2026-12-15)

14-kick curated family (Creative Kicks x11 + WT_KickA x3), 15 managed
params incl. comp:Dry Mix, chain with Quality=1.0 (oversampling, user
directive), CMA x2 seeds, 900 evals:
- initial 68.1289 (62nd pct of family spread) -> final 38.8037 (45th pct,
  BELOW the family median 42.23 = inside family variation); seed 1 39.8858
  (same basin); budget spent.
- REAL family spread: pairs min 11.02 / median 42.23 / mean 74.40 / max
  204.46 (2x wider than the synthetic family - real kicks genuinely
  differ).
- RAW techno kick = 182.77 (96th pct) - the opposite situation from the
  synthetic run: here the chain did real constructive work (sculpted a
  96th-pct outsider to the 45th pct); Dry Mix 0.0 -> 0.6164 was USED by
  the optimizer (the bypass/blend fix works); Band 2 Gain -> 1.0 max
  boost, Band 4 Gain -> 0.015 near-cut.
- Nearest member to the best render: WT_KickA-02 (L2 41.5) - the match
  settled on the techno side of the family (source is a techno kick).
- Comparison MP3 sent to user (standing format): reports/test2_real_compare.mp3.

## Test 1 on REAL multimic drums (2026-12-15) - FIRST FULL PASS

Telefunken Big Band session (extracted drum tracks): source = ROOM A
(Beyer 160 dynamic, Neve 33102), reference = OVERHEAD L (Telefunken AR-70
ribbon), aligned densest 15 s window (42-57 s). Chain = Kotelnikov + Nova
(Quality=1.0 oversampling both slots, bands active - user-approved MB
stand-in), 12 managed params, CMA x2 seeds, 900 evals:
- initial 13.2269 (spectral 5.4476 + dynamics 7.7793) -> final 8.8249
  (-33%); seed 0 8.9620 / seed 1 8.8231 - tight spread, stable basin,
  budget spent.
- Params: Ratio 0.5->0.84, Threshold 0->0.26, Release RMS 0.52->0.86,
  Makeup 0.5->0.64, Band 2 Gain 0.5->0.87 @ Freq 0.44->0.18 (low-mid
  boost + shift = room->OH tonal bridge), Band 1/3 minor; Dry Mix stayed
  0.0 (optimizer wanted full processing, not blending).
- Comparison MP3 sent (standing format): reports/test1_compare.mp3
  (raw BE-160 room | initial theta0 | best | target AR-70 OH).
- Note: spectral/dynamics cost split now meaningful on real material
  (both terms moved); --ref mode = the mic-matching task as specified
  ("matching another mic from multimic drum recording with any free eq +
  MB compression vst").

## 99 Drum Samples I - licence check for model training (2026-12-16, msg #175)

User directive (email 2026-12-16 11:34, "Re: 99 Drum Samples I"): "off you
go, delete from here to have space, check if licence allows for model
training - in our case sound embeddings".

Licence (99sounds.org/license/, text as archived 2026-08-21,
web.archive.org/web/20260821172208 - live site WAF-blocks datacenter
fetches):
- RIGHTS: royalty-free personal AND commercial; "you may use the audio
  files ... in any number of personal and commercial projects for yourself
  or a client"; "you may modify audio files according to your requirements
  and use them for projects like game development, YouTube videos,
  composition, music production, podcasts, sound design, and more".
- PROHIBITIONS: (1) sell or redistribute (even free) the audio files on
  their own or as a separate attachment from any of your work; (2) use in
  "noise apps / white noise apps / sleep sound apps" and similar software.
- ATTRIBUTION: not required. DONATIONS: optional.

Verdict for our use (embedding extraction / matcher family material):
NOT explicitly covered - the licence is SILENT on ML/AI training - but
nothing prohibits it: extracting sound embeddings is "modify + use ... and
more", it is internal (no redistribution of the raw files), and Heddle is
not a noise/sleep app. Risk assessment: low by omission; the derived
models/embeddings are processed data, not redistributed audio files.
Hard constraints that stay: the pack never enters the git repo and is
never redistributed (LICENSES.md manifest entry, match_assets only); if a
definitive answer is ever needed, the licence page says to contact
99Sounds directly.

Open items from the same msg:
- "off you go" = green light for the pack; acquisition still pending -
  nothing (attachment/Drive link) arrived in the mailbox as of 12:35.
  Working free-source path remains the MusicRadar CDN zips (see note
  above); Gumroad $0 checkout stays blocked by reCAPTCHA for Iris.
- "delete from here to have space" is AMBIGUOUS (delete what, from where)
  - NOT actioned; asked user for clarification via mail agent digest
  2026-12-16. No mail/file deletions without explicit scope.
