# 00033 — Auto-EQ match: "make my bass sound like the reference"

Status: PLANNED - **GO granted 2026-12-16** (user: "Do not await my go-es,
just go!"). Build order after 00034 M3: P1 capture -> P2 matcher (the
shared substrate 00034 M4 needs).
Family integration: **docs/MATCH_FAMILY.md** - shared substrate (F1-F4 core,
E1-E4 engines), what changes after integration, build order, risk register.


## Concept (user's words, paraphrased)

Drop the Heddle rack on a bass track, provide a reference bass (tone/track),
and let a "model" optimize the chain's Pro-Q3 settings so the measured bass
matches the reference. Result persists like any other setting (sidecar) and
stays nudgeable from the phone (OSC surface).

## Why Heddle is 90% plumbed already

- **Capture taps are free**: the ring already holds dry (ring input, pre-chain)
  and wet (ring output, post-chain) in host memory — zero-copy analysis inputs.
- **Actuation is free**: every Pro-Q3 param is addressable by name/id through
  the existing set path (`backend_.setParam` / `scheduleCurveSet`); the user's
  4-band routes (Band N Frequency/Gain/Shape/Enabled) prove the name map.
- **Persistence is free**: matched values land in the values sidecar on the
  next editor close; restore-on-launch already works (0.1.37/0.1.42 verified).
- **Validation is free**: heddle-render for offline A/B of the match result.

## Architecture (phased)

- **P1 Capture**: ring-buffer window capture (dry + wet, ~5–30 s), triggered by
  OSC (`/chain/match/capture <secs>`) or rack button. Reference source v1 =
  WAV file path via OSC (`/chain/match/ref <path>`) — analyzed offline, no
  sync needed. (Live reference capture / second ring channel = later.)
- **P2 Matcher (core/, platform-agnostic, unit-tested)**:
  - RMS/level normalization; log-spaced band spectra (e.g. 24–32 bands,
    20 Hz–8 kHz energy-weighted — bass lives there).
  - Correction curve = 20·log10(|Ref| / |Wet|) per band, smoothed.
  - Fit to the plugin's band surface: greedy peak/trough placement (bell,
    Q ≈ 1–2 oct), then local refinement (coordinate descent) minimizing the
    weighted band distance. Deterministic — this IS the "model" for v1;
    a learned model (spectrogram → params MLP) is a research extension, not v1.
- **P3 Apply + report**: fitted band params → setParam path; match quality
  (residual dB) via `/chain/match/status` + log lines; values sidecar as usual.
- **P4 Closed loop**: after apply, re-capture, re-fit the residual, settle when
  residual < threshold or max iterations (2–3 cycles, seconds each). Rack
  "MATCH" button; per-slot isolation (match Pro-Q3 alone vs whole chain) as a
  refinement — v1 matches the FULL chain output (honest and simpler).

## Honest limits (say these to the user, always)

- EQ matches **tonal balance only** — compression, saturation, transient feel,
  and MAutoPitch's own character are NOT matched by an EQ fit.
- Needs a representative passage (averaged spectra); one static note is too
  narrow to excite all bands. Pink-noise-ish or a full bass line ideal.
- Reference coloration (room/mic/DI chain) is baked into the target by design.
- Level differences must be normalized before differencing or the fit chases
  gain instead of tone.

## Existing alternatives (context)

Standalone match-EQ tools exist (CurveEQ-class plugins). Heddle's added value
is integration: the match happens IN the chain, lands in the sidecar, survives
restarts, and stays phone-nudgeable — no import/export dance.

## Open questions for the user

1. Reference source: WAV file (v1 proposal) vs live capture from the DAW?
2. Match target: full chain (v1) vs Pro-Q3-only isolation?
3. Surface: OSC commands only (v1) vs a rack "MATCH" button + progress UI?
4. Band budget: fit to the bands already enabled in Pro-Q3, or a fixed count?

## DECISION (user, 2026-12-15; family R7): FOLDED into 00035

"Run with it" on the family recommendations: 00033 becomes a MODE of
00035 - offline match (files) + live capture mode (ring-tap window +
one-shot fit-and-apply). This task remains as the design record for the
capture layer (P1 ring-tap windows) and the matcher notes (P2 -> family
F1/F2 foundation); no separate build. See docs/MATCH_FAMILY.md R7.

## Execution (2026-12-16): P1-P3 SHIPPED inside 00035

- P1 capture: 3e9c677 (`/chain/match/capture|ref|status`, ring taps ->
  WAV+meta, E2E PASS).
- P2 matcher: b4ec8d8 (matchCorrectionCurve core) + 97613b0
  (heddle-match --fit offline proof on real material).
- P3 apply: 7f449c9 (core: assignBellsToBands + solveNormForPhysical) +
  b20a261 (host: `/chain/match/apply` one-shot fit&apply; plugin-text
  calibration; range clamping; E2E PASS on TDR Nova).
- P4 closed loop (re-capture + residual re-fit): NOT built - optional
  per the family doc ("thin delta, last").
Details: tasks/00035 + STATUS.md "00033 P3" section + docs/OSC.md
"Match" section.
