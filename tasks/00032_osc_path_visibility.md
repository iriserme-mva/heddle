# 00032 — OSC path visibility (the 2026-12-14 "no input to ProQ3" round)

Status: IMPLEMENTED + VERIFIED in 0.1.34 (diagnostics-only release; the
00031 UX batch stays queued for 0.1.35).

## The field report

User (0.1.33, mode switched to "only-control" per the 00031-round
diagnosis): "not exactly - i dont get input pto proQ3 still". His logs
showed the whole upstream chain healthy: repopulation fired
(`54687 -> 60390 (retry)`), TouchOSC reached control (`oscRecv=218
last=/xy1`), host dispatched (`oscHandle n=229/10s`) -- but the VST did
not move and NOTHING anywhere said why.

## Investigation (code + headless repro)

- Reproduced his topology headless (fake surface -> control engine ->
  target host running HeddleControl.vst3 as slot "ctl"; the target's
  inner control logs `slot -> N` when its CONFIG SLOT param changes):
  **the wiring WORKS** -- engine route moved the param (0.30 ->
  `slot -> 30`, ramp midpoint `slot -> 15` visible = in-block staircase
  applying), and a direct `/chain/ctl/Config Slot 0.50` moved it too
  (`slot -> 50`). (First repro attempt "failed" on a TEST bug: the
  hand-built OSC message skipped type-tag padding -> host correctly
  logged `DBG-DECODE-FAIL recvfrom got 31 bytes`. Lesson: use the shared
  encoder helper, not inline byte-building.)
- So the mechanism (classify -> handleSet -> scheduleCurveSet -> audio
  staircase -> raw VST3 IParameterChanges queue) is sound for a JUCE
  VST3 target. The user's FabFilter case fails somewhere the logs cannot
  see, because of STRUCTURAL BLIND SPOTS:
  1. **Replies were invisible**: the host replies to sets (`/reply/<slot>`
     "error: param not found", success float-acks) to the SENDER's socket
     -- for forwarded sets that is the engine's per-target OUTPUT socket,
     which `pump()` never read. Every host-side error vanished.
  2. **Param/slot lookup failures logged nothing** on the host (reply only).
  3. **Unknown OSC addresses dropped silently** (a raw/full-mode
     misconfig leaves zero trace).
  4. No counters: engine `forwarded()/dropped()` existed but were never
     logged; no "set reached the scheduler" counter.
  Remaining user-side suspects after the repro: (a) `findByName` mismatch
  (route param title vs FabFilter's real VST3 titles -- replies carried
  "error: param not found" invisibly), or (b) FabFilter + raw queue path
  specifics. The new logs discriminate (a) vs (b) in ONE session.

## Changes (0.1.34)

- **Engine (core)**: `pump()` now drains every per-target OUTPUT socket;
  replies counted (`replies()`) + newest-12 captured (`recentReplies()`).
- **Control**: CPU-STATS gains `fwd=N drop=N reply=N` (mirrors refreshed
  on the 200 Hz tick -- cpFlushCtl is a free function, same pattern as
  the rxSeen probe); every unique target reply logged once
  (`osc reply: /reply/... "error: param not found"` / acks).
- **Host**: `osc: param not found: slot 'X' param 'Y'` (once per pair),
  `osc: no such slot 'X'`, `osc: unknown address '/z' ignored` (once per
  address), legacy-latch failure log; CPU-STATS gains `curveSets=N`
  (sets that reached the curve scheduler; namespace-scope atomic --
  cpFlushHost is a free function before the class).
- No behavior/wire changes; no config format changes.

## Verification (scratch/repro_diag_0134.py — ALL PASS)

A) engine route 0.30 -> `slot -> 30`; B) direct 0.50 -> `slot -> 50` +
float ACK received by the sender; C) `/bogus` -> host "unknown address"
log; D) `/chain/ctl/Nope` -> host "param not found: slot 'ctl' param
'Nope'" + `error: param not found` reply received; E) `curveSets=` in
host stats, `fwd=/reply=` in control stats, control logged
`osc reply: /reply/ctl/Config Slot` (the ACK captured from the output
socket). Build green, 84/84 tests (3150 assertions).

## Next-step decision tree (his next session's logs decide)

- `fwd=0 drop=N` -> engine routing/matching problem (addresses).
- control `osc reply: ... "error: param not found"` + host `param not
  found: slot 'ProQ3' param '<X>'` -> route param title vs FabFilter
  title mismatch -> fix routes via the DISCOVER list (00031 UI helps).
- host `curveSets=N` climbing but VST still still -> raw-queue path vs
  FabFilter; next lever: `--no-inblock` comparison run (legacy immediate
  latch) to isolate the staircase.


## RESOLVED 2026-12-14 (his 0.1.34 field logs) — decision tree branch 3 hit

His wiggle-round logs (control.log + host-10464.log, 13:11–13:13) pinned it:

- **Control**: `fwd=1243 drop=0 reply=1243` + `osc reply:
  /reply/ProQ3/Band 1 Enabled|Shape|Gain|Frequency` — these are the FLOAT
  ACK addresses (not `error: param not found`), so every set was forwarded,
  matched by name, and ACKed by the host. Repopulate fired (`60390 -> 60574`).
- **Host**: `curveSets=29 -> 863 -> 1243` climbing with his wiggles;
  zero `param not found` / `unknown address` lines — names all matched.
- **Symptom**: Pro-Q3 neither moved values nor toggled the band.

=> The set dies AFTER the scheduler: the in-block RAW VST3 path delivers
waypoints, but the plugin never applies them.

### Root cause (found by code reading, RawVst3.hpp vs JUCE's processAudio)

JUCE's `VST3PluginInstance::processAudio` fills
`data.processContext = &timingInfo` (updateTimingInformation — sampleRate
"always valid", projectTimeSamples, state flags) AND sets
`AudioBusBuffers.numSamples`. Our `rawv::rawProcess` left BOTH at
zero-init: `ProcessData pd{}` -> `processContext = nullptr`, bus
`numSamples = 0`. JUCE's own plugin-side wrapper (every headless repro
target, all releases' tests) tolerates a null context — but a strict
third-party processor (FabFilter) can treat a context-less call as
non-realtime and silently ignore the parameter queues while still
rendering audio: ACKs fine, curves scheduled, plugin never moves. Exactly
the observed symptom. (Event lists are also null in ours vs empty objects
in JUCE's, but the host never crashed on his audio-rendering session, so
FabFilter tolerates null events — not the break.)

### Fix shipped as 0.1.35

1. `rawv::rawProcess` now builds a `Vst::ProcessContext` (sampleRate from
   `slot.instance->getSampleRate()`, projectTimeSamples = new backend
   cumulative `rawFrames_` counter, state = kPlaying) and assigns
   `pd.processContext`; fills bus `numSamples` on both buffers.
2. Visibility that was missing: host CPU-STATS `raw=OK/FAIL` counters +
   once-per-slot `raw: VST3 raw process failed ... JUCE fallback latch`
   log (the silent fallback hid this for three releases).
3. **Sidecar identity fix** (his second report: "settings set from Pro-Q3
   UI aren't restored after Ableton restart"): the values sidecar was keyed
   to the per-launch chain config (`chain-<random>.values.json`), so every
   restart orphaned it. Now keyed by CHAIN NAME
   (`<configDir>/<name>.values.json`, stable), with a one-shot legacy
   bootstrap: if the name-keyed file is missing, adopt the newest
   `chain-*.values.json` whose chain config carries the same `name` — his
   existing 517-param save survives; next editor close re-saves under the
   stable name. Empty chain name -> legacy per-launch keying (unchanged).

## 0.1.35 FIELD RESULT (his logs, 14:01-14:03 session): context fix insufficient

- raw=401/0 -> 3848/0: every raw call SUCCEEDS (kResultOk), zero fallbacks.
- curveSets=338 during the wiggle, then PLATEAUS while raw= keeps counting
  EVERY BLOCK for the full 2-minute session -> curve entries NEVER retire.
- Sidecar fixes VERIFIED in the field: legacy bootstrap adopted
  (chain-heddle.693b59f5.values.json, "restored 387 value(s)" - 387 < 517
  saved because duplicate param TITLES collapse in the JSON object; noted,
  not yet addressed), name-keyed save landed at
  Documents\Heddle/test 1.values.json.
- Yet Pro-Q3 still does not move => the ProcessContext hypothesis is dead
  (or not the whole story): FabFilter returns kResultOk while ignoring our
  MULTI-POINT parameter queues.

## 0.1.36 fix: ONE-point queues (the JUCE-identical shape)

JUCE's own host-side wrapper - the only shape proven in the field against
FabFilter across every DAW - sends ONE point per param per block:
`inputParameterChanges->set(id, value, 0)`, value held for the block. Our
raw path sent multi-point queues (start@0 + in-block kinks + end@S-1);
JUCE-made plugins consume them (every repro passed), FabFilter apparently
silently ignores them. 0.1.36: `RawParamQueue(id, v)` one-point ctor +
`RawParamChanges::appendOne`; the raw branch now evaluates the block-start
chord ONCE per param (evalCurve at curBlock) and appends a single
offset-0 point. Staircase at block rate (~23 ms steps) - DAW-typical;
smooth per-sample interpolation was the bonus, correctness first.
Also fixed: curve retirement - prepareCurvesForBlock now deactivates an
entry once its whole waypoint window lies in the past (block > last wp +
1), so raw calls stop after the ramp instead of spinning at block rate
forever (the 0.1.35 field log's raw= plateau was this bug). A new
scheduleCurveSet re-activates the entry.
