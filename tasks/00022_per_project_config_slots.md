# 00022 — Per-project config tables: CONFIG SLOT (0.1.25)

User requirement (verbatim, 2026-12-10): "But then I can have only one
setting table on the whole system, and I want at least one for every
Ableton project" — rejecting the 0.1.24 system-wide settings.json.

## Design
A VST3 plugin cannot know the host project; Ableton may return no state
at all (field report). But device PARAMETERS are what Live always
persists with a project. So the per-project key rides a parameter:
- `AudioParameterInt` "Config Slot" (0-99, default 0, id
  `heddle.ctl.slot`), host-visible; editor SLOT field (top-band strip
  y38-60, aligned with the listen column) commits on focus loss.
- Files: slot 0 = `~/HeddleControl/settings.json` (0.1.24 legacy name,
  transparent migration); slot N = `slot-<N>.json`.
- 200 Hz processor poll compares `slotParam_->get()` vs `slotLoaded_`;
  change -> `switchSlot(k)`: reset-to-defaults + load slot file +
  `applyStateToEditor()` + `commitConfig()` (engine restart + save).
  Edits save on every commit, so switching never clobbers the old slot.
- `HEDDLE_CONTROL_SLOT` env hook for loader tests (preconfig precedent).
- State (if a host returns it) still wins per instance: resync re-saves
  the current slot file.

## Bugs my own tests caught (fixed in-ship)
1. `setValueNotifyingHost` takes the NORMALISED (0..1) value: raw "3"
   clamped to 1.0 -> raw max 99 ("slot -> 99" + a stray slot-99.json).
   Both call sites now use `convertTo0to1`.
2. Editor's first 4 Hz tick compared against an EMPTY `lastSnap_` ->
   immediate `readInputs()` + file save of whatever cfg_ held at open;
   with the loader's preconfig that CLOBBERED the seeded slot file.
   `lastSnap_` now pinned at construction (fields are built FROM cfg_).

## Verification
- Seeded slot-0 (2 targets, 0.0.0.0:9100) + slot-3 (3 targets,
  127.0.0.1:9200): default run -> "settings slot 0: loaded 2 target(s)";
  `HEDDLE_CONTROL_SLOT=3` run -> "settings slot 3: loaded 3 target(s)";
  no phantom switch lines; both files md5-identical after the runs.
- Loader "table restored: 0 rows" is expected (loader preconfig always
  overrides cfg_ AFTER the file load — DAWs have no preconfig env).
- Build green, core tests pass, dark 0, preserve 30/30.

## Ship
MSI + 7z 20,257,240 B sha `92e41e1bfc747aeb…`, commit `9ed469a`,
emailed (probe→IMAP→Sent verified).

## Open
- Rack settings are still system-wide (chain name, auto-start...); the
  same slot approach extends to it if the user wants per-project racks.
- The state question (does Ableton return state post-0.1.22 fixes?) is
  settled by the DBG-STATE save/load pair in the next field session.
