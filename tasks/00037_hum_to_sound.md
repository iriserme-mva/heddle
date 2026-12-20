# 00037 — Hum-to-sound: creative proposals from a hummed gesture

Status: **H1 CODE COMPLETE 2026-12-20** - YIN tracker core/ (yin.hpp/
yin.cpp, deterministic, no deps; tests: steady sine within 1%, glide
100->400 monotone <2%, +-3% vibrato tracked, silence -> -1; suite
181/181, 4570 assertions) + scripts/hum_report.py (numpy mirror of the
core algorithm; 16-bit dtype bug fixed same-day; demo verified: 169/169
voiced, median f0 149.9 Hz on a 120->180 Hz glide, rising, clarity 1.00).
REMAINS: real-hum acceptance (needs a user recording). Design discussion
2026-12-15; the family's creative capstone.
Family: docs/MATCH_FAMILY.md (00033/34/35/36 substrate).

## Concept (user's words, paraphrased)

Online (in-session): the producer HUMS a tune/contour, and the system
creatively optimizes the sound toward it - generating good control
params (curves, macro positions, morph paths) the producer then judges,
keeps, or refines.

## The scientific trap (handle first, honestly)

A hum is a VOICE: formant-shaped spectrum, harmonics concentrated
~200 Hz-4 kHz, no sub-bass content, vibrato and phrasing of its own.
Matching the chain's output spectrum to the hum's spectrum LITERALLY is
wrong - it would boost voice-box resonances and gut the sub region. The
hum is not a literal spectral target; it is a **gesture carrying intent**
("bright and aggressive", "warm and round", "rising into the chorus").
Everything below works in normalized/relative space or on contour, never
on absolute hum spectrum.

## Three honest mappings (all reuse the family substrate)

1. **Character trajectory -> axes**: extract relative perceptual features
   from the hum (spectral tilt/brightness centroid, roughness, dynamics
   envelope) as a TRAJECTORY over time; map the trajectory onto the
   island axes via the (already calibrated) feature-space axes of 00036.
   The hum steers the 6-key-direction surface; E4 projection keeps every
   proposed position inside the genre-valid region. Output: macro
   positions + a short feature-trajectory report.
2. **Melodic/rhythmic contour -> curves**: pitch tracking (YIN-class -
   small, deterministic, testable in core/) + envelope extraction from
   the hum -> parametric MOVEMENT curves in Heddle's native time-series
   format (the curve machinery IS the target format). Design choice per
   mapping rule: e.g. contour rise -> brightness axis rise; envelope
   peaks -> morph position taps. Output: generated curve sets - saved as
   morph states/curves like any Heddle automation.
3. **Hum position -> island selection**: where the hum's normalized
   features sit in the genre model (F3 density) picks the nearest island
   / region - "you were gesturing toward the modern-extended family;
   here are its controls positioned at your gesture".

## The loop (contract: system proposes, producer disposes)

- Capture: the hum arrives via DAW input (a recorded take) or the phone
  mic (OSC path) - "online" means the INTERACTIVE loop (seconds), not
  sample-by-sample real-time: capture -> extract (fast, deterministic)
  -> propose -> apply via the existing set path (E3) -> producer A/Bs ->
  keep/refine (refine = hum again, or nudge axes, or "more of that, less
  of this" in a later LLM-assisted phase - the MCP/MO hooks exist but are
  deferred with R3; deterministic mapping is v1).
- Every proposal is bounded: E4 validity projection + trim (constant
  volume) + the curve machinery's sample-safe pushing.
- Proposals persist: accepted curves/positions save like any sidecar
  artifact - the hum is a SEED, the producer's edits own the result.

## What's genuinely new (vs the family substrate)

- Pitch/contour tracker (YIN-class) in core/ - the only new algorithm;
  small, deterministic, unit-testable on synthetic glides.
- Contour->movement mapping rules (design surface; per-instrument
  presets: bass vs guitar vs keys map differently).
- Capture paths: DAW-take file in (trivial) / phone mic via OSC (new but
  small - OSC already carries floats).

## Phasing

- **H1**: capture-in (file path first) + contour extraction (pitch,
  envelope, relative features) + report (what the hum "says").
- **H2**: mapping 1 (character -> axis positions) + H3 mapping 2
  (contour -> generated curves) - each independently useful.
- **H3**: mapping 3 (island selection) - needs 00036's manifold built.
- **H4**: refinement loop polish (A/B tooling, "more/less" nudges).

## Limits (stated up front)

- The hum conveys intent, not measurements - proposals are CREATIVE
  STARTING POINTS; the producer's ears are the final optimizer.
- Voice-ness leaks: even normalized, a hum's vibrato/phrasing can bleed
  into proposed movement - mapping rules smooth/quantize deliberately.
- Not a replacement for 00035's matching: hum-to-sound proposes; match-
  to-reference measures. Different jobs, shared core.

## Open questions

1. Capture path first: DAW-recorded hum take (file) vs phone mic live?
   (Proposal: file first - zero new transport.)
2. First instrument mapping: bass (the current rig) or generic?
3. How many mapping rules before it becomes a design surface of its own?
   (Proposal: one per family axis direction, user-tunable constants.)

## Addendum R1 (user, 2026-12-15; family R5): the hum emits direction weights

The hum-to-sound mapping outputs z-TRAJECTORIES over the island's
direction basis (family R5): mapping 1 (character trajectory) yields
weights z_i(t) along the calibrated directions; mapping 2 (contour ->
curves) generates curves in the same space; every proposal is bounded by
theta = P_V(theta_0 + sum z_i v_i). No abstract latent coordinates
anywhere in the hum path - the gesture steers directions in the allowed
parameter space, directly.

## Decisions (user, 2026-12-15; family R7): defaults CONFIRMED

- File-based hum capture first (DAW-recorded take): CONFIRMED.
- Bass mapping first: CONFIRMED.
- One mapping rule per axis direction, user-tunable constants: CONFIRMED.

## v1 slice H1 scoped (2026-12-20, watchdog resume of the dropped turn)

Status line updated to: PLANNED - v1 slice H1 scoped, implementation
not started (attended session; no formal GO yet).

**H1 = capture-in + contour extraction + report** ("what the hum
says"), the only slice that does NOT need 00036's axes:

1. **core/: YIN-class pitch tracker** - `core/include/heddle/yin.hpp` +
   `core/src/yin.cpp`: difference function d(tau), CMNDC, absolute
   threshold (default 0.1), parabolic interpolation; f0 search clamp
   (default 50-2000 Hz, hum lives 80-400); frame 2048 / hop 512
   configurable. Deterministic, no new deps.
2. **core/tests/test_yin.cpp** - synthetic glides per the task's own
   pitch: steady sine 220 Hz -> f0 within 1%; glide 100->400 Hz ->
   monotone track, max err < 2%; +-3% vibrato -> tracked; silence ->
   no detection (-1). Register in the core test list (pattern:
   test_mo_density).
3. **Report script** `scripts/hum_report.py` (IN REPO): WAV in (stdlib
   `wave` + numpy - no new deps; native rate, or documented linear
   resample to 22050) -> f0 contour (median/range/glide direction),
   RMS envelope, RELATIVE spectral tilt/centroid trajectory (never
   absolute hum spectrum - the scientific trap above) -> markdown
   report.
4. **Acceptance**: yin tests green in the core suite; report runs on a
   real hum recording (user provides - DAW-take file, CONFIRMED
   default); no absolute-spectrum numbers anywhere in the output.

NOT in H1 (documented as planned): H2 mappings (character -> axis
positions, contour -> curves) need 00036's calibrated direction basis
(gated on D1 -> X1-X3); H3 island selection needs the manifold; H4
refinement loop deferred with R3.
