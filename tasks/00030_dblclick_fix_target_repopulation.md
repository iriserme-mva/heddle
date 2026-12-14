# 00030 — double-click fix + same-name target auto-repopulation

Status: **IMPLEMENTED + VERIFIED in 0.1.33** (built after the user's
"go on!" 2026-12-13 — his field tests of 0.1.31/0.1.32 had run in
parallel; F2 fully E2E-verified headless, F1 needs his field test).

## F1 — FIX: rack double-click opens nothing (0.1.31 feature dead on arrival)

**Field report (user, 0.1.32 installed): "by double click on vst nothing
happens."**

Root cause (confirmed by reading the fork's source, no build needed):
- This JUCE fork's ListBox renders rows as INTERNAL CHILD COMPONENTS
  (`juce_ListBox.cpp` `Row` class). A double-click is delivered to the Row,
  whose `mouseDoubleClick` override calls
  `model->listBoxItemDoubleClicked(getRow(), e)` (juce_ListBox.cpp:207-211;
  base ListBoxModel impl is a no-op, juce_ListBox.cpp:1253).
- 0.1.31 hooked `DblClickListBox::mouseDoubleClick` **on the ListBox** —
  the ListBox itself never sees the event (children consume it), so the
  hook is dead code. Zero log lines, zero effect: exactly the field report.
- JUCE synthesizes the double-click state from click timing
  (MouseInputSourceImpl.h `canBePartOfMultipleClickWith` +
  `getDoubleClickTimeout()`), so delivery itself is not in question —
  the hook location was.

Fix (0.1.33):
1. `SlotListModel` gains `std::function<void(int)> onItemDoubleClicked` +
   `void listBoxItemDoubleClicked(int row, const MouseEvent&) override`
   invoking it.
2. Editor constructor wires the callback: row -> `getNameForRow` ->
   `proc_.sendUiRequest(id)`.
3. DELETE `DblClickListBox` entirely; `list_` back to plain `juce::ListBox`.
4. Port resolution hardening (secondary, same touch): `sendUiRequest`
   currently sends to `hostOscPort_` whose DEFAULT is 9001
   (kDefaultOscPort) — a stale/unknown port is a silent black hole.
   Resolve the port from the registry for `ringPrefix_`
   (`HKCU\Software\Heddle\Hosts\<prefix>` = `<port>,<pid>[,<name>]`,
   liveness via the existing `regPidAlive`) FIRST, fall back to
   `hostOscPort_`; log the resolved port + failure reason to rack.log so
   the next field report is self-diagnosing.
5. Note: double-clicks on the GRIP column area (0.1.30 RowGrip child) are
   swallowed by the grip — acceptable (document in code); rows double-click
   anywhere else.

## F2 — FEATURE: same-name targets auto-repopulated from the registry

User ask (verbatim, 2026-12-13): "make appropriate mechanism so that
existing targers with same name are autmatically re-populated from
registry, but preferably not just in a loop".

Problem today: every rack launch creates a NEW ring prefix + port; saved
targets in `configs\settings_control.json` keep the OLD port; the user must
press DISCOVER manually after every Ableton/rack restart.

Mechanism (one-shot, event-driven — NO polling loop):
1. `repopulateNamedTargets()` in the control plugin, run ONCE at startup:
   after `loadSettingsFile()` and BEFORE the engine starts (so the engine
   binds the fresh ports directly — no APPLY needed).
2. For each saved target with a non-empty name: look up a LIVE registry
   entry under `HKCU\Software\Heddle\Hosts` whose third field (name)
   matches; dead entries (pid not alive) never match.
3. Match found + port differs -> update the target's port in cfg_
   (under cfgMtx_), persist to the settings file (the normal save path),
   log `targets: repopulated '<name>' : <oldport> -> <newport>`.
4. No live match -> leave the target untouched (manual hosts stay valid),
   log once.
5. Edge cases: several live entries share a name (two racks, same chain
   name) -> first match wins + log a warning; targets with empty names ->
   never repopulated (no identity); ip stays as saved (registry has no ip —
   hosts are local by contract).
6. Optional refresh point (event-driven, not a loop): re-run on TGT
   dropdown popup so a host started AFTER control gets picked up without a
   restart. Decide at build time whether it earns the complexity.

Reuse: `enumerateHostEntries()` already reads the registry + sweeps dead
entries; `regPidAlive()` (QueryFullProcessImageNameW) is the liveness
truth. New code is the name-match + update loop only.

## Verification plan (when built)
- F1: loader smoke — instantiate HeddleRack, synthetic double-click on a
  row (PostMouseEvent with a double-click MouseEvent to the Row component)
  -> rack.log shows "ui: requested editor for slot ..." + host opens the
  window (EnumWindows). Also: host NOT running -> rack.log shows the
  resolved-port failure line (no silent black hole).
- F2: seed registry with a live fake entry (name "test 1", fresh port) +
  settings_control.json with the same target name and an old port ->
  control startup log shows "repopulated"; engine binds the new port.
  Dead entry (pid gone) -> untouched + logged.
- Gates as usual: build, tests, dark, preserve, ship self-heal, email.

## Acceptance
- Double-clicking a rack module opens that plugin's editor window (the
  0.1.31 feature actually works), with self-diagnosing logs when it can't.
- After an Ableton restart, control's targets point at the live hosts by
  name without pressing DISCOVER, with zero background polling.

## Implementation log (0.1.33)

- F1: DblClickListBox DELETED; `SlotListModel` gained
  `onItemDoubleClicked` + `listBoxItemDoubleClicked` override (the fork's
  Row child component routes the event to the MODEL); editor wires
  row -> getNameForRow -> sendUiRequest. `sendUiRequest` now resolves the
  port registry-first for `ringPrefix_` (fallback: cached hostOscPort_)
  and logs every outcome (bind failure, send failure, resolved port +
  source) to rack.log.
- F2: `repopulateNamedTargets(why)` in the control processor — name-match
  against LIVE registry entries (first wins), updates target port under
  cfgMtx_, logs `targets: repopulated '<name>' port X -> Y (why)`.
  Call sites: constructor (startup, before the first engine start),
  timerCallback bounded retries (+3 s / +8 s, early-stop on success, then
  commitConfig rebind + persist), switchSlot (before applyStateToEditor +
  commitConfig). NO polling loop — max 3 passes per load/slot-switch.
- VERIFIED (scratch/repop_test_0133.py, E2E, ALL PASS):
  run1 publisher-first -> "repopulated 'RepopTest1' port 1 -> 51380
  (startup)"; run2 control-first -> retry pass "port 2 -> 51385 (retry)"
  + commitConfig + settings file persisted with the new port. Registry +
  scratch cleaned afterwards.
- Build green, 84/84 tests (3150 assertions), version 0.1.33 at all 8
  locations via bump_version.py.
- F1 FIELD-CONFIRMED 2026-12-14 (his logs): rack.log
  `ui: requested editor for slot 'ProQ3' -> port 60390 (registry)` +
  host `ui: opened editor window for 'ProQ3' (720x335)` — double-click ->
  window end-to-end. ALSO 0.1.31's values sidecar confirmed in the field:
  `values: saved 517 param(s) across 1 slot(s)` on editor close.
- F2 FIELD-CONFIRMED twice: `targets: repopulated 'test 1' port 56285 ->
  54687 (retry)` and `54687 -> 60390 (retry)`.
- OSC routing field-confirmed after the user switched MODE to
  "only-control" (his config had "full" = raw passthrough the host
  silently drops): control `oscRecv=218 last=/xy1`, host `oscHandle
  n=229/106` + process 16-33% spikes = FabFilter Pro-Q3 applying params.
  The confusion itself became task 00031 (raw rename + unknown-address
  logging + status text).