# 00024 — Field-log analysis: confirmations, the 95%-core host bug, TouchOSC probe (0.1.27)

User sent his machine's logs (2026-12-11, `C:\HeddleTest\logs` — standing
user config HEDDLE_LOGDIR/HEDDLE_LOGNAME confirmed on HIS box):
`000_debug.log` (control, full history since Nov 24) + `host-27300.log`
(chain host "test 1", auto-started by the rack, ephemeral port 51298).

## Confirmed working from HIS session (0.1.26)
- **State persistence**: `DBG-STATE setStateInformation called bytes=356
  -> parse OK` + `table restored: 3 target row(s), 8 route(s)` — Ableton
  DOES round-trip processor state on 0.1.26 (the "didn't persist anything"
  verdict was the 0.1.19 era, pre-race-fix). The file/slot persistence is
  the fallback layer; state is the primary and it works.
- **Registry + discover**: dead entry `heddle.745b9cdc:57605/pid27284`
  detected DEAD on open and swept; live host appended WITH chain name
  (`reg-discover: table=[test 1:51298/pid27300 live] appended=1 [test 1]`);
  `discover: querying 127.0.0.1:51298 [test 1]` -> `discover: 517 params`;
  user dragged discovered params onto route rows. Yesterday's bugs 1+2
  are dead IN THE FIELD.
- Control CPU inside Ableton: timer 0.33-0.49%, pump 0.28-0.43% — the
  200 Hz pump confirmed negligible in the real DAW too.

## NEW BUG — the user's host burned ~95% of a core (fixed)
`CPU-STATS host ... oscTimer=955ms/s model=956ms/s process=930ms/s` —
`refreshModel()+guiPull()` ran EVERY 5 ms tick **even with --gui closed**,
polling his real 517-param chain (~21 ms/tick; oscTimer n=448/10s shows
the tick rate collapsing to ~45 Hz under its own weight). My smoke-test
chain (few params) showed 0.09% — the cue-4 audit's blind spot.
FIX: the chain model exists only for the GUI window → gated on
`guiWindow_` + throttled to 10 Hz while open. Verified: headless →
`model=` absent, process 0.00%; GUI → model=0.22ms/s (n=39/4s ≈ 10 Hz),
process 1.17%.

## TouchOSC/learn silence — probe added
His report: TouchOSC (same PC), destination 127.0.0.1:9100, moving
controls → nothing in the control. His log: engine listening
`0.0.0.0:9100`, pump ticking, editor open, **zero learn-rebuild lines** —
while the same pipeline recorded the loader's fake surface (Dec 9 logs).
Diagnosis fork: packets never reach the socket (TouchOSC destination /
active layout / phone-vs-PC / third-party firewall) OR arrive unlearned
(harness evidence argues against). FIX: OSC arrival probe —
`engine.received()/recent()` needed no core change; FIRST arrival logs
immediately (`osc-recv FIRST: /addr (total=N)`), every CPU-STATS ctl line
carries `oscRecv=N last=/addr ageMs=X` or `oscRecv=0 (NO OSC ever
received on the listen socket)`. Decision table sent to the user:
FIRST appears → learn model suspect (dig deeper); oscRecv=0 → TouchOSC/
firewall side. Note `received()` is per engine lifetime (start() zeroes
it) — the probe mirror re-syncs on shrink.

## Also
- Host bind-intent log clarified ("0=ephemeral -> real port in the ready
  line") — his log showed the confusing `bind 127.0.0.1:0`.
- Ship tooling note: the ship venv rotated without py7zr AND pip —
  `uv pip install --python <venv python> py7zr` fixed it (standing
  lesson: the 7z step fails silently mid-script otherwise).

## Verification
Build green; core tests pass; live-verified headless-gating, GUI-10 Hz,
probe FIRST + stats lines (loader fake surface); dark 0; preserve 30/30.
Ship: MSI 27,148,288 B, 7z 20,273,296 B sha `4266a3416c546a2c…`, commit
`4a0fdb6`, emailed (probe→IMAP→Sent).
