# 00027 — Drag-to-reorder rows + ship version-resource self-heal (0.1.30)

## User asks (2026-12-11, attended turn)
1. Q2: do control-UI edits need APPLY/save for reload to work? — ANSWERED,
   no code change: the 4 Hz tick snapshots every field and on any change
   runs readInputs -> cfg_ + storeSettingsFile (~250 ms). Reloads always
   see the edits; APPLY only re-binds the engine for LIVE effect.
2. "add another column with usual dots to drag and reorder the rows" —
   implemented (grip column).
3. Bonus: "make this cleanup or rc part of the build script, so it's
   always right in the future" — implemented (ship self-heal) and it
   earned its keep on the FIRST live run.

## Grip reorder (control)
- RouteTable: 12-column geometry — GRIP at col(0) {12,20}, all other
  columns shifted +1 (span still < 860). RowGrip (nested Component +
  SettableTooltipClient): paints the 2x3 dots, accent while a drag is
  live; mouseDown -> beginReorder(gripRowOf(this)) (pointer lookup,
  shift-safe like the x button); mouseDrag -> updateReorder (JUCE keeps
  delivering drag/up to the mouseDown component, out-of-bounds coords
  clamped via rowFromY + jlimit); mouseUp -> endReorder -> callback.
- Insertion line paints in paint() BEFORE the hover early-return.
- commitReorder: reads every row into temp ProxyRoutes (empty src ->
  "/", matching the parse rule; targetIdx raw — readInputs clamps),
  moves one, writes back via setRouteRow; renumberIndex + refreshLayout;
  status "route row moved - press APPLY to route it live"; the 4 Hz
  snapshot tick persists.
- setRouteRow now renders "/" as empty (never show the serialization —
  complements the 0.1.29 resync fix).
- pushRow creates the grip / popRow deletes it (content-owned like
  idx_). updateHover column loop 11 -> 12. Editor wires
  setReorderCallback (public; drag state stays private).
- Fork quirks: SettableTooltipClient base for setTooltip (single-arg);
  MouseEvent::source SourceType not usable in this fork (filter dropped;
  touch-drag behaves identically).
- NOT live-drag-tested headless (no UI automation); loader smoke:
  0.1.30 banner, editor opens with the column, clean close. User field-
  tests the drag.

## Ship self-heal (make_ship_pkg.py)
- Before staging: for each juceaide VST3 bundle (control/rack/smoke),
  read the inner PE FileVersion (Contents/x86_64-win/*.vst3 via
  powershell VersionInfo) and compare to the project version. Mismatch
  -> delete every build-tree JuceLibraryCode/*_resources.rc, rebuild
  that target, re-verify; still wrong -> hard fail. Raw bundles without
  a version resource (HeddleProbeAudio) are skipped (None).
- First live run: healed Control + Rack (stale 0.1.29 after the bump),
  then caught **HeddleSmokePlugin at VERSION 0.1.16 — missed by fourteen
  release bumps** (its own CMakeLists property, never in the bump list).
  Bumped at the source (0.1.30). The hard fail did exactly its job.
- Refinement (same day): the rc walk is all-of-BUILD, so after the first
  heal pass there is nothing left to delete — a later stale plugin must
  NOT hard-fail on "no rcs found"; it rebuilds anyway (juceaide
  regenerates). Fixed after the first ship run died exactly there.
- Standing lesson: the version bump list (root CMake, rack, control,
  smoke, host kBuildTag, control kBuildRevision, wxs x2) is error-prone
  by hand; the self-heal is now the enforcement layer.

## Ship
`dist/ship-0.1.30/heddle-0.1.30-20261211-6a06c3d-setup-x64.7z`
20,290,911 B, sha256 `c441541d71b15bb7…`; commit `6a06c3d`; MSI
27,164,672 B; ROUNDTRIP_OK; dark 0; preserve 30/30; emailed
(probe→SMTP→IMAP→Sent). Build green; core tests 3127/3127.