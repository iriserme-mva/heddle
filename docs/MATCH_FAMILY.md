# The match family — unified architecture (00033 / 00034 / 00035 / 00036)

> Last verified against: **0.1.43** (2026-12-15, integration doc).
> Status: BUILD IN PROGRESS — foundation F1+F2+F3(v0) and 00035 (match +
> folder + explore) BUILT and E2E-proven (2026-12-15, harness ALL PASS
> 16 assertions); remaining: live capture (00033 fold-in), 00034 morph,
> 00036 islands, 00037 hum. See tasks/00035 progress sections.

## Thesis

Four designs, one substrate. Every task reduces to the same three layers:
a **pure analysis/fitting core** (core/, unit-testable on synthetic
signals), an **iteration engine** (offline render loop and/or live ring
capture), and a **surface** (what the human touches: CLI, morph faders,
macro axes). The tasks differ only in which layers they add and what the
surface does.

## Shared substrate

### Foundation (core/ — pure C++, no plugins, unit-tested)
- **F1 Analysis**: log-band spectra, per-band short-term envelopes,
  gain-vs-level profiles, level normalization, distances.
  Consumers: 00033 (correction curve), 00034-M3 (linearity measurement),
  00035 (both cost halves), 00036 (genre features + validity test).
- **F2 Fitting**: correction curve → parametric band fit (Pro-Q3 surface);
  N-position target-spectrum fitting (the linearizer).
  Consumers: 00033, 00034-M4, 00035-O3 (refinement), 00036 (axis
  calibration) — **00034-M4 and 00036's fitter are the same code**.
- **F3 Density/validity**: corpus → feature model (kNN/Mahalanobis),
  accept/reject test, cloud statistics (ranges/hulls/masks).
  Consumers: 00036 (sampler, masks, R4 projection), 00035 (optional
  sanity gates).
- **F4 Dimensionality**: whitened PCA (invertible), local-dim estimation,
  optional UMAP diagnostic (no native inverse — kNN/quadratic fallback).
  Consumers: 00036 (islands→axes), 00034-M4 (optional).

### Engines (host/)
- **E1 Offline render loop** (00035-O2): config θ injection →
  heddle-render/JUCE pass → WAV measurement → cost. The optimizer's
  muscle; also the sampler's engine (00036) and the linearizer's batch
  runner (00034-M4). CLI: `heddle-match`.
- **E2 Live capture** (00033-P1): ring-tap windows (dry/wet). Only the
  live tasks need it — offline tasks read files.
- **E3 Per-block position engine + host trim** (00034-M2): position-driven
  per-block waypoint push (the curve machinery's shape) + ring-output
  RMS trim (constant volume, plugin-agnostic). **One implementation, two
  surfaces**: morph faders (00034) and macro axes (00036).
- **E4 Input constraint** (00036-R4): OSC-entry projection/clipping to
  the island cluster's valid coords (min: robust per-axis clamp; proper:
  nearest-point projection onto the persisted cloud/hull). Safe by
  construction; dissolves the tough-control problem at the input level.

### Persistence + control plane
- One sidecar family under `configs\host\`: values (existing), morph
  states, match results (θ + residual report), manifold (axes + clouds +
  masks + island ids).
- One OSC namespace revision: `/match/*` (00033), `/morph/*` (00034),
  `/macro/*` + island select (00036).

## What changes after integration

- **00033 collapses to a thin delta**: F1+F2 (foundation) + E2 (capture)
  + a one-shot fit-and-apply. No optimizer, no iteration — its live
  closed loop is bounded by performance reality anyway. Build it LAST or
  fold its capture into 00034's era.
- **00034-M4 is not extra work**: the N-position fitter is F2, shared
  with 00035-O3 and 00036 calibration.
- **00035 becomes the family's backbone**: E1 serves the sampler (00036)
  and the linearizer (00034-M4) too — build it second and the other two
  get half their machinery for free.
- **00036 is the heaviest consumer**: sampler (E1+F3), islands (F3+F4),
  surfaces (E3+E4). It is the family's finale, not its foundation.
- **No ML anywhere in v1**: deterministic math only (the "model" is
  spectral/profile fitting + density). Keeps the repo's test culture and
  the repo's honesty rules intact. UMAP stays a diagnostic.

## Build order (proposed)

1. **Foundation F1+F2** (analysis + fitting, core/, tests on synthetic
   signals) — 00035-O1 ∪ 00033-P2 ∪ 00036-X1-features, built once.
2. **00035** (E1 + F3-lite + optimizer + CLI) — first consumer, first
   visible value: offline spectrum+dynamics match, params + rendered WAV.
3. **00034 M1–M3** (morph capture, E3 engine + trim, linearity
   verification via E2/F1) — the performable surface.
4. **00036** (sampler on E1, islands F3/F4, macro surface E3/E4,
   persistence) — the producer surface.
5. **00033** (E2 capture + one-shot F2 apply) — thin delta, last.
   Optional: 00034-M4 (F2 batch linearization) whenever wanted.

## Risk register (family-wide, honest)

- Feature-space validity is a PROXY for perceptual validity (spectra +
  envelopes miss saturation/stereo/transient character).
- **Static-mean spectrum POSITION ARTIFACT (measured 2026-12-15, 00035
  calibration section)**: a 25 ms delay of the same kick reads 11x the
  family spread (click at Hann edge ~-40 dB vs full window weight after
  the shift); time-reversal +211. F1-v2 must pool across frames
  (max/percentile) or onset-align before envelope/coherence features are
  trusted. Density cost v0 is spectrum-only; folder-mode reports now print
  family-spread calibration (pairwise min/median/mean/max + initial/final
  cost percentiles) so costs are self-interpreting.
- Manifolds are explored only near seeds; far travel = unproven validity.
- Coordinate descent: no global-optimum guarantee; convergence + residual
  are reported, not promised.
- UMAP inverse (if ever used) is kNN/quadratic — locally smooth only.
- Trim lags the morph/smoothing window (~300 ms) by design.
- Offline batches are hours-to-overnight (sampler especially) — not
  interactive; plan compute accordingly.
- Categorical params (band shapes, enable) never interpolate; states and
  manifold samples must share topology per island.

## Family-level open questions

1. Build order confirmed (foundation → 00035 → 00034 → 00036 → 00033)?
2. Genre corpus for 00036-X1: which tracks, how many per genre —
   collect now (it gates the sampler's quality) or later?
3. Seeds for the manifold: existing presets / 00034 morph states /
   factory — which library defines "good" for your bass?
4. Does 00033 stay a task at all, or dissolve into "00035 core + live
   capture" as a 00035 feature?

## Revision R1 (user, 2026-12-15): the MO module + MCP as an exposure layer

**Naming**: the family productizes as the **MO module** (Mapping &
Optimisation) — part of Heddle itself, not external tooling. MO = the
foundation (F1–F4) + engines (E1–E4) + the persistence family, unified
under one module boundary (`core/include/heddle/mo/` for the pure parts,
host-side glue for the engines).

**Exposure layers** (the surface list grows): every MO capability is
exposed on the **OSC protocol first** (the stable internal API — one
command namespace: /match/*, /morph/*, /macro/*, queries), and every
OSC capability MAY be re-exposed through additional clients:
- TouchOSC / HeddleControl (human, existing pattern),
- `heddle-match` CLI (offline batch, human/CI),
- **`heddle-mcp` (AI agents — NEW)**: a standalone MCP server, sibling to
  the control/rack/loader components (same registry-based host discovery,
  same OSC client role). Its tools are thin bridges: tool schema → OSC
  packet → host; results (residuals, stats, log lines) back as tool
  results. Stdio-local by default; file access confined to Heddle home +
  explicitly passed paths; tools scoped per host/chain.
- rack/host UI (later).

**Why MCP fits this family**: the matching/optimization loops are exactly
what an agent supervises well — call match → read the residual (the
agent's instrument reading) → adjust weights/budget → re-call → render →
report. With MO inside Heddle and OSC as the internal API, an MCP client
becomes a first-class operator of the studio chain: "match this take to
that reference, dynamics-weighted, and render it" becomes an executable,
verifiable instruction — for any MCP client, including the assistant.

**Tool surface sketch (v1)**:
- Discovery: list hosts (registry), slots, param surfaces.
- Ops: match(source, ref, chain, weights, iters) → params + residual +
  rendered WAV; capture_state(name); morph_set(position); macro_set(
  island, axis, value); valid_region(island, axis-pair) → mask;
  islands() → ids/labels/dims.
- Feedback: residual reports, sample-cloud stats, host log tail (the same
  probes that settled the Pro-Q3 saga: ctrl:, dispRelay=, relay=).

**Build-order note**: unchanged — MO foundation → 00035 → 00034 → 00036 →
00033 — with one addition: the OSC namespace is designed as MO's stable
internal API from day one (it already was per-task), so **heddle-mcp is
nearly free after the first MO feature ships**: schema-to-OSC bridging,
no new machinery. An `heddle-mcp` task doc gets created when the first
MO feature (foundation + 00035) is under construction.

**New family open question** (5): MCP client preference — Claude-family
desktop/agent runtimes speak MCP natively; the server should be transport-
agnostic (stdio default, SSE/HTTP optional) so any client (including a
headless Hermes profile) can attach.

## Revision R2 (user, 2026-12-15): MCP hosting moves INTO HeddleControl

Decision: the MCP server's starting and dispatching are built into the
**control** component - no standalone heddle-mcp product binary. R1's
"standalone sibling" is superseded; the shape becomes:

- **Dispatch = shared library code**: tool schema -> OSC packet -> result
  collection. Lives with the MO module (core/ or a small shared lib), not
  in any one binary - reusable by every transport.
- **Listener = control's localhost HTTP/SSE thread**: started/stopped by
  a persisted settings toggle; bound 127.0.0.1 only; scope token per
  session; file access confined to Heddle home + explicit paths.
  Transport caveat (honest): a VST3 inside a DAW cannot be stdio-launched
  by an MCP client (the DAW loads it; no pipes exist) - HTTP/SSE is the
  only transport that works in-plugin. Clients that require stdio attach
  through an OPTIONAL ~100-line shim process (pure transport bridge,
  stdio <-> localhost HTTP) - a shim, not a second server.
- **The plumbing already exists in control**: registry-based host
  discovery (the repopulate path - "list hosts" is free), OSC forwarding
  (tool ops are sends), and /reply/* collection (hosts already answer -
  the 0.1.36 control.log proved the reply path). The MCP layer is schema
  + listener + mapping onto those, nothing more.
- **Lifecycle**: the listener lives with the control instance - DAW open
  = agent surface alive; DAW closed = surface gone. That is correct
  scoping for a studio rig (the chain only exists while the DAW runs).
- **The named trade-off**: a listener/dispatch bug now crashes the DAW
  process instead of a sidecar. Mitigations: minimal listener thread,
  parsing strictly in the tested shared library, kill-switch toggle,
  127.0.0.1-only bind. User chose integration over isolation (2026-12-15)
  - recorded, not relitigated.
- Open question 5 (transport) resolved accordingly: stdio via shim,
  HTTP/SSE native in control; the shared dispatch library is
  transport-agnostic either way.

## Revision R3 (user, 2026-12-15): MCP DEFERRED - offline exploration is the main use

User's re-frame: the family will be mostly used for OFFLINE EXPLORATORY
work - trying different plugin setups. Consequences, decided:

- **MCP hosting (R1/R2) is deferred indefinitely**, not cancelled: the
  OSC-first API keeps it cheap IF a live agent-operations need ever
  appears (the R2 design stands as the recorded plan; the control-side
  listener task simply never gets scheduled).
- **The CLI is the agent surface for offline work**: an agent (any MCP
  client, shell-capable assistant, or script) drives `heddle-match`
  directly - files in, files out, residuals in the report. No MCP server
  required for agentic offline exploration; the shell IS the protocol.
- **00035 gains an explicit EXPLORATION mode** (beyond single-reference
  matching): batch-generate chain/parameter VARIANTS (different plugin
  choices, different fits, different budgets), render the same source
  through each via E1, rank by feature distance to the target(s), and
  save the top candidates (params + rendered WAVs + a ranked report).
  The render loop makes each variant one pass - exploration is cheap by
  construction. This is the user's stated main use case; it becomes the
  CLI's first-class mode (`heddle-match --explore ...`).
- Build order consequence: foundation F1+F2 -> **00035 (E1 + optimizer +
  CLI incl. exploration mode)** -> 00034 -> 00036 -> 00033. The MCP
  bridge is off the critical path entirely.

## Revision R4 (user, 2026-12-15): the fifth surface - hum-to-sound (00037)

The family grows a creative capstone: tasks/00037_hum_to_sound.md - the
producer hums a gesture; the system proposes control params (axis
positions via calibrated character trajectories, generated curves in the
native time-series format, island selection via the density model). Key
design truths recorded there: a hum is NOT a literal spectral target
(voice formants, no sub) - it is intent carried in normalized features
and contour; the contract is system-proposes / producer-disposes; every
proposal is bounded by E4 validity + trim; "online" = the interactive
seconds-loop, not sample-by-sample. Only genuinely new algorithm: a
YIN-class pitch/contour tracker in core/. Build order: rides AFTER the
foundation and is most useful once 00036's manifold + calibrated axes
exist (mappings 1 and 3 need them); mapping 2 (contour -> curves) can
land earlier since it only needs F1 + the curve format. Surface count
is now five: TouchOSC/control, CLI, (deferred MCP), rack/host UI, and
the hum gesture.

## Revision R5 (user, 2026-12-15): the primitive - directions of the allowed space

User's simplification, adopted as the family's canonical control model:

**"My mapping should just be directions of the allowed space of params."**

The primitive triple:
- **V = the allowed space**: the genre-valid region of parameter space
  (the valid sample cloud's support - F3's density/hull artifacts).
- **{v_i} = direction basis**: K vectors IN PARAMETER SPACE spanning V's
  local geometry - whitened PCA directions of the valid cloud (whitening
  = the perceptual-equal-travel constraint; level-neutral by the
  RMS-normalized features).
- **P_V = projection onto V**: the R4 "proper" tier (nearest-point onto
  the cloud/hull) - the constraint that keeps every command valid.

Control becomes one equation: **theta = P_V(theta_0 + sum_i z_i * v_i)**
- the producer's knobs are the z_i (travel along named directions);
- the hum (00037) emits z-trajectories (direction weights over time);
- a morph (00034) is the special case: the direction from state A to
  state B, travelled with the linear/dB-space interpolation and trim;
- E4 input clipping is P_V at the OSC entry.

What this KILLS (machinery no longer needed):
- The embedding-coordinate control values and the UMAP/PCA INVERSE map
  (kNN/quadratic inversion) - z is now physical: travel along v_i in
  parameter space. R2's "coords are the params" becomes "coords are
  DISTANCES ALONG DIRECTIONS".
- UMAP demoted to pure diagnostic (curvature report); for control,
  curvature is handled by **local tangent refit**: re-PCA the valid cloud
  around the producer's current position when travel accumulates, so the
  directions stay tangent to the manifold (a moving frame, not a global
  embedding).

What SURVIVES unchanged: whitening (linearity of scale), RMS-normalized
features + host trim (constant volume), the validity cloud/hull (V),
projection at input (E4), the render loop (sampler + verification), and
every limit/risk register entry.

## Revision R6 (user, 2026-12-15): the headline function - folder in, params out

User's product statement, verbatim: "you point to a folder of samples,
and it searched for params that lead to similar to these output sound".
This is THE headline function of the MO module; the family already
contains every piece it needs.

### Formulation
1. **Folder -> sound-family model** (F3): the samples' features
   (F1: band spectra, envelopes, gain-vs-level profiles) become a
   density/likelihood model of the target family.
2. **Search**: find theta maximizing the likelihood of the chain's
   output under that model, constrained to the allowed space V
   (theta = P_V(theta_0 + sum z_i v_i), R5), moving ALONG THE
   DIRECTION BASIS - the search space is the K-dim z-space (the
   producer surface itself), not the raw 10-100-dim theta-space.
   The whitened basis doubles as the optimizer's move set: propose
   d-z, render, evaluate likelihood, keep improvements (the sampler's
   X2 walk mechanics, but guided by likelihood instead of validity
   gating - the sampler and the optimizer are siblings).
3. **Output**: params (sidecar/config the live rack loads directly) +
   rendered preview WAV + residual/likelihood report.

### The key design point: match the FAMILY, not the average
The centroid of a genre folder is not a sound anyone makes - matching
folder-MEAN features would produce a plausible-looking blur. The right
target is "be a plausible MEMBER of the family": likelihood under the
density model (optionally with distance-to-mean reported as a secondary
diagnostic). This is why F3 (density), not F1-distance-to-centroid, is
the search's cost.

### What it subsumes (one engine, three target kinds)
- Single reference file (00035): folder-of-one = point mass + profile
  distances; the O3 optimizer is this search with a point target.
- Folder/distribution (this revision): likelihood under the family model.
- Gesture (00037): target = z-trajectory from the hum; same basis, same
  projection, no likelihood needed (the gesture IS the intent).

### CLI shape (extends 00035's)
`heddle-match --folder refs/ --source in.wav --chain chain.json
[--island N] [--iters N] [--starts M] --out matched.wav
--params matched.json --report report.md`
(--ref r.wav remains the single-target shorthand.)

### Init and multi-start (honesty)
Likelihood search is LOCAL: which basin it lands in depends on init.
Multi-start across curated seeds (existing presets, 00034 morph states,
factory sounds - the sampler's X2 seed provenance feeds this) and across
islands; best likelihood wins; the report states the start points and
the spread, never implying a global optimum.

### Limits (unchanged in kind)
- Likelihood under F1-features is a PROXY for perceptual plausibility.
- Folder quality gates everything: a garbage corpus yields
  plausible-sounding garbage (the density model is only as good as its
  samples); the report should include corpus stats (count, spread).
- Renders cost time: each likelihood evaluation = one E1 pass (batch,
  hours-scale for thorough searches; the sampler's overnight budget
  covers it).

## Decisions R7 (user, 2026-12-15 17:2x): GO - "All good for me! Run with it!"

Every recommended default confirmed in one pass:
1. Build order CONFIRMED; foundation build STARTED (F1+F2 in core/,
   namespace `heddle::mo`, pure C++ + tests).
2. 00033 FOLDED into 00035 - it becomes "offline match + live capture
   mode", not a separate task (00033 doc stays as the design record).
3. 00035 defaults CONFIRMED: different-take/statistical matching;
   equal spectral/dynamics weights (CLI-tunable); no dithering; fixed
   Pro-MB bands in v1 (band-count variants only in --explore mode).
4. 00034 defaults CONFIRMED: exactly 3 states (engine generalizes to
   N later); faders first, x/y pad later; managed set auto-detected.
5. 00036 seeds CONFIRMED: mix - the user's presets PRIMARY (they carry
   the taste), plus factory sounds and morph states; provenance recorded.
6. 00037 defaults CONFIRMED: file-based hum capture first; bass mapping
   first; one mapping rule per axis direction (user-tunable constants).
7. Licensing/harness: develop + CI against JUCE-made plugins on the dev
   box; the user's machine is the Pro-Q3/Pro-MB verification target
   (commercial demos unsuitable for unattended batches - nag dialogs).
8. "Consolas" RTF title leak: fix in the next MSI.
9. STILL OPEN (user's call, gates X1/sampler only): the genre corpus -
   which genre, where the tracks come from.
10. 0.1.43 field verification (idle CPU-STATS) still pending on the
    user's machine - orthogonal to the family build.

## Progress (2026-12-15): foundation BUILT + first consumer PROVEN

- F1+F2 landed in core (heddle::mo, commit b4fcdce): analysis (log-band
  spectra, envelopes, gain-vs-level profiles, distances, radix-2 FFT)
  + fitting (greedy monotone bell-chain fitter, deterministic compass
  optimizer). Suite 84->107 cases / 3150->3381 assertions, green.
  First bug (bin-count divided twice -> 24 dB tilt on white noise) was
  caught by the flatness test before anything consumed it.
- heddle-match v0 (00035 O2/O3/CLI) built + E2E-proven on this box:
  recovers a known Tilt=0.55 from two different starts (35/31 evals,
  cost -> 0.0000), outputs matched.wav + matched.json (live-rack
  loadable) + report.md. The test plugin gained Tilt (default = exact
  bypass; CI-safe) - zero commercial plugins needed (R7 licensing).
- Next: F3 density + folder/explore mode (the R6 headline), then the
  live capture mode (folded 00033), then 00034.

## Revision R8 (user, 2026-12-15): RAVE precedent - latent-space knobs for continuous space

User: "If space is continuous it can be knobs in latent space - see artistic
tool RAVE for real time ae based mapping for performances."

Grounding (public literature; research kept domain-neutral per the
2026-12-15 protocol): RAVE (Caillon & Esling, IRCAM, arXiv:2111.05011) -
Realtime Audio Variational autoEncoder: 128-dim latent, two-stage training
(spectral-loss representation learning + adversarial fine-tuning),
post-training SVD analysis with a fidelity parameter f (f=0.99 -> ~16-24
effective dims on their datasets), 48 kHz at ~20x realtime on CPU. IRCAM
tutorials confirm the performance pattern the user names: latent dims
reduced to ~8 knobs manipulated live in a VST/Max; a full spectrum from
effect (all latents from input audio) to synthesizer (all latents
user-controlled); live-switchable latent projections (PCA/raw/custom).

Three concrete slots for the family:

1. **Increment-2 lab reference architecture (torch AE)**: RAVE is the
   proven precedent for "continuous space -> latent knobs". The lab layer
   (surrogate + AE for space study/mapping) should mirror its proven
   pieces: post-training SVD/fidelity dimensionality selection -
   structurally the SAME criterion as our per-island ~max-local-dim
   whitened PCA (strong external validation of R5/R1) - and
   real-time-capable inference (streaming export) if an online mode is
   ever wanted.
2. **Validity-feature upgrade path (F3)**: learned audio embeddings are
   perceptually grounded where hand-rolled spectra+envelopes are proxies
   (risk register item 1). An AE encoder trained on the genre corpus can
   replace/augment F1 features in the density model and matcher cost.
   Deferred until the corpus exists (open question 9).
3. **Honest positioning (recorded, not relitigated)**: the product knobs
   stay directions in the ALLOWED PARAMETER SPACE (R5) - the sound is
   still produced by the real chain on the producer's material. RAVE-style
   latent knobs are GENERATIVE (decoder output): exploration/ideation,
   not chain processing. Both coexist; R5 remains the product core, the
   latent lab is the research layer. (IRCAM's "full spectrum from effect
   to synthesizer" is the map: our chain mode sits at the effect end with
   real plugins.)

Status: the C++ product-path toolkit landed first (core mo_cma /
mo_sampler / mo_stats + heddle-match --optimizer cma --seeds
--rank-samples); the torch layer remains increment 2 (environment check
2026-12-15: numpy only - torch/scipy/optuna absent; torch install
deferred until the lab task is scheduled).

### R6 addendum (user, 2026-12-15): "any folder of any sounds"

The folder target is NOT a curated genre corpus - ANY sounds work (the
00035 folder-mode spec: formats, per-file heterogeneity, junk
tolerance, small folders, level-invariant density cost). The genre-
corpus open question (R7 #9) gates only 00036's manifold curation,
never folder mode.

### R9 (user, 2026-12-15): creative style matching + lab subspace generation

- **Style-track matching (task 00038)**: "make a track matching my style
  (soundcloud.com/anp_music/mind-palace), or match mine and yours then
  to greatest hist of next year ;)" - a reference track IS a style
  family; folder mode + explore mode are already the mechanism (no new
  core code for the first pass). First reference: Mind Palace by ANP
  (api-v2-resolved, HLS-only transcodes, ffmpeg pull pipeline; stored
  outside the repo, owner-shared for analysis). A future hits collection
  = a style folder through the same pipeline.
- **Lab framing**: "in lab setting - its more close to the task of mic
  matching from drum recordings, or dynamic sample generation in allowed
  subspace with dynamic augmentations such as blending in reverbs" -
  research layer (increment 2, torch): generation inside the R5 allowed
  subspace plus augmentation dimensions (reverb blending etc.); mic
  matching (00035 test 1) stays the bridge to the C++ product path.
- **D3 directive**: "do all sequentially until all done" - the family is
  built in sequence (00035 core done -> 00034 morph -> 00036 manifold ->
  00033 -> 00037/00038 creative surfaces), no parallel context switches.
