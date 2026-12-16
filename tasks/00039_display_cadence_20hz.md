# 00039 — Display cadence: 4 Hz fixed -> throughput-gated up to 20 Hz

Status: **IMPLEMENTED + VERIFIED** (2026-12-16, host commit below; rides
the next release - 0.1.44). Field feedback via email 2026-12-16 11:26
(verbatim: "4hz visual update is way too low, looks like slideshow and
is unusable, lets do gated to throughput up to 20Hz").

## Context
0.1.43 shipped the display path (queue=DSP; pixels via setParamNormalized
into the controller store through the JUCE accessor patch) with a fixed
4 Hz throttle timer. The user's field test (0.1.43 installed, licence +
install verified good): 4 Hz reads as a slideshow — unusable for live
feedback while editing.

## Requirement (user)
Raise the visual update cadence up to 20 Hz, GATED ON THROUGHPUT:
- 20 Hz (50 ms) when the relay is healthy: UI-edit -> DSP relay keeping
  up (dispRelay acceptance rate high, queue not backing up, no dropped
  blocks attributable to the update path).
- Fallback to 4 Hz (250 ms) when throughput degrades (drops/queue depth/
  CPU signal from the existing health counters).
- Hysteresis so the cadence does not oscillate (e.g. switch down after
  K consecutive bad intervals, up after M good ones).

## Implementation sketch (host_main.cpp)
1. Replace the fixed 4 Hz display timer interval with the adaptive
   controller: track per-interval relay stats (already measured: the
   0.1.43 CPU-STATS/dispRelay counters) -> decide next interval from
   {50, 100, 250} ms ladder (20/10/4 Hz).
2. Keep the proven push path untouched (setParamNormalized into the
   controller store; O(1) paramValue; cadence gate semantics unchanged —
   only the gate's period adapts).
3. Log interval changes (rate-limit: one line per change) for field
   verification.

## Verification
- DONE 2026-12-16: MSVC build green; `scratch/cadence_poke.py` (host +
  12 Hz OSC sweep on HeddleSmokePlugin, edit-controller accessor=ok) ->
  CADENCE_POKE_PASS: log lines "display cadence -> 10 Hz
  (avgFlushCost=0.00 ms, fails=0, dirty=1)" then "-> 20 Hz (0.01 ms)" -
  two-rung step-up after 2 healthy 1 s evals, gate costs negligible.
  host_osc_check.py OSC_SMOKE_PASS (query/set-by-name/set-by-id/reset all
  ack; stale WeftSmokePlugin name assertion fixed in the scratch script).
  match_e2e.py RUN1-6 ALL PASS (no match-pipeline regression).
- User field test still owed with the 0.1.44 MSI on the 676-param chain.

## Notes
- User's follow-up email (#174, 11:32) said "fyi logs:" with an EMPTY
  body — if logs were meant to be attached, ask for them; the adaptation
  uses the built-in counters regardless.
- Version: rides the next release (0.1.44) unless urgent.