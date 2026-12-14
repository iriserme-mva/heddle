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