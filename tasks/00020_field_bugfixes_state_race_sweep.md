# 00020 — Field-bug fixes from the first 0.1.2x Ableton session (0.1.22)

Spec (user, 2026-12-09, verbatim):
- "when i click add from registry - i get 2 fake entries, but not real 9100, and dicover doesnt discover anything anymore; finally - params on heddlecontrol arent saves - all table resets when i close and reopen the plugin window. please fix all. the reinstallation is now perfect - old is deleted"

## Root causes + fixes (commit 47efba7)
1. Fake entries: stale table entries (dead hosts) + live orphans (Ableton
   killed → no bye). Fix: enumerateHostEntries (all entries + pid liveness),
   dead swept on open + button; tooltips `name | port | pid | prefix`;
   open-time read-only dump log.
2. Discover silence: consequence of (1) (querying fake ports). Fix: query +
   outcome logging; rack OSC PORT field shows the LIVE handshake port
   (liveOscPort(), 2 Hz editor sync) — stale field was the "not real 9100"
   confusion.
3. Table reset: two stale-row wipe vectors — (a) 4 Hz tick readInputs() over
   freshly restored cfg_ when state lands while the editor is open →
   setStateInformation → applyStateToEditor → resyncFromState (full rebuild +
   lastSnap_ pin + `resync:` log); (b) ~ProxyEditor final readInputs() removed;
   editor_ tracked/detached with ==this guard.

## Verification
- Build RC=0; core 80/80 (3116 assertions); live sweep test (seeded
  dead-pid entry `heddle.deadbeef=12345,999999,DeadChain` → swept on open,
  `reg-table on open: DeadChain:12345/pid999999 DEAD`, table empty after);
  dark 0; preserve 30/30; PE 0.1.22.
- DAW state path untestable locally (loader swallows setStateInformation) —
  user field test = the verification (email test plan included).

## Ship
MSI 27,115,520 B; 7z 20,261,713 B sha `aa5f6dec2b14…`; email verified
(send_0122_ship.py).

## Addendum (0.1.23, `ac35fff`): the game found the real root cause

User invited a clue-driven re-verification ("don't egoistically hold on to
your current solution"). Re-checking the 0.1.22 sweep found:

1. **2-field entry parse hole = the phantoms.** Unnamed chains write
   "port,pid"; the control parser read pid only between the first two
   commas → pid=0 → `regPidAlive(0)` trusts → immortal "live" entries.
   Present since 0.1.19's `enumerateLiveHosts`. Fixed (pid parsed to
   end-of-string, matching the rack's `registryHostEntry` rule).
2. **pid-reuse hole.** `OpenProcess` passes on recycled pids; added
   image-name check (heddle-host.exe) to control + rack liveness.
3. **Bug 3's unverified assumption.** getStateInformation was silent —
   added the save-side DBG-STATE log; the pair settles whether Ableton
   persists at all.

Live verification matrix (seeded registry): 2-field+killed → DEAD swept;
3-field+recycled pid (explorer) → DEAD swept; real host 9100 → LIVE kept.
