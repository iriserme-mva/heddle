# 00034 — Three-state morph: manually configured VST states, interpolated with linear spectral movement and constant volume
Status: **M1 + M2 SHIPPED + E2E-VERIFIED** (M1 `c149247` 2026-12-16:
capture/load/status + sidecar persistence; M2 `4ff601d` 2026-12-16:
morph engine - /morph/set position (atomic, OSC->audio), per-block
interpolated waypoint push through the proven raw-queue path
(allocation-free scalar eval mirroring the tested core mo::morphInterp;
LogFreq/DbGain in raw space, Linear/Categorical normalized, categorical
snaps by thirds), constant-volume RMS trim (250 ms windows, 5%/window
slow steer toward the first real-signal RMS at activation, ±12 dB clamp,
unity on null-audio), /morph/stop + status vals. E2E morph_e2e_m2.py
PASS: sweep p=0/0.25/0.5/0.75/1 -> vals exactly piecewise-linear
(0.2/0.5/0.8/0.6/0.4), sidecar re-capture proves the audio-thread push
writes the model, stop resets trim. **M3 VERIFIED** (2026-12-16,
scratch/morph_linearity_m3.py): offline 5-position proof on the TDR
test-2 chain (Kotelnikov+Nova, 3 anchor states, 15 managed params) -
spectral deviation vs the per-segment chord at mid positions:
A->B mean 0.85 dB / max 2.02 dB; B->C mean 0.66 dB / max 1.79 dB
(criterion mean<3, max<8) => requirement #1 ("spectral picture
interpolates roughly linearly") HOLDS WITH MARGIN, compressor+EQ
nonlinearity included (end-to-end output spectra). Report:
match_assets/reports/morph_m3/m3_report.md (band-level table).
0.1.44 bundle SHIPPED (email, probe-verified; user reviewing the field
test). NEXT: 00033 P1 capture (GO granted 2026-12-16: "Do not await my
go-es, just go!"), then M4 when 00033 P2 lands.
Family integration: **docs/MATCH_FAMILY.md** - shared substrate (F1-F4 core,
E1-E4 engines), what changes after integration, build order, risk register.

Companion to 00033 (auto-EQ match) — shares capture taps, the spectral
matcher, and the measurement culture; 00034 v1 does NOT require 00033.

## Concept (user's words, paraphrased)

Manually configure 3 states in a VST in the rack (e.g. three Pro-Q3 tones),
then interpolate between them (live, from the control surface). Two hard
requirements from the user:
1. **the spectral picture interpolates roughly LINEARLY** with the morph
   position (even, perceptual movement — not exponential/jumpy);
2. **volume stays CONSTANT** across the whole interpolation range
   (auto-gain compensation — morphing EQ must not pump the level).

## State selection (user decision D2, 2026-12-15)

Morph states are not hand-picked only. Given a sample dataset (folder),
the three anchor states are selected to be:
1. mutually **MOST DISTANT** - farthest-point (max-min) selection in
   feature space: s1 = medoid (most representative), s2 = farthest from
   s1, s3 = maximizing min-distance to {s1, s2} (Gonzalez FPS greedy);
2. **MOST ORTHOGONAL** in representation space - cosine penalty between
   anchor feature vectors (anchors span the simplex, not a line);
3. **CLOSEST TO the dataset** - anchors are REAL dataset members (not
   synthetic centroids), each the representative of its extreme region.
Selection runs on F1 features (24-band spectra v0; upgrade with F1-v2
envelope/coherence features - see the 00035 calibration section, which
also flags the position-artifact defect any selection must avoid). The
morph path then interpolates between the three anchors (E3 engine), with
the existing M1-M3 linearity/constant-volume checks.

## Mapping onto what exists

- **Per-block value pipeline**: the curve machinery already pushes
  sample-positioned waypoints through the raw queue every block. A morph is
  the same shape with *position* driven by the morph parameter instead of
  time: per block, evaluate the interpolated value at block start/end and
  push the pair -> smooth intra-block ramps for free.
- **State capture**: `backend_.paramValue` is O(1) (0.1.43) — a snapshot is
  one pass over the slot's surface. OSC commands `/morph/capture A|B|C`.
- **Managed set (auto-detected)**: the union of params that DIFFER between
  the three snapshots — no route configuration needed; params nobody
  touched stay untouched by the morph.
- **Constant volume — host-side trim**: the host owns the ring output write.
  Measure output RMS on a sliding window (~300 ms), smooth, and multiply the
  ring-out by a trim gain. Plugin-agnostic (works for ANY morphing VST, no
  reliance on Pro-Q3 exposing an output-gain param), zero-latency-cost at
  the parameter level. Loudness caveat: RMS is not perceptual loudness —
  dark->bright morphs sound louder at equal RMS; K-weighting approximation
  is the refinement if it matters in practice.
- **Persistence**: snapshots + managed list saved as a morph sidecar
  (`<chainName>.morph.json`), restored at launch like values sidecars.

## The linearity requirement — honest engineering

- **v1 (by construction, approximate)**: interpolate in the perceptually
  correct spaces — frequency GEOMETRICALLY (log), gain LINEARLY in dB,
  Q mildly (geometric), shape/enabled CATEGORICAL (snap at midpoint, or
  forbid: states must share band topology — capture validates and warns).
  For gentle bell-band morphs this is "roughly linear" spectrally, but it
  is NOT exact: the curve->spectrum response is nonlinear.
- **Verification (v1)**: ring taps make measurement free — at morph
  positions 0/0.25/0.5/0.75/1, capture a window, compute band spectra, and
  report the spectral-movement linearity error (dB deviation from the
  chord between endpoint spectra) via `/morph/status` + log. Instrumented,
  not hand-waved.
- **v2 (exact, via 00033's matcher)**: quantize the morph range into N
  positions (e.g. 16), FIT each position's target spectrum to the plugin's
  band surface with the 00033 matcher, and interpolate between the FITTED
  states — the morph then moves the spectrum linearly by construction
  (residual = fit error only). This is the fusion point of the two tasks.

## Morph control surface (open)

- Single fader: piecewise A->B (0..0.5), B->C (0.5..1).
- X/Y pad: barycentric weights over the 3 states (wA+wB+wC=1) — the
  natural 3-state surface; a corner = exactly that state.
- Position lives as an atomic float (OSC thread) read per audio block.

## Phasing

- **M1 Capture + storage**: OSC capture commands, sidecar, restore,
  topology validation (categorical mismatch warnings).
- **M2 Morph engine v1**: managed-set detection, log-f/dB-gain interpolation,
  per-block waypoint push, OSC position control, host-side RMS trim.

## M2 implementation plan (2026-12-16, grounded in the M1 machinery)

Design decisions (v1):
1. **Path**: one position p in [0,1]; p < 0.5 -> lerp(A,B), p >= 0.5 ->
   lerp(B,C) (B is the middle anchor). 2-D morph rejected for v1 - the
   user's requirement is a three-state path.
2. **Interpolation domains** (name-heuristic per managed param):
   - `*Freq*` / Hz-like -> LOG-frequency interpolation (equal-ratio moves,
     perceptually linear);
   - `*Gain*` / dB-like -> dB-domain lerp (0 dB = unity);
   - everything else (Q, ratio, attack/release ms, mix, categorical-ish
     floats) -> plain lerp. Categorical/discrete params: snap to the anchor
     value at p-crossing (no half-states) - warn in status.
3. **Per-block push**: morph position = atomic float (OSC thread writes,
   audio thread reads per block - same pattern the curve machinery uses).
   Each block computes the interpolated managed-set values and pushes them
   through the RAW VST3 queue (the proven non-reporting-plugin path from
   M1; the JUCE param cache stays stale by design - capture reads the
   model, M1 fix `c149247`).
4. **Constant volume (host-side RMS trim)**: feedback auto-gain AFTER the
   chain: windowed RMS tracker (1-2 s constant) steers a trim gain toward
   the target = mean of the three anchors' measured RMS (measured at
   morph-load time with a short reference burst per state, or the running
   signal's own recent RMS at load). Slow-acting => no pumping on fast
   morphs; trim dB reported in status.
5. **OSC surface**: `/morph/load <name>`, `/morph/set <pos 0..1>`,
   `/morph/status` -> JSON {states, managed set, position, trimDb,
   warnings}.
6. **E2E**: morph sweep at 5 positions -> assert (a) spectral movement is
   monotone/roughly linear between anchors (M3 does the formal linearity
   proof; v1 asserts no jumps > threshold), (b) RMS within +-0.5 dB across
   the sweep (requirement #2), (c) state restore after reload.

Steps:
1. core/host pure helper `morphInterp(anchorA, anchorB, anchorC, p, classes)
   -> values` + unit tests (log-f midpoint = geometric mean, dB midpoint,
   snap behavior).
2. Host: position atomic + per-block waypoint push (reuse curve path).
3. OSC commands + status JSON.
4. Feedback RMS trim + target measurement at load.
5. E2E harness morph sweep (extend scratch/match_e2e.py pattern / host
   E2E port 9098 harness).
6. Docs: 00034 progress + STATUS.md + KB if a durable fact lands.

Limits to state to the user (already in the task doc): linear-in-parameter
!= linear-in-percept for arbitrary plugin chains; M4 (00033 P2 fitted
states) is the upgrade path when true spectral linearization is wanted.
- **M3 Verification**: spectral linearity measurement at 5 positions +
  status reporting (this is what PROVES the user's requirement #1).
- **M4 Linearization (optional, needs 00033 P2)**: N-position fitted states.

## Limits (state to the user, always)

- Categorical params (band shapes, enable) cannot interpolate — the three
  states must share topology for a clean morph; capture enforces/warns.
- "Roughly linear" is exact only with M4; v1+M3 measures and reports the
  error instead of pretending.
- Constant volume = constant RMS (with smoothing); perceived loudness of
  extreme tonal shifts still varies — K-weighting is the upgrade path.
- Trim correction lags the morph by the smoothing window (~300 ms) —
  fast morphs get brief level deviation by design.

## Open questions for the user

1. Control surface: single fader (piecewise) vs x/y pad (barycentric)?
2. States: exactly 3, or N (the engine generalizes; UI effort grows)?
3. Managed set: auto-detect from differing params (proposal) vs an explicit
   allowlist?
4. Does M4 (exact linearization via the 00033 matcher) ride along, or is
   v1+verification enough?

## Decisions (user, 2026-12-15; family R7): defaults CONFIRMED

- Exactly 3 states (engine generalizes to N later): CONFIRMED.
- Faders first, x/y pad later: CONFIRMED.
- Managed set auto-detected (no allowlist): CONFIRMED.

## M1 progress (2026-12-16) — capture + persistence DONE, E2E-verified

Shipped (commit `c149247`): `/morph/capture A|B|C` (address-embedded or
string arg), `/morph/load A|B|C`, `/morph/status`; sidecar
`<chain>.morph.json` (states/captured/at/values in the 0.1.37 `id:title`
keyspace, managed set = cross-state disagreements, categorical-jump
warnings); `restoreMorphStates` at startup (in-memory only, NOT applied —
explicit `/morph/load` applies). E2E on the null-audio host: capture A →
OSC set → capture B → managed detects exactly the differing param → load A
→ capture C verifies the load round-trip → clean exit. PASS.

Two root causes found + fixed on the way (both E2E-pinned):

1. **Host-kill crash in capture**: `morphManagedKeys`/sidecar read
   `values[s][sid].get<double>()` — missing the `[k]` level, so nlohmann
   threw type_error.302 on an object; uncaught in the juce::Timer callback
   → `std::terminate` killed the host on the first capture (silent death,
   no sidecar). Fixed with `[k]` + `is_object` guards.
2. **Stale readback under default in-block mode**: an OSC set becomes a
   curve waypoint; the chord reaches the plugin via the raw VST3 queue,
   which never touches the JUCE param cache. A plugin that does not report
   back (empty outputParameterChanges; e.g. the smoke plugin — verified:
   CPU-STATS `relay=0` after a set) leaves `paramValue` frozen at load-time
   values, so captures saved 1.0 instead of 0.2. The 0.1.41 refreshModel
   mirror-movement guard already encoded this fact. Fix: capture reads the
   MODEL (`Param.value` — current on every host-initiated path), and
   `morphLoad` + `restoreSavedValues` now write the model in lockstep.
   Note: `saveEditorValues` (0.1.37, user-critical) still reads paramValue —
   fine for reporting plugins (real-world), stale for non-reporting ones;
   follow-up candidate, deliberately untouched in M1.

Also diagnosed (not a bug): probe "dead host" reports were (a) messages
sent before the socket bound under CPU load — gate probes on the `ready,`
log line — and (b) MSYS vs Win32 pid namespaces in bash job reports.

Next: M2 interpolation engine + constant-volume trim, anchors per D2
(most distant + orthogonal in repr space from the dataset).
