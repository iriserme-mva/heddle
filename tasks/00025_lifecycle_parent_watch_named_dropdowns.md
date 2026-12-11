# 00025 — Host lifecycle per user spec + named target dropdowns (0.1.28)

## User report (2026-12-11, field)
"host is closing (i though i doesnt catch the event at all), but it does so
when vst UI window closes (and doesnt start again when i reopen the
window), not when plugin is deleted from Ableton lane or turned off... the
intended behavior is for host to persist if window is closed, but shuts
down when plugin is unloaded or turned off or when whole ableton is closed.
not sure if thats doable; tgt in controll should refer in current setup to
names, not the old ids"

## Lifecycle changes
- **`~BridgeEditor` bye REMOVED** (0.1.16f added it): window close no
  longer kills the chain; re-opening re-attaches to the running host.
  This was the reported bug.
- **`~BridgeProcessor` bye kept** (prepared_-gated, unchanged): plugin
  unloaded / removed / project closed -> bye -> auto-close per the rack
  checkbox (auto=1 instant, auto=0 30 s question).
- **NEW `--parent-pid` watch (host)**: the rack passes its own process id
  (= the DAW's) at launch; the host checks it at 1 Hz in timerCallback
  and closes gracefully (same path as /chain/quit: stopAll, registry
  cleanup, file log "lifecycle: parent pid N is gone (DAW closed/crashed)
  -- self-closing") when the DAW is gone — clean exit, crash OR kill.
  Covers what no bye can (a DAW that dies without destructors) and
  retires the orphan-host problem for rack launches. Manual launches
  (no flag) keep the old persist-until-quit semantics.
- **Windows liveness truth**: `OpenProcess` + `GetExitCodeProcess ==
  STILL_ACTIVE`. Handle existence alone LIES: a terminated process with
  an open handle still answers OpenProcess (zombie). Found by the first
  live test — kill-with-open-handle never fired the naive check; the
  exit-code check fixed it (host gone ~0.1 s post-kill).
- **Limitation (documented, not detectable via VST3)**: device BYPASS
  ("turned off" without removal) — the processor keeps running, so the
  host persists. If Ableton tears the device down on deactivate in some
  modes the destructor bye covers it; user field-verifies.

## Named dropdowns (control)
- `tgtItemText(k)`: target NAME when set, "t<N>" fallback; selection
  VALUE stays the 1-based row index (routing/commit untouched). Used by
  route TGT combos + the DISCOVER combo in `rebuildTargetItems()`.
- `rebuildTargetItems()` now also fires after discovery appends (names
  assigned there) and at the end of `resyncFromState()`.

## Live verification (this host, 0.1.28 builds)
- Host `--parent-pid <dummy>`; dummy killed WITH handle open (zombie
  case) -> host exited rc=0 in 0.1 s, log line present, registry clean.
- Rack loader integration: seeded `~/HeddleBridge/settings.json`
  (**key=value format, NOT JSON — JSON is the Control's format; seeding
  JSON made the rack load empty, the trap that cost two test runs**),
  autoStart=1/autoClose=1/name=LifecycleTest -> loader rack auto-started
  host pid 11312 with `--parent-pid 13736` (loader), registry
  `heddle.1221831c = 65446,11312,LifecycleTest` -> `taskkill /F` loader
  (crash simulation) -> host gone ~1 s, registry clean.
- Build green, core tests pass; dark 0; preserve 30/30.

## Ship
`dist/ship-0.1.28/heddle-0.1.28-20261211-29905a9-setup-x64.7z`
20,282,547 B, sha256 `9281695107fa84b9…`; commit `29905a9`; emailed
(probe→SMTP→IMAP→Sent).

## Discussion carry-overs
- Orphan reaping options (a)/(b)/(c) from tasks/00021: the parent watch
  implements (c)-equivalent for rack launches WITHOUT kernel objects;
  manual/foreign launches still need the host-side idle rule or nothing.
- Bypass detection: if the user wants host-close on device deactivate,
  options: processBlock-stall inference (fragile) or leave as documented.
