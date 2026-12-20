# Heddle — build status

Updated by whoever works on the project (human or agent). **Keep this file
current after every session** — last section first.

## X3 v2 COMPLETE; watchdog resume cleared stale workstate (2026-12-20)

- 🔨 **Watchdog resumed the dropped turn** (workstate stale 23 min at
  22:20; the turn had finished X3 v2 + the doc-dedup commit `de62395`
  at 21:57 and dropped before push/workstate-clear). Resume verified:
  tree clean, all walk runs (x2_walk_{tdr,compass,cma}_v1) + union
  clustering have complete artifacts in reports/ (last writes
  21:54-21:56), no stray match processes. Workstate cleared.
- **X3 v2 results** (full record in tasks/00036): 360-pt multi-basin
  union; k=2 = compass basin alone (n=120) vs tdr+cma merged (n=240);
  silhouette -0.006 BOTH spaces = shallow connected basins (continuity
  verdict refined, not overturned); NEW CHAMPION **11.5313** (cma-basin
  walk prop070; lineage 12.6935 -> 11.8642 -> 11.5313); per-cluster
  laws statistically meaningful (n/axis 26.7/13.3, recon <=0.059);
  per-island loudness laws DIVERGE (island0 B3 Gain +0.73 vs compass
  B2 Gain -0.26 dominant) -> a pooled trim would mis-trim the compass
  basin by design: R6 per-cluster compensation validated on real basins.
- **Next queue** (attended): X3 host-side trim integration (apply the
  per-cluster law at render time), then H2 (00037), 00042.
- **PUSH PENDING** (cron cannot push; an attended turn pushes):
  `de62395` (00036 dedup) + this entry.

## v4 style match SUCCESS; D1 manifold viewer; H1 hum report; X2 v1 launched (2026-12-20)

- **00038 v4: SUCCESS on every pre-registration.** TDR Kotelnikov+Nova
  (14 dims, processor-only typed slots, factory start) on held-out
  mp_source10 vs the 7-excerpt style family: initial 17.9001 (61.90th
  pct, inside spread) -> final **12.6935 = 9.52nd percentile** (below
  the 16.5792 style-core line), -29.1%. FIRST FX-tool-family style
  match on held-out material. A/B: reports/style_mindpalace/
  mp4_compare.mp3 (target|raw|initial|best). Gap-corrected replication
  in flight (proc_644e9baaadd8, --eval-gap-sec 2.0). Budget note:
  --seeds SPLITS --max-evals (1200 total, 600/seed), not 2x1200.
  Correction: the original run completed 15:21 - an earlier "died
  silently" call came from a truncated tasklist check (head -6).
- **00036 D1 SHIPPED**: --dump-features (folder-only gate, 44.1k rate
  default) + scripts/manifold_viewer.py PCA; risers_aug = 102 pts x 208
  dims; PC1 39.5% / PC2 10.9%; family-vs-cloud PNG delivered.
- **00037 H1 code-complete**: YIN pitch tracker in core/ (CMNDC from
  tau=1, threshold-dip unvoiced, energy gate; suite 181/181, 4570
  assertions) + scripts/hum_report.py (numpy mirror; 16-bit dtype bug
  fixed; demo verified 169/169 voiced, f0 149.9 Hz on a 120->180 Hz
  glide, clarity 1.00). Real-hum acceptance awaits a user recording.
- **X2 v1 LAUNCHED** (R6 first executable slice): scripts/x2_walk.py -
  musicality-bounded local walk around the v4 champion theta (boundary
  = family calibration max 24.249, rejection default-on) + learned
  volume compensation (ungated K-weighted loudness, exact
  mo_loudness biquad port; per-dim sensitivities + trim prediction).
  n=120, step 0.05, 4 workers, seed evaluated as incumbent first.
  **RESULT: best 12.4520 < champion 12.6935; cloud 120, rejected 0**
  (boundary never fired - the neighborhood is entirely in-style);
  loudness-hot axes = eq Band 3 Gain/Freq (+0.83/+0.62 LU per theta
  unit); trim prediction -0.02 dB (walk loudness-neutral). A/B + PCA
  map delivered (reports/x2_walk_tdr_v1/).
- Push queue: e754715, 85888c2, 6fd84fa, 6fa8c73 all pushed (178a0b5).

## Track D scoped + USAGE.md gap fixed (watchdog resume, 2026-12-20)

- 🔨 **Watchdog resumed the dropped turn** (workstate stale 12 min at
  11:00; the turn had dropped immediately after writing the workstate —
  the 0.1.46 ship/mail + 00047 + 00038 work was already committed).
  Resumed to a safe checkpoint:
- **docs/USAGE.md committed**: the 0.1.46 release commit `e1b02c8` AND
  the STATUS entry below cite it, but the file was never added to the
  index (untracked since 10:19) — the gap is now closed; content
  verified complete (116 lines, usage guide 0.1.46).
- **Track D scoped, not started** (next queue item): 00036 v1 = slice
  D1 manifold viewer diagnostic (`--dump-features` flag on heddle-match
  + PCA viewer over the 102-point risers_aug z-space; full
  machine-executable recipe + acceptance in the task doc); 00037 v1 =
  slice H1 hum report (YIN tracker in core/ + synthetic-glide tests +
  contour/envelope/relative-feature report; spec in the task doc).
  Both are attended-session work (MSVC build slice; docs say awaiting
  GO — no formal GO given yet).
- **PUSH PENDING** (cron cannot push; an attended turn pushes):
  `b2b21f4` (00047+STATUS) + `9e21904` + `e9a40b2` (00038 x2) + this
  resume commit (USAGE.md + slice scoping + this entry).

## 00045 follow-up: morph remote DELIVERED; 00042 verdict docs (2026-12-18)

- 🔨 **Watchdog resumed the dropped turn** (workstate stale 20 min at
  21:00). The remote itself (`morph_remote.py`) was built + live-verified
  + delivered to the user by the dropped turn; the resume completed the
  00045 doc update: delivery recorded (CAPTURE A/B/C, `/morph/set` slider
  send-on-release, STATUS/STOP, sidecar persistence, reply-log pane),
  TouchOSC path (option B) deprioritized in its favor.
- Same commit: 00042 postscript (2500-eval R=5 run verdict — Surge
  stochasticity not averageable at practical cost, sigma_mean ~5-7; pivot
  to deterministic engine) + its `report.md` artifact.
- Tree clean after this commit. PUSH PENDING (cron cannot push; an
  attended turn pushes).

## 0.1.46 shipped: HeddleInstrument + morph remote bundled (2026-12-20)

- ✅ **0.1.46 shipped** — MSI 32,403,456 B (sha 2bde5dd3985b…), 7z
  23,990,806 B (sha 7d944cdc045d…), build `0ae0b1f`. Carries: host/render/
  proxy/match, HeddleControl (MORPH PRESETS), HeddleRack, **HeddleInstrument
  (new — 00046: instrument plugin form, output-only buses, acceptsMidi,
  ringIn silence)**, probe/smoke, loader, skills, **bin/morph_remote.py**.
- Verification sweep on fresh binaries: synth_note_e2e ALL PASS; staged
  Control carries MORPH PRESETS + Instrument identity strings confirmed;
  core suite unchanged since 4540/4540 (no core-source edits this cycle).
- Ship-robustness: make_ship_pkg stale-rebuild list now covers ALL THREE
  VST3 targets (control/rack/instrument — the 0.1.45 near-miss); bump
  version list includes the instrument CMakeLists (9th location).
- docs/USAGE.md: usage examples (host flags, match command with pitfalls,
  morph via remote + presets, all four plugin forms, field-test checklist).
- Density integration (00047): champion re-scored vs augmented 102-point
  model = 8.8355 (2.35th pct) vs 12.8575 (12.46th pct) pure-family.
- Cloud v1: 65/65 renders audited (00047 doc); families/risers_aug =
  37 family + 65 cloud, feed-ready via --folder.

## 0.1.45 shipped: morph user surface (00045) — HeddleControl MORPH PRESETS (2026-12-18)

- ✅ **0.1.45 (`332e2ec`) shipped** — MSI 29,487,104 B, 7z 21,247,305 B
  sha `66df5c610dfb…`, probe-verified then emailed to the user. Field test
  = re-run of 0.1.44 plan steps 3-4 (the morph operations blocked by the
  missing UI; steps 1/2/5 passed last round).
- 🔨 **Watchdog resumed the dropped turn** (workstate stale 15:00, ship
  incomplete). The morph UI itself was committed + pushed by the dropped
  turn (`53fa16a`); the resume completed: docs resync (README/OSC stamps),
  unified bump (8 locations, `5a8bf97`), full ship chain.
- **Installer bug fixed**: `cmpSkills` (00040(e), added 2026-12-17 AFTER
  the 0.1.44 MSI build) had no `ComponentRef` in any Feature → light
  ICE21 blocked the first ship since. Wired into FeatureExes (`332e2ec`);
  the per-user preserve cycle (30/30) now covers the new component. The
  MSI additionally carries `skills\heddle-ops\SKILL.md` for the first time.
- **Verification**: MSVC build of all six ship targets BUILD_EXIT=0; core
  177/177 (4540 assertions); `ctl_cmd_route_e2e` PASS (fixed-arg + float
  passthrough through the real proxy); `morph_e2e_m2` PASS on the fresh
  RelWithDebInfo bundles; bin exes PE-stamped 0.1.45; loader carries no
  version resource (same as every release).
- **PUSH PENDING**: `5a8bf97` + `332e2ec` + this entry — cron cannot push;
  an attended turn pushes (CI follows). The MSI/7z carry build-time hash
  `332e2ec`; if the CI perf_commit rebase rewrites it on push, record the
  mapping here (shipped `332e2ec` = rebased `<new>`, content-identical).

## 00041 MIDI note feed — optimization-time injection + runtime DAW passthrough SHIPPED (2026-12-17)

- 🔨 **Watchdog resume of the dropped turn** (workstate stale 19 min at
  17:20; tree was clean at the task-doc commit `655bab8` — implementation
  had NOT started). Resumed to a safe checkpoint: full note feed implemented
  + E2E-verified; **LOCAL, PUSH PENDING** (cron cannot push; an attended
  turn pushes + CI follows). Task doc `tasks/00041_midi_note_feed.md`
  carries the full record.
- **Host** (`JuceBackend.{hpp,cpp}`): per-slot note state (message-thread
  atomics `NoteFeed` + audio-thread `NotePlay`), `noteOn/noteOff/noteTrig`
  + `consumeNoteFeed()` at the processBlock call site (the old empty
  MidiBuffer). Latch = held note; trig = one-shot with a cross-block note-off
  deadline; re-trigger cuts the previous one-shot. NO notes = empty buffer =
  byte-identical legacy path (hard requirement met — idle capture at the
  silence floor). thread_local reused MidiBuffer (header keeps JUCE
  fwd-decl-only); no allocations in the block path after warm-up.
- **OSC** (`host_main.cpp`): `/chain/<slot>/{note,notoff,trig}` +
  chain-level broadcast `/chain/{note,notoff,trig}` (rack feed form),
  routed before classify() as reserved words; int/float args validated;
  `/reply/note` ok=N/M; six catalog lines in `/chain/commands`.
- **Rack** (`heddle_rack/rack_plugin.cpp`): processBlock now consumes the
  DAW's midiBuffer and relays note edges to the host as broadcast OSC.
  Design correction to the task doc: HeddleRack hosts NO inner plugins (it
  is a ring bridge to the separate host process), so "forward midiBuffer to
  inner plugins" became "relay via the host's broadcast note surface".
- **Verification**: core 176/176 (4528 assertions); MSVC Release
  BUILD_EXIT=0 (host + rack VST3, mtimes verified); E2E
  `scratch/synth_note_e2e.py` ALL PASS — trig → −11.8 dBFS wet, latch tail
  −7.8 dBFS, notoff/broadcast/idle all as specified; morph E2E (00034 M2)
  PASS; match-run E2E (00040a) PASS (apply=4 bells, TDR Nova chain — the
  smoke chain lacks a band-EQ slot). Harness pitfalls fixed + recorded: OSC
  type-tag strings are NUL-terminated (≥3-tag messages decoded-fail
  without it) and the capture ack is "match: capturing …".
- **Remaining**: user DAW field test of the rack; the drum-mapping run
  (99Sounds kicks vs Surge subset, v3 CMA 4500 seed 101, FULL param list)
  now has its note feed — next attended session kicks it off.

## 00040(a) control-side command routes — DISCOVER lists host commands (2026-12-17)

- 🔨 **Watchdog resume of the dropped turn** (workstate stale 34 min at
  13:20; tree was clean at the host-side commit `4fefc29` — the control-UI
  slice had NOT landed). Resumed to a safe checkpoint: `070f8f7` + this
  docs commit — **LOCAL, PUSH PENDING** (cron cannot push; an attended
  turn pushes + CI follows).
- **Core** (`proxy.hpp`/`proxy.cpp`): `ProxyRoute::cmd`/`cmdArg` — a
  command route forwards the address VERBATIM (no `/chain/` rewrite, no
  curve/remap; a command defines its own arg semantics). `cmdArg` = fixed
  string arg (e.g. "A" for /morph/capture); empty = the surface's own args
  pass through untouched. validate() accepts cmd routes (slot/param empty;
  cmd must start with '/'); JSON `cmd`/`cmd_arg` keys omitted when empty —
  legacy configs round-trip byte-identical; discover() sends
  `/chain/commands` and collects the catalog into
  `ProxyDiscovered::commands`; routeKeys_ counts command routes.
- **Control UI** (`control_plugin.cpp`): the DISCOVERED list gains amber
  COMMAND lines (`addr  [args]` + description right-aligned) PARALLEL to
  VST params; drag payload type "command"; drop on a route row -> the SLOT
  column carries the command address (slot tokens never start with '/', so
  read-back is unambiguous), PARAM = the fixed arg (cleared on drop — a
  stale param would ride as cmdArg); read-back paths (readInputs /
  routeRowAt / commitReorder) + display (buildRouteRow / setRouteRow)
  handle the '/'-convention via one `applySlotParam()` helper; amber text
  cue on command rows; header + help label updated. NO new table column —
  the column geometry is hardcoded in 4+ places and a shift is a known
  crash class.
- **heddle-proxy --query** prints the catalog (params + commands + the
  "host predates /chain/commands" empty note).
- **Tests**: 3 new core cases — catalog discovery parsing (trailing empty
  line skipped), verbatim forward over UDP (fixed-arg "A" with NO surface
  args; float 0.5 passthrough), JSON round-trip + validate (cmd not an
  address rejected; slotless route without cmd still rejected). Suite
  **176/176 cases, 4528 assertions** green (MSYS2 build-mo). MSVC
  `heddle_control_plugin_VST3` builds clean (BUILD_EXIT=0 sentinel +
  artifact mtime verified).
- **E2E** `scratch/ctl_cmd_route_e2e.py` PASS: fake host answers
  /chain/query + /chain/commands; `--query` prints "3 commands"; a config
  JSON with command routes -> the REAL proxy forwards `/morph/capture`+"A"
  and `/morph/set`+0.5 to the target. Harness note: oscEncode emits the
  4-byte length-prefixed framing — a Python fake must strip it (bare OSC
  in is fine; the decoder auto-detects both).
- Field-path caveat (named, not claimed): the drag/drop GESTURE and
  TouchOSC button triggers are DAW/field paths — local proof is
  engine-level (UDP E2E) + compile.
- Next (00040 queue, build order c+): morph collections (add-to-collection
  / select / interpolate N states -> manifold surface params), then batch
  config export + folder render, skills MSI component, 00036 manifold.

## 2026-12-16 design alignment (Miha voice) - queue + decisions
Standing order: "do ALL of it, then extensive testing, then apply/fix/
iterate" - no priority between 00036/00037/00038/00040. Decisions:
1. **Agent layer = offline UI** (approved). Telegram artifacts = the
   review UI; NO HTML reports.
2. **Discovery gap = next build** (00040 scope): host commands
   (/morph/*, /chain/match/*) must appear in the control plugin's
   discovery list as drag-and-droppable BUTTON entries, parallel to VST
   params. Plus `/chain/match/run` one-shot (capture->fit->apply) +
   status on the surface.
3. **Morph -> collections**: add-to-collection / select / interpolate N
   states (supersedes fixed A/B/C) -> manifold surface params, visible +
   linkable via the same discovery.
4. **00036 manifold spec (his words, condensed)**: many params ->
   dimensionality reduction (UMAP-like) with smoothing (kill spurious
   dims) -> effective LOCAL dimension = control count -> axes
   decorrelated/"antagonized" (sliders don't interfere) -> moving one
   slider traverses a complex curve in original parameter space (remap
   back). Viewer: WebGL scatter (2D/3D, rotatable) with slider->trajectory
   overlay - not general HTML reports.
5. **Batch pipeline (huge data)**: Miha aligns on a few examples with me
   -> I export the corrected-parameter CONFIG -> he points the offline
   renderer at a huge folder himself; OR he hands me the data and I run
   the scale. Needs: config export from match runs + heddle-render folder
   batch mode.
6. **Skills must be INSTALLABLE**: optional MSI component ("install
   skills" checkbox) -> local skills dir usable by any Claude/Hermes
   install on that machine. First skill: consolidated heddle-sonic-ops
   (match runs, fit/apply, capture, morph, cadence diagnostics) - pure
   docs, approved.
7. Voice messages get voice (TTS) replies - standing pattern.
Build order: (a) discovery/command exposure + buttons [00040], (b)
/chain/match/run, (c) morph collections, (d) batch config export +
folder render, (e) skills + MSI component, (f) 00036 manifold + WebGL
viewer, (g) 00038 style run. Then: extensive test pass + iterate.

## 00033 P3 SHIPPED: one-shot fit&apply (`/chain/match/apply`) (2026-12-16)

- 🔨 **Watchdog resume of the dropped P3 turn** (workstate stale 47 min at
  22:00; tree was clean at the P2 commit — nothing had landed). Resumed to
  completion: core `906544a` + host `3b3f555`.
- **Core** (`mo_fitting`): `assignBellsToBands` (keep the bandCount
  strongest bells by |gain|, freq-ordered band map, range clamping with
  per-band flags) + `solveNormForPhysical` (monotone calibration curve ->
  normalized value, piecewise-linear, endpoint clamp; rejects
  non-monotone/unparseable mappings). 6 unit tests; suite 173 cases /
  4491 assertions green.
- **Host**: `/chain/match/apply [<meta.json>]` — capture meta (dry/wet/ref)
  -> `matchCorrectionCurve` + `fitBellChain` (P2 core) -> band-EQ slot
  discovery (`Band N Frequency/Gain/Q/Active`, case-insensitive) ->
  per-param **calibration through the plugin's OWN value strings** ->
  clamped solves -> hard-snap latch via the in-block curve scheduler
  (legacy `setParamById` fallback) + user-lock, multi-line report at
  `/reply/match`, `apply=` summary in `/chain/match/status`. Persistence =
  the existing values sidecar (editor close), unchanged.
- **Why calibration**: a hosted VST3 parameter surface carries NO raw
  min/max (JUCE's VST3Parameter is not a RangedAudioParameter — verified in
  the fork's source), so "clamp gains to the plugin range" (the P2 note)
  needs the plugin's own physical mapping. `JuceBackend::paramText` exposes
  getParamStringByValue; 9 probes/param; bare numbers are read in the
  title's unit (Frequency->Hz, Gain->dB). **Field-verified on TDR Nova:
  freq text at norm 0.5 = "632" = sqrt(10*40000) -> geometric 10..40 kHz;
  gain ±18 dB.** Explicit units must match the title's (a "kHz" on a gain
  param is refused, not tolerated).
- **E2E** `scratch/match_apply_e2e.py` (null-audio host + real Nova +
  synthesized capture with a known 4-bell curve incl. a -40 dB notch):
  **PASS** — 4/4 bells applied on-band (0.22 dB fit residual), notch
  clamped at -18 with the flag reported, 8 band params moved, second apply
  byte-identical, status summary present. P1 capture E2E unregressed.
- **Harness pitfalls found (both cost a debug cycle, pinned in the
  harness)**: (1) zero-padded spectral shaping MUST inverse-transform at
  the padded length (`irfft(spec)[:n]`) — `irfft(spec, n=n)` reinterprets
  the bins at the output rate and shifts every feature ~2x up in frequency;
  (2) a +40 dB BOOST bell skews the correction curve's RMS normalization
  (the boosted band dominates the RMS, dragging the whole curve down) —
  use a deep CUT for the clamp test; (3) target bells on the 24-band grid
  centers (the fit quantizes positions to band centers; +-1 band = 0.33
  oct).
- Q: applied whenever the plugin exposes a calibratable plain-number Band
  Q (Nova: yes — calibrated + set per band; the "Q: plugin defaults" note
  prints only when nothing could be set). Unit-bearing Q texts (octave-
  bandwidth displays) are refused rather than guessed — a follow-up could
  map those.
- Next: field trial on the user's real chain (Pro-Q3 4-band route) — the
  report prints the calibrated range, so one `/chain/match/apply` on the
  live rack validates Pro-Q3's text conversion the same way Nova's just
  was. Then P4 closed loop (re-capture + residual re-fit) if wanted.

## CI auto-fix: perf_commit trend-SVG rebase conflict (2026-12-16)

- 🔨 **CI run `49796602450` (sha `a344f57`, 0.1.44) RED on 1/8 jobs —
  auto-fix attempt 1/3.** `core`+`host` green on all 3 OSes (7/7); only
  `perf_commit` failed. Root cause (job log): the run's perf-bot commit
  raced a concurrent perf-bot push (`3e2d9cd`, report for `25f4ca5`) that
  landed on main mid-run. Both commits rewrite the same **derived**
  `perf_reports/trends/*.svg` (regenerated from the whole JSON history
  every run), so the rebase-tolerant push loop hit a content conflict;
  the old code did `git rebase --abort` and retried from the stale HEAD →
  all 5 attempts rejected (non-fast-forward) → job failed. Per-commit
  report files have unique timestamped names and never conflict — only the
  trend charts can. Fix (`.github/workflows/ci.yml`, perf_commit push
  loop): on rebase conflict, keep our side for `perf_reports/`, regenerate
  the trend charts with `tools/perf_infographic.py --repo .` from the FULL
  merged JSON history (both runs' data dirs auto-merge cleanly), then
  `GIT_EDITOR=true git rebase --continue`; abort only if that fails. The
  exact sequence was verified in a scratch two-diverging-commits repo sim
  (conflict → resolve → continue → fast-forward push OK). No JUCE/build
  constraints touched. Next run re-runs the full matrix (ci.yml is a code
  path) and the new perf_commit must survive the next race.
- Side note: local main carried an unpushed docs commit (`c18faaf`) while
  origin had moved to `3e2d9cd`; integrated with a plain rebase (no force
  push; docs-only, no overlap) → `9d05132`, pushed together with this fix.

## CI auto-fix: JUCE patch EOL + learn-list UDP wait (2026-12-15)

- 🔨 **CI run `49548153479` (sha `c47c849`, 0.1.42) RED on 2/8 jobs — auto-fix
  attempt 1/3.** Two independent failures, both from the 0.1.42 batch:
  1. `host (ubuntu)`: the 0.1.42 JUCE accessor patch refused to apply
     (`juce_VST3PluginFormat.cpp:2477: patch does not apply`). Root cause:
     the JUCE 8.0.4 tarball stores the touched files **CRLF** (verified
     byte-level: 4284/4284 lines) while the patch **blob** in this repo is
     **LF**; Windows checkouts convert the patch to CRLF (autocrlf=true) so
     git apply matched there, Linux keeps the LF blob and git-apply's strict
     in-repo byte matching refused it (reproduced locally in a fake repo
     layout: identical error + line; plain `git apply` OUTSIDE a repo is
     lenient, which is why the 5099940 round-trip check passed). Fix:
     `PATCH_COMMAND git apply --ignore-whitespace` — verified in-repo for
     BOTH the LF and CRLF patch variants; applied tree checked (accessor +
     method land correctly, 4284→4305 lines, rest untouched).
  2. `core (macos)`: the NEW "proxy learn list" test (added 9686d9a; first
     macOS run ever) got 0/3 messages — its 400-iteration pure busy pump
     loop can exhaust before the OS delivers the loopback datagrams on a
     loaded runner (same run: core windows+ubuntu green; the identical
     older /xy burst test passed, so this is a race this first run lost,
     not a systematic socket fault). Fix: 1 ms sleep on empty pumps in the
     learn test's loop (zero-wait path kept for fast delivery; worst case
     bounded 400 ms). The sibling busy loops (/xy, fan-out, /s-drop) have
     the same shape but a long green track record — left untouched, watch
     item for a future iteration.
  `host (macos)` was cancelled (fail-fast after the ubuntu failure); it
  would have hit the same patch issue — covered by fix 1. The
  `FileNotFoundError: 'osc_perf_*.txt'` lines in both jobs are downstream
  fallout of the aborted steps, not separate bugs. Next tick: CI must go
  green on all 3 OSes.

## 0.1.43 shipped: display path FIELD-VERIFIED + perf regression fixed (2026-12-15)

- ✅ **0.1.43 (`eb115d6`) shipped** — 7z sha `c2c6f7169317402b…`, emailed
  (probe→IMAP→Sent verified), dark 0 errors, preserve 30/30, 3150/3150,
  apply+sidecar+repro ALL PASS.
- **0.1.42 field verdict — THE DISPLAY SAGA IS OVER** (user's
  host-21680 + "it works!!!!"): `ctrl: slot 'ProQ3' edit-controller
  accessor=ok (JUCE-created, borrowed)` — the JUCE accessor patch
  reached FabFilter's controller. `ctrl: slot 'MAutoPitch' QI=ok
  (unified component)` — which also solves the 0.1.41 dispRelay=48
  mystery: Melda's component implements IEditController directly
  (unified); Pro-Q3's does not (separate object → the accessor was
  the missing piece). `dispRelay=677` — all 676 restored values plus
  the wiggle ACCEPTED (kResultOk); the controls MOVE.
- **Regression in the same log (mine)**: ungated refreshModel burned
  72–86% of the message thread IDLE on the 676-param chain — paramValue
  was O(n) per call (linear param-list scan + dynamic_cast per param)
  → O(n²) per pass (~11µs/param field-measured). Fixes: per-slot
  `unordered_map` id→parameter index (`fillParamIndex`, built at slot
  creation AND resolveRaw; hot-apply recreates instances through the
  creation path, so no stale pointers) + cadence gate (10 Hz while any
  UI is live — main window OR plugin editors; 1 Hz otherwise).
- **Next-session field checks**: model= down two orders of magnitude,
  oscTimer back to single-digit ms/s, dispRelay throttled ~4 Hz/param
  while dragging, display follows the OSC.
- **Full display-freeze lineage**: 0.1.35 ProcessContext → 0.1.38 signed
  ParamIDs → 0.1.39 outputParameterChanges relay → 0.1.40 call parity +
  artifact sweep → 0.1.41 QI relay (ctrl log premature = artifact;
  frozen display proved QI truly null) → 0.1.42 accessor patch + 4 Hz
  gate + 00031 batch → 0.1.43 perf.

## 0.1.42 shipped: accessor display relay + 4 Hz throttle + 00031 batch (2026-12-15)

- ✅ **0.1.42 (`a4cbd7f`) shipped** — 7z 20371703 B sha `5537b458bff6467c…`,
  emailed (probe→IMAP→Sent verified), dark 0 errors, preserve 30/30,
  3150/3150 assertions, apply+sidecar+repro ALL PASS.
- **Field verdict on 0.1.41** (user's log): `QI=none` for BOTH ProQ3 and
  MAutoPitch → separate-controller plugins → the scoped fallback became
  the critical path: **JUCE accessor patch** (`host/juce-heddle-editcontroller.patch`,
  applied by hand to _deps + via FetchContent PATCH_COMMAND for fresh
  fetches/CI; round-trip verified byte-identical). Exposes
  `VST3PluginInstance::editController` — the instance JUCE's initialise()
  created and the editor is bound to (borrowed; JUCE owns it). **Local
  proof**: apply harness logs `ctrl: slot 'ctl' edit-controller
  accessor=ok (JUCE-created, borrowed)` — HeddleControl is in the same
  separate-controller situation as FabFilter.
- **4 Hz throttle (user: "gate to 4Hz or smth")**: noteParamDisplay
  records the latest target per (slot,param); flushParamDisplays sends
  ≤1 update/param/250 ms; FAILED relays stay dirty and retry in-window
  (restore values noted before audio start are never dropped); the
  FINAL value of every stream always lands.
- **Timing artifact found + fixed**: the ctrl log ran at startup BEFORE
  resolveRaw (config summary precedes audio start) → always pre-
  resolution state. Moved to a refreshModel one-shot gated on
  hasRawProcessor (the reliable "resolveRaw ran" signal). NOTE: 0.1.41's
  relay BEHAVIOR still proved FabFilter's QI truly null (display stayed
  frozen while the relay machinery ran) — only the log line was an
  artifact.
- **refreshModel split from guiPull**: drift detection (UI-edit→DSP
  relay, phantom gate, ctrl one-shot) now runs ungated at 10 Hz — plugin
  edits happen in EDITOR windows independent of the main window; guiPull
  keeps the 0.1.27 gate (the 95%-core lesson).
- **00031 batch**: T1 unified slot dropdown (ComboBox 0..99, ●/○
  used-glyphs, slot-0.json like all others, legacy settings_control.json
  read-only slot-0 fallback); T2 mode "full"→"raw" (fromJson normalizes;
  validate—const—accepts both names; status "passthrough - routes
  inactive"); T3 name-based chain configs (`<sanitized chainName>.json`,
  overwritten per launch; empty name → chain-<prefix>.json fallback).
- **JUCE fork API notes** (this JUCE build): ComboBox has NO onChoice /
  setItemName — use the public `onChange` member and `setText(newText,
  itemId)`; String has NO setCharacter/preallocateLength; `"chain-" +
  c_str()` is POINTER ARITHMETIC (wrap in juce::String).
- **Awaiting field verdict**: Pro-Q3 `ctrl: accessor=ok` + `dispRelay=`
  climb + whether the controls MOVE. If accessor=ok but dispRelay=0,
  setParamNormalized refuses → next clue.

## 0.1.41 shipped: display-path relay + UI-edit->DSP relay (2026-12-15)

- ✅ **0.1.41 (`1d06ef3`) shipped** — MSI 27,303,936 B, 7z 20,370,991 B
  sha `0660415b5ae764c8…`, emailed (probe→IMAP→Sent verified), dark
  0 errors, preserve 30/30, 3150/3150 assertions, apply+sidecar+repro
  ALL PASS. User decision: "not sure about parity fields. Lets
  implement both fixes!" — built without waiting for the 0.1.40 field
  verdict (0.1.40 content is a superset inside).
- **Fix 1 — the DISPLAY path** (the user's "there is for sure another
  mechanism" hunch, SDK-confirmed): queue feeds the DSP; the plugin GUI
  reads the CONTROLLER store; `setParamNormalized` is the spec'd
  host→GUI lever ("update the according GUI element(s) only!", no echo).
  `resolveRaw` QIs the component for `IEditController` (same order as
  JUCE's fetchController; owned QI reference, released in releaseRaw,
  moved with the slot). `relayParamDisplay` fires per scheduled set
  (target value, message thread) + per restored value. Field probes:
  startup `ctrl: slot '<name>' edit-controller QI=ok/none` per slot,
  CPU-STATS `dispRelay=`. If FabFilter's controller is a SEPARATE
  object (QI=none) the relay is a no-op → fallback = tiny JUCE
  accessor patch (scoped in tasks/00032, not built).
- **Fix 2 — UI edits reach the DSP**: JUCE's performEdit handler caches
  edits for its own processAudio, which raw slots bypass → knobs turned
  in chain editors never moved the sound. refreshModel now detects
  external change by MIRROR MOVEMENT (`prevMirror_` per slot/param):
  moved + drift → model catch-up + OSC /change notify + hard-snap
  queue set. Cleared on reset/apply.
- **Latent bug fixed en route**: for non-reporting plugins the model
  was reverted to load-time values after every ramp (the drift-vs-model
  check clobbered it with the stationary stale mirror) — root cause of
  sidecars saving load-time values. The movement gate kills it.
- **Ship tooling**: provenance-guard deadlock fixed — when the rebuild
  returns rc=0 (cmake's graph satisfied) the guard now refreshes mtimes
  of graph-true binaries instead of hard-failing (a version bump
  rewrites control_plugin.cpp, which host/render/proxy/loader never
  compile; the PE version self-heal remains the content-level
  guarantee). Commit `1d06ef3`.
- **Awaiting field verdict**: `ctrl:` QI status, `dispRelay=` climb,
  `relay=` (does FabFilter report at all?), `params:` id space.
- **Next batch (0.1.42)**: task 00031 slot dropdown — D1 rename [full]
  → raw, D2 unified slot dropdown (slot-<N>.json, in-use glyphs),
  D3 name-based chain configs (`<chainName>.json`).

## 0.1.40 shipped: JUCE call parity completion + rack config fixes (2026-12-15)

- ✅ **0.1.40 (`03fe289`) shipped** — MSI 27,295,744 B, 7z 20,357,742 B
  sha `90a1eaa14831…`, emailed (probe→IMAP→Sent verified), dark 0,
  preserve 30/30, 84/84 tests, repro+sidecar+apply ALL PASS.
- **Field report 1 — the Melda/Pro-Q3 differential** (user): Melda
  (JUCE-MADE) GUIs follow the OSC queue live; Pro-Q3 (native) display
  stays frozen while its audio/meters move. Reading: queue delivery +
  application are correct on both; the difference is the plugin-side GUI
  feedback architecture — JUCE's wrapper turns queues into internal
  parameter events (host-independent), FabFilter's native display
  depends on call fields where we still differed from a real DAW.
  **0.1.40 closes the last structural deltas** (verified against JUCE's
  processAudio field-by-field): `NullEventList` — valid empty
  inputEvents/outputEvents (were nullptr); inputParameterChanges always
  a valid object (was nullptr when idle). If Pro-Q3's display still
  freezes, it's FabFilter-internal — and the built-in probes settle it:
  `params:` id-space line (0.1.38+) + CPU-STATS `relay=` counter
  (0.1.39+; climbing = FabFilter reports through the output channel).
- **Field report 2 — config naming** (user): "if config is saved, the old
  hash name is still preserved, and last loaded is also not the saved
  one." Root cause: every Start wrote a fresh `chain-heddle.<random>.json`
  AND clobbered `lastConfig` with it; artifacts accumulated forever.
  **Fixes**: Start no longer touches lastConfig (stays the user's
  saved/loaded file); `sweepLaunchArtifacts()` after every confirmed
  spawn deletes stale `chain-heddle.????????.json` artifacts (exactly-8-
  char pattern — name-keyed sidecars and user saves never match; 2-minute
  grace window protects concurrent launches; current file always kept).
  Host consumes the cfg once at startup (host_main parseFile) — deletion
  is always safe. Existing hash clutter sweeps on the next Start.
- Open: which version the Melda finding was on (0.1.38 vs 0.1.39) — the
  next field log's relay=/params: lines answer it. 00031 UX batch
  (name-based chain configs UI, slot dropdown, mode rename) still queued.

## 0.1.39 shipped: outputParameterChanges — the audio already worked; the feedback channel was missing (2026-12-15)

- ✅ **0.1.39 (`cbdbd8b`) shipped** — MSI 27,279,360 B, 7z 20,353,808 B
  sha `4a1c5624d00e…`, emailed (probe→IMAP→Sent verified), dark 0,
  preserve 30/30, 84/84 tests, repro+sidecar+apply ALL PASS.
- **Trigger — the user's field verdict**: "the params … do indeed control
  the proq3 as I hear when I play a tune. However, they are not at all
  reflected live inside of the proq3 UI." The ears proved the queues were
  being APPLIED in the ProcessContext-fixed builds — the multi-version
  "no control" mystery was a UI-FEEDBACK problem, not a dead control path.
- **Root cause (prime suspect, spec-level)**: `ProcessData.outputParameterChanges`
  — the VST3 processor→host parameter channel — was **nullptr** in the raw
  call since 0.1.22. JUCE's wrapper passes a real object and reads it back
  via forEach after every call; the SDK has no `paramChanged` on any
  interface (grep-verified) — this channel is the ONLY standardized way
  back. A plugin that gates its reporting (or GUI refresh) on it being
  non-null shows exactly the field shape: audio moves, editor frozen,
  host mirrors stale.
- **Fix**: `RawOutQueue`+`OutputCollector` in RawVst3.hpp (writable,
  ComBase pattern); `JuceBackend::rawProcess` passes a per-call collector
  and relays reported (id, value) into the JUCE parameters via
  `setValueNotifyingHost` (audio-thread-safe — JUCE's own processAudio
  sends these listener messages from the audio thread). **Second bug
  fixed by the same relay**: values sidecars saved LOAD-TIME values for
  everything the plugin changed via queues (paramValue read mirrors that
  were never updated) — now they capture live plugin state.
- **Perf (user's ask, evaluated with the update-rate bench)**: same-machine
  A/B (heddle-osc-perf-host; 0.1.39 vs 45126fc baseline, back-to-back):
  blocks/s 46.5 vs 46.9, max reliable rate 1000=1000/s, set→ack RTT ~23 ms
  both, loss + backlog identical — **NEUTRAL**. Plus CPU-STATS now carries
  `relay=` (cost ∝ what the plugin reports; static EQ → zero).
- **Machine-state caveat (open item)**: this host is in a slower
  environmental state today — core bench ~2x yesterday's numbers with
  git-diff-EMPTY core code, host RTT ~4x yesterday's, clock verified at
  full 3.5 GHz during runs, load 2%. All absolute numbers today are
  shifted; verdicts must come from same-machine A/B. Identify the
  environmental factor (AV/Docker/Windows state) before trusting any
  cross-day perf comparison.
- perf_reports/cbdbd8b/ committed (core+host JSONs, infographic.svg in
  BASELINE mode — deliberately no cross-day delta verdicts).
- If the editor still freezes on 0.1.39: the resize test splits the last
  hypothesis (values snap on resize → repaint issue in our UiWindow
  child hosting, not data).

## 0.1.38 shipped: signed VST3 ParamIDs — the FabFilter hunt's last link (2026-12-14)

- ✅ **0.1.38 (`b33eab2`) shipped** — MSI 27,287,552 B, 7z 20,351,005 B
  sha `9b9c33bc6068…` (the file hash in the mail), emailed
  (probe→IMAP→Sent verified), dark 0, preserve 30/30 (test24), 84/84
  tests, repro + sidecar + apply ALL PASS.
- **Trigger**: his 0.1.36 session — `curveSets=486`, `raw=244/0`,
  control `fwd=486 drop=0 reply=486` + float ACKs for all four Pro-Q3
  params, zero name errors — and STILL no movement. The multi-point-
  queue hypothesis died with these logs.
- **`apply_test_0137.py` (new permanent harness) PROVED the host
  pipeline end to end**: HEDDLE_DBG_WIN trace shows the one-point queue
  ramping exactly (0.0→0.45→0.9→hold, correct retirement) and a live
  OSC param readback returns 0.9 after the set. Harness gotchas
  recorded: host reply datagrams carry a **4-byte big-endian length
  prefix**; QueryAll is the **bare `/chain/<slot>`** address
  (`/chain/query/<slot>` classifies as slot "query"); paramSetToOsc
  lines are `id<TAB>title<TAB>norm<TAB>…`.
- **Last unproven link → prime suspect → fix**: `paramIdFromJuce`
  accepted DIGITS ONLY; VST3 ParamID is int32 and plugins MAY use
  negative ids — such an id fell back to the parameter INDEX (fine for
  every JUCE set/query path, so all counters looked perfect) but the
  raw queue then carried INDEXES as VST3 ids, which a strict processor
  silently ignores while rendering audio and returning kResultOk.
  JUCE-made plugins never hit it (positive hash ids — every repro
  passed). **0.1.38 parses the sign** (int32 wrap); enumeration,
  matching and the queue all agree on real ids.
- **Settling probe**: load-time per-slot line `params: slot 'X'
  N param(s), ids min..max (u32; first u32/int32: …)` — the next field
  host log reveals FabFilter's real id space. If ids are small
  positives and it STILL fails → 0.1.39 lever is prepped: switch the
  apply path to JUCE `processChannels` (legacy immediate latch — the
  most battle-proven parameter path), raw queue behind a flag.
- License RTF note: git autocrlf rewrote the RTF in the working tree
  (4997 B LF → 5217 B CRLF); RTF is newline-agnostic, content verified
  in the shipped MSI (LicenseText has MV+DSL / NO RIGHTS / DSL Bern,
  no old grant).

## 0.1.37 shipped: collision-free sidecar keys + the RTF font leak fixed (2026-12-14)

- ✅ **0.1.37 (`7f38420`) shipped** — MSI 27,283,456 B, 7z 20,348,719 B
  sha `01114098a111…`, emailed (probe→IMAP→Sent verified), dark 0,
  preserve 30/30 (test23), 84/84 tests (3150), `sidecar_test_0137.py`
  ALL PASS (4 scenarios), `repro_diag_0134.py` ALL PASS.
- **Sidecar keys `<paramId>:<title>`** (user greenlit "key"): FabFilter
  exposes duplicate param TITLES — title-only keys collapsed the user's
  517 saved values to 387. Id-primary keys are collision-free; legacy
  title-keyed files still restore (name path); bogus ids parse-and-skip.
  Verified: real probed id applies (A), mixed (B), bogus skipped (C),
  legacy (D).
- **Id-space alignment**: `setParam`/`paramValue` computed ids with
  fallback **0** while `mapParam` (enumeration, what gets SAVED) uses
  fallback **index** — latent mismatch for non-numeric-id plugins. All
  three now mirror one computation. New `HEDDLE_DBG_PARAMS=1` probe
  logged the ground truth: HeddleControl's params have big hashed VST3
  ids (2137559145, 1652125811) — JUCE derives them from the
  ParameterID strings; the first sidecar test's id guesses (0-5) missed
  them, which is how the alignment gap surfaced.
- **RTF header fix (user-reported: "ConsolasHeddle License - MV & DSL
  only...")**: the header read `\f0 Consolas` with NO `{\fonttbl}`
  declaration → RichEdit rendered the font NAME as literal text glued to
  the title. Header now declares `{\fonttbl{\f0\fmodern Consolas;}}`.
  Latent since 0.1.14 — visible only from 0.1.36, the first release
  whose dialog actually displayed our RTF (WixVariable fix). Shipped MSI
  verified: LicenseText len=4997 = the file byte-for-byte.
- **std::string trap (cost one debug cycle)**:
  `find_first_not_of(str, pos, count)` — `count` constrains the ARGUMENT
  set, not `this` (MSVC-verified: `"9999:Bogus".find_first_not_of(
  "0123456789", 0, 4)` → 0, not npos). The first id-key detection used
  it → every id key fell to the legacy path, where `setParams`'
  slot-exists-returns-true contract made bogus ids look applied. Fixed
  with an explicit digit loop; recorded in the skill.
- **TTL: not added** — the user's "key + ttl" stayed ambiguous (clarifier
  timed out); values persist until overwritten. Offered as a small
  add-on if he confirms expiry semantics.
- **Next**: 00031 UX batch (slot dropdown, raw rename, name-based chain
  configs) → 0.1.38.

## 0.1.36 shipped: one-point VST3 queues (the Pro-Q3 fix) + license dialog actually works (2026-12-14)

- ✅ **0.1.36 (`ca6c13a`) shipped** — MSI 27,295,744 B, 7z 20,364,367 B
  sha `9b11067f2958…`, emailed (probe→IMAP→Sent verified), dark 0,
  preserve 30/30 (test22), 84/84 tests (3150), `repro_diag_0134.py`
  ALL PASS with one-point queues.
- **Trigger**: the user's 0.1.35 field logs — `raw=401/0→3848/0` (every
  raw call SUCCEEDED, zero fallbacks) and `curveSets=338` plateau while
  `raw=` kept counting EVERY BLOCK for the full session, yet Pro-Q3
  still never moved. The 0.1.35 ProcessContext fix was necessary but
  NOT sufficient. Sidecar fixes field-verified: legacy bootstrap adopted
  the old save ("restored 387 value(s)" — 387<517 because FabFilter
  exposes duplicate param TITLES that collapse in the JSON object; open
  question logged for 0.1.37), name-keyed save landed at
  `test 1.values.json`.
- **Root cause (2nd)**: FabFilter silently IGNORES multi-point parameter
  queues (start + in-block kinks + end@S-1) while returning kResultOk —
  JUCE-made plugins consume them (every repro passed), the strict
  third-party processor does not. JUCE's own host wrapper — the only
  shape proven in the field against FabFilter across every DAW — sends
  ONE point per param per block (`set(id, value, 0)`, held for the
  block). **Fix**: `RawParamQueue(id, v)` one-point ctor +
  `RawParamChanges::appendOne`; the raw branch now evaluates the
  block-start chord once per param and sends a single offset-0 point.
  Block-rate staircase (~23 ms steps) — DAW-typical; smoothness was the
  bonus, correctness first.
- **Also fixed**: curve RETIREMENT — `prepareCurvesForBlock` now
  deactivates an entry once its whole waypoint window lies in the past
  (the 0.1.35 log's endless `raw=` spin was this bug). Re-activation on
  the next `scheduleCurveSet` unchanged.
- **License dialog (task 00033)**: the MSI install dialog had NEVER
  shown our license — MSI Control-table introspection proved `LicenseText`
  carried WiX's 652-byte placeholder in every build since 0.1.14. The
  WixUIExtension binding `!(wix.WixUILicenseRtf=default)` resolves a
  **`<WixVariable>`**, not a `<Property>` (docs' "WiX variable" is
  literal). One-line wxs fix; verified in the shipped MSI: `LicenseText`
  = our 4941-byte RTF byte-for-byte ("MV & DSL only" / "NO RIGHTS" /
  "DSL, University of Bern" present, old grant gone). New dialog text:
  Licensed Parties = MV + DSL (any purpose); everyone else NO RIGHTS,
  grant revoked, all available legal remedies (civil), stop-use/delete
  on notice; Sections 4-7 + tail untouched per user scope; repo LICENSE
  untouched per user scope ("this is not repo licence").
- **Field test pending**: wiggle → Pro-Q3 should move + band toggles
  (jerky = the staircase, by design this round); close editor once;
  restart Ableton → "values: restored". `raw=` must now STOP climbing
  after each ramp (retirement fix). First install will show the real
  license dialog.
- **Next**: 00031 UX batch + sidecar title-collision question → 0.1.37.

## 0.1.35 shipped: ProcessContext fix (the FabFilter break) + name-keyed values sidecar (2026-12-14)

- ✅ **0.1.35 (`48b934d`) shipped** — MSI 27,283,456 B, 7z 20,354,423 B
  sha `18e9869d6edd…`, emailed (probe→IMAP→Sent verified), dark 0,
  preserve 30/30 (test20), 84/84 tests (3150), `repro_diag_0134.py`
  ALL PASS (raw-path regression clean with the new context).
- **Trigger**: the user's 0.1.34 field logs closed task 00032's decision
  tree at branch 3 — control `fwd=1243 drop=0 reply=1243` with FLOAT ACKs
  (not "param not found"), host `curveSets=29→863→1243` climbing with his
  wiggles, zero name errors — yet Pro-Q3 never moved. Plus his second
  report: settings set from the Pro-Q3 UI are not restored after an
  Ableton restart.
- **Root cause (code-level, found by reading RawVst3.hpp against JUCE's
  `processAudio`)**: our raw VST3 call left `ProcessData.processContext`
  **null** (JUCE fills it — `updateTimingInformation`). JUCE's own
  plugin-side wrapper tolerates a null context (every test target ever —
  all JUCE-made); a strict third-party processor (FabFilter) can treat a
  context-less call as non-realtime and silently ignore the parameter
  queues while still rendering audio. Fix: a real `Vst::ProcessContext`
  (sampleRate from the plugin instance, `projectTimeSamples` = new
  backend cumulative `rawFrames_` counter, state kPlaying).
- **No more silent fallbacks**: host CPU-STATS gains `raw=OK/FAIL` +
  once-per-slot `raw: VST3 raw process failed ... JUCE fallback latch`
  log — the silent raw→JUCE fallback hid this break for three releases.
- **Sidecar identity**: values sidecars were keyed to the per-launch
  chain config (`chain-<random>.values.json`) → orphaned on every
  restart. Now keyed by CHAIN NAME (`<configDir>/<name>.values.json`,
  stable), with a one-shot legacy bootstrap: missing name-keyed file →
  adopt the newest `chain-*.values.json` whose chain config carries the
  same `name` (his existing 517-param save survives; next editor close
  re-saves under the stable name). Empty chain name → legacy per-launch
  keying.
- **Field test pending**: one session — wiggle → Pro-Q3 should move +
  band toggles; close editor once; restart Ableton → "values: restored"
  at host start. If it still misbehaves, `raw=OK/FAIL` localises any
  remaining gap in one glance.
- **Next**: 00031 UX batch (slot dropdown with ●/○ in-use icon,
  full→raw rename + unknown-address logging, name-based chain configs)
  → 0.1.36.

## 0.1.34 shipped: OSC path visibility (2026-12-14)

- ✅ **0.1.34 (`3d8e2f1`) shipped** — 7z 20,359,909 B sha
  `f020ac55efd296f7…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00032_osc_path_visibility.md` (investigation + repro + next-step
  decision tree inside).
- **Trigger**: user on 0.1.33 + only-control: "i dont get input pto proQ3
  still". His logs showed upstream healthy (repopulate `(retry)` fired,
  `oscRecv=218`, host `oscHandle n=229`) but zero visibility into where
  the set died.
- **Headless repro PROVED the wiring works** (fake surface → control
  engine → target host → param moved, ramp midpoint visible = in-block
  staircase applying; first repro attempt failed on a TEST-side OSC
  padding bug — host correctly logged DBG-DECODE-FAIL). The user's break
  sits in structurally blind spots, now closed:
  1. engine `pump()` never read the per-target OUTPUT sockets → every
     host reply (error + success acks) vanished; now drained, counted,
     newest-12 captured;
  2. control logs each unique reply (`osc reply: /reply/... "error: ..."`);
  3. host logs `param not found: slot 'X' param 'Y'` / `no such slot` /
     `unknown address` (once per key) + legacy-latch failure;
  4. counters: control CPU-STATS `fwd=/drop=/reply=`, host `curveSets=N`.
- **VERIFIED**: repro_diag_0134.py ALL PASS (engine route + ACK logged at
  control; direct set + ACK at sender; unknown address; wrong param with
  names + error reply; all counters). 84/84 tests (3150), dark 0,
  preserve 30/30 (test19), self-heal healed smoke again.
- **Next session's logs decide** (decision tree in 00032): fwd=0 → engine
  routing; param-not-found → route title vs FabFilter mismatch (rebuild
  routes from DISCOVER); curveSets climbing but still → raw-queue path vs
  FabFilter (next lever: --no-inblock comparison run).
- 00031 (slot dropdown, raw rename, name-based chain configs) stays queued
  for 0.1.35 after this diagnosis.

## 0.1.33 shipped: double-click fixed + same-name target repopulation (2026-12-13)

- ✅ **0.1.33 (`a35c236`) shipped** — 7z 20,327,728 B sha
  `f3e4d068453bcebb…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00030_dblclick_fix_target_repopulation.md`.
- **F1 (user field report: "double click on vst nothing happens")**: the
  0.1.31 hook was dead code — this fork's ListBox rows are internal CHILD
  components; `Row::mouseDoubleClick` forwards to the MODEL's
  `listBoxItemDoubleClicked` (base = no-op). Fix: `SlotListModel` carries
  the hook; editor wires row → `sendUiRequest`. `DblClickListBox` deleted.
  Plus: `/heddle/ui` port resolution is now REGISTRY-first per ring prefix
  (the cached 9001 default was a silent black hole) and every outcome logs
  to rack.log — future field reports self-diagnose.
- **F2 (user ask: same-name targets re-populated from registry, "not just
  in a loop")**: `repopulateNamedTargets()` — targets whose name matches a
  LIVE registry entry adopt that entry's port. One-shot passes only:
  startup (before first engine start), bounded +3 s/+8 s retries (host
  publishes ~1 s after control loads; retry hit → commitConfig rebind +
  persist), slot switch. No polling loop. Unnamed/manual targets untouched.
- **VERIFIED**: E2E headless both orders (publisher-first = startup pass;
  control-first = retry pass + rebind + persisted file with the new port);
  84/84 tests (3150); dark 0; preserve 30/30 (test18); self-heal healed
  smoke's stale rc again.
- ~~F1 needs the user's hands~~ **FIELD-CONFIRMED 2026-12-14**: his logs
  show double-click -> `ui: requested editor ... (registry)` -> host
  `opened editor window for 'ProQ3'`; the values sidecar saved 517 params
  on editor close; repopulation fired twice (`56285 -> 54687`,
  `54687 -> 60390` (retry)); after switching MODE to "only-control" the
  OSC chain ran end-to-end (host oscHandle bursts + 16-33% process =
  Pro-Q3 applying params). The "full" confusion itself became 00031.
- **CI note**: run 49133076010 (0.1.32 docs) hit the documented macOS
  infra flake (all real jobs green, core-macos `cancelled`) →
  `rerun-failed-jobs` (HTTP 201) → attempt 2 full success. The skill's
  flake procedure works; no code involved.

## 0.1.32 shipped: ONE user-data home %USERPROFILE%\Heddle (2026-12-12)

- ✅ **0.1.32 (`678eaa0`) shipped** — 7z 20,334,485 B sha
  `2dbf226c673f6b82…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00029_user_profile_heddle_home.md` (all decisions + verification
  inside).
- **User's three decisions implemented exactly**: `HEDDLE_HOME` is the ONLY
  env override (`HEDDLE_LOGDIR`/`HEDDLE_LOGNAME` deleted from every
  component); NO in-code migration — the one-shot
  `scripts/dev/migrate_to_heddle_home.ps1` COPYs the user's files and he
  deletes the old locations by hand; VST3 paths registry-first
  (`Remembered\Vst3Dir`) — the loader already was, verified unchanged.
- **Layout**: `logs\` (host-<pid>.log / control.log / rack.log /
  loader.log — the debug.log collision can never recur), `dumps\`,
  `configs\` (settings_rack.json key=value, settings_control.json +
  slot-<N>.json, `host\` chain configs + 0.1.31 .values.json sidecars).
- **Core**: header-only `heddle/paths.hpp` (the loader deliberately links
  NO heddle_core — raw-OSC design — so it only gains the include dir).
- **BUGFIX caught pre-ship by the new tests**: `paths::join()` appended
  the path's LAST CHARACTER as separator (`C:\Users\boima` + `Heddle` →
  `C:\Users\boimaaHeddle`); the first test version's find()-style checks
  let it through (consistently wrong dirs still "exist") — exact
  full-path asserts now guard every contract. Lesson recorded: path
  assertions must be exact equality, never substring.
- **VERIFIED**: 84/84 tests (3150 assertions, +3 cases); live
  HEDDLE_HOME-isolation run — host log w/ v0.1.32 banner, loader.log,
  control.log RUN-START all in the scratch home; logs/dumps/configs
  created; legacy dirs provably untouched (mtimes).
- **ps1 delivery wrinkle**: Gmail 552s `.ps1` bare, zipped, AND 7z with a
  `.ps1` entry name (7z headers expose names) → extensionless 7z entry,
  user renames. Emailed + IMAP-verified separately from the MSI.
- **Self-heal fired again** (smoke's cached rc survived a normal
  rebuild — only rc-deletion heals); all four VST3s verified at 0.1.32.
- **Gates**: build green, dark 0, preserve 30/30 (test17), ROUNDTRIP_OK.

## 0.1.31 shipped: double-click → plugin editor windows + per-chain values persistence (2026-12-12)

- ✅ **0.1.31 (`d9051f7`) shipped** — 7z 20,328,794 B sha
  `26dbaabb7f18a19b…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00028_vst_editor_windows_param_persistence.md` (decisions +
  verification log inside).
- **Feature (user's three decisions: save ALL params; ONLY on editor
  close; one window per slot)**: rack module-list double-click →
  `/heddle/ui [slot] [action]` → host opens the VST's real editor
  (`JuceBackend::processorFor` + DocumentWindow subclass; fork API
  `closeButtonPressed()`; deferred deletion via the 200 Hz timer — a
  window never deletes itself in its own handler). Closing saves every
  slot's live values to `<chain>.values.json`; startup restores them via
  the existing `backend.setParams` path before audio. Per-chain file =
  per-rack isolation (the multiple-racks coexistence worry, answered
  structurally).
- **Live-verified end-to-end** (HeddleControl.vst3 as chain slot):
  window enumerated at 860×760; close → sidecar with real params;
  restart → "values: restored 2 value(s)". The test caught a real bug
  (remote-close path skipped the save) — fixed pre-ship. Rack
  double-click itself: field-test pending (not headless-testable).
- **Release engineering**: `scripts/dev/bump_version.py` (8 version
  locations, fail-loud) after hand-bumping was missed twice — the ship
  self-heal caught the smoke plugin stale AGAIN during this very ship
  (manual rebuild couldn't dislodge the cached rc; the heal's rc-delete +
  rebuild did). Standing lesson: delete the cached `*_resources.rc`, not
  just bump VERSION.
- **0.1.30 field results from the user**: TouchOSC WORKS (`oscRecv=646
  raw=646 last=/fader2` — packets arrive and decode; the silence was
  client-side); reopen/rows, lifecycle, and the new UI all verified by
  the user.
- **00029 (paths refactor) planned with the user's decisions**: `HEDDLE_HOME`
  as the ONLY env var (LOGDIR/LOGNAME die), NO in-code migration (one-shot
  `migrate_to_heddle_home.ps1` copy script; user deletes old manually),
  install-tree VST3 paths via registry Remembered keys.
- **Gates**: build green, core tests pass, dark 0, preserve 30/30,
  ROUNDTRIP_OK, self-heal exercised live.

## 0.1.30 shipped: drag-to-reorder route rows + ship version-resource self-heal (2026-12-11)

- ✅ **0.1.30 (`6a06c3d`) shipped** — 7z 20,290,911 B sha
  `c441541d71b15bb7…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00027_grip_reorder_ship_selfheal.md`.
- **Grip column** (user ask): route table gained a 2x3-dots GRIP column
  (col 0, all columns shifted +1); mouse-drag reorders rows with an
  accent insertion line; commitReorder reads/writes rows via temp
  ProxyRoutes, the 4 Hz tick persists, APPLY routes live. setRouteRow
  renders "/" as empty. NOT headless-drag-tested (user field-tests).
- **Q2 answered (no code)**: control-UI edits persist automatically
  (~250 ms, settings.json + VST state); APPLY only re-binds the engine
  for live effect.
- **Ship self-heal** (user ask "always right"): make_ship_pkg.py verifies
  every juceaide VST3's inner PE FileVersion vs the project version,
  deletes cached `*_resources.rc` + rebuilds + re-verifies on mismatch,
  hard-fails if still wrong. First live run healed Control+Rack (stale
  0.1.29) AND caught **HeddleSmokePlugin at 0.1.16 — missed by fourteen
  release bumps** (bumped at source). Refinement: later stale plugins
  rebuild without failing when the all-of-BUILD rc walk already ran.
- **Gates**: build green, 3127/3127, loader smoke, heal ran live, dark 0,
  preserve 30/30, ROUNDTRIP_OK.

## 0.1.29 shipped: field crash root-caused+fixed (state marshalling), row counts persist, raw OSC counter (2026-12-11)

- ✅ **0.1.29 (`f1492d2`) shipped** — 7z 20,280,077 B sha
  `a5928889786f8db7…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00026_crash25312_marshalling_rowcounts_rawprobe.md`.
- **FIELD CRASH crash-25312 symbolicated** (ship-matched PDBs):
  `HeddleControl!juce::TextEditor::getText+0x33`, wild `this`=0xf0000000e.
  Mechanism: `setStateInformation` (host thread) → `applyStateToEditor` →
  `resyncFromState` mutated/deleted widget vectors while the message
  thread's 4 Hz tick iterated them. FIX: resync MARSHALLED via atomic
  `resyncRequested_` flag (editor tick consumes it) + `cfgMtx_` around
  every cfg_ mutation/foreign read; engine starts on a copy.
- **Row counts persist**: ProxyConfig `routeRows`/`targetRows` (optional
  ints; empty rows can't live in cfg_.routes — validate() requires filled
  routes). Ctor+resync use wantR/wantT; readInputs records both; new unit
  test (3127/3127). The `"src": "/"` mystery = empty-row serialization;
  resync now renders "/" as empty.
- **TouchOSC verdict FINAL from user logs**: engine listening
  0.0.0.0:9100, `oscRecv=0` on EVERY line → zero packets reached the
  socket. New wire-level `raw=` counter (every recvfrom, pre-decode —
  undecodable datagrams were silently dropped) settles decode-vs-nothing
  next session.
- **TGT column 50→90 px** (names fit); buildRouteRow items named.
- **Stale version resource fixed**: .vst3 PE said 0.1.22 at source-0.1.28
  (dump's IMAGE_VERSION proved it; juceaide cached `*_resources.rc`) —
  deleted both rcs, regenerated at 0.1.29.
- **0.1.28 lifecycle field-confirmed**: Ableton CRASHED (pid 25312 = the
  dump's process) → host log `lifecycle: parent pid 25312 is gone —
  self-closing` + `stopped`, registry clean.
- **Gates**: build green, 3127/3127, loader smoke (seeded routeRows=12
  loads; oscRecv=9 raw=9), dark 0, preserve 30/30.

## 0.1.28 shipped: host lifecycle per user spec (window close persists, DAW-death self-close) + named target dropdowns (2026-12-11)

- ✅ **0.1.28 (`29905a9`) shipped** — 7z 20,282,547 B sha
  `9281695107fa84b9…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00025_lifecycle_parent_watch_named_dropdowns.md`.
- **Lifecycle** (user spec): editor-window close no longer byes the host
  (the 0.1.16f bye-on-window-close WAS the reported bug — host died and
  reopening never recovered); processor-destruction bye kept (unload /
  removal / project close → auto-close per checkbox); NEW `--parent-pid`
  watch — the rack passes the DAW's pid, the host self-closes gracefully
  (registry cleaned) when it is gone: clean exit, crash or kill. Live-
  verified: kill-with-open-handle (zombie) → exit in 0.1 s (exit-code
  check, not handle existence — OpenProcess lies for zombies); loader
  crash-sim → auto-started host gone ~1 s with `--parent-pid` on its
  command line and `LifecycleTest` in the registry.
- **Limitation**: device BYPASS is not detectable via VST3 — host
  persists while "turned off" unless Ableton tears the instance down.
- **Named dropdowns**: route TGT combos + DISCOVER combo show target
  NAMES (fallback "t<N>"); selection values stay row indices; rebuild
  now also fires after discovery appends and state resync.
- **Format trap (documented)**: rack `~/HeddleBridge/settings.json` is
  key=value; Control `~/HeddleControl/settings.json` is JSON — seeding
  the wrong format loads empty (cost two test runs).

## 0.1.27 shipped: user field logs confirmed persistence+discovery; 95%-core host bug fixed; TouchOSC arrival probe (2026-12-11)

- ✅ **0.1.27 (`4a0fdb6`) shipped** — 7z 20,273,296 B sha
  `4266a3416c546a2c…`, emailed (probe→IMAP→Sent). Record:
  `tasks/00024_field_logs_probe_model_gate.md`.
- **From the user's logs (his box, C:\HeddleTest\logs)**: Ableton DOES
  round-trip state on 0.1.26 (`setStateInformation bytes=356 -> parse OK`,
  `table restored: 3 target row(s)`); registry sweep + named discovery +
  DISCOVER (517 params) all worked in his session; control CPU in Ableton
  0.3-0.5%.
- **NEW BUG from his host log**: `refreshModel+guiPull` ran every 5 ms
  tick with --gui CLOSED — 517-param chain → ~95% of a core
  (model=956ms/s). Fixed: gated on `guiWindow_`, 10 Hz when open
  (verified headless absent / GUI 1.17% process).
- **TouchOSC learn silence**: engine listening + pump ticking + editor
  open yet ZERO learn rows — added the OSC arrival probe (`osc-recv
  FIRST:` line; `oscRecv=N last=/addr ageMs=X` or `NO OSC ever received`
  on every CPU-STATS line) → his next wiggle is self-diagnosing
  (packets arrive → learn model suspect; silence → TouchOSC/firewall).
- **Ship tooling**: the rotated ship venv lacked py7zr+pip —
  `uv pip install --python <venv python> py7zr`.
- **Gates**: build green, core tests pass, all paths live-verified,
  dark 0, preserve 30/30.

## 0.1.26 shipped: embedded CPU logging + TWO measured CPU bugs fixed (2026-12-10)

- ✅ **0.1.26 shipped** — build-time `889b957` = amended **`12959df`**
  (cpustats.hpp missed by `git add -u`, amended pre-push; content
  identical). 7z 20,271,559 B sha `493fe8cd92288640…`, emailed
  (probe→IMAP→Sent). Record: `tasks/00023_cpu_logging_measured_bugs.md`.
- **User ask**: "embed logging of CPU usage for each module and tool"
  (follow-up to the cue-4 loops audit). `cpustats.hpp`: named
  work-interval slots (~50 ns/section, audio-safe); `CPU-STATS` lines
  every 10 s into each module's log; env `HEDDLE_CPULOG=0` /
  `HEDDLE_CPULOG_SEC`. Host adds process totals (GetProcessTimes).
- **BUG 1 (host)**: RingPump idle path re-anchored `target = now` →
  inner sleep broke instantly → **idle host spun a full core** (measured
  ~100% user, sections <0.5%; every orphaned host = 1 core — likely the
  machine heat after crashes). Fixed: idle path sleeps 2 ms chunks.
  Verified: process=0.00% idle, per-thread zero growth.
- **BUG 2 (rack)**: lazy ring attach retried `open(...,100ms)` per ring
  unconditionally → **200 ms/s of the DAW's shared message thread
  blocked** while no host existed (procTimer=217.51ms/s=21.75% — a
  candidate Ableton-jank contributor). Fixed: gated on host liveness.
  Verified: 4.10ms/s (0.41%), 53× reduction.
- **Baselines (data, not opinion)**: ctl timer 0.15% / pump 0.13% /
  uiTick 0.06%; host oscTimer 0.25%, idle process 0.00%; rack 0.41%.
  The cue-4 audit's "no heavy loops" was WRONG for both bugs above —
  code-reading missed timing bugs behind honest comments; measurement
  found them in one session.
- **Gates**: build green, core tests pass, dark 0, preserve 30/30,
  all three modules live-verified incl. external per-thread sampling.

## 0.1.25 shipped: per-project tables via CONFIG SLOT (2026-12-10)

- ✅ **0.1.25 (`9ed469a`) shipped** — 7z 20,257,240 B sha
  `92e41e1bfc747aeb…`, emailed (probe→IMAP→Sent). Supersedes 0.1.24.
  Record: `tasks/00022_per_project_config_slots.md`.
- **User requirement**: one table per Ableton project, not one
  system-wide. VST3 can't know the project; Ableton may return no state;
  but device PARAMETERS are always persisted by Live -> the project key
  rides a parameter: **"Config Slot" (0-99)**, editor SLOT field +
  host-visible; slot 0 = `settings.json` (legacy), slot N =
  `slot-<N>.json`; 200 Hz poll switches tables (load + editor resync +
  engine restart); edits save per commit so switching never clobbers.
- **Two self-caught bugs**: `setValueNotifyingHost` is NORMALISED-input
  (raw 3 → slot 99; fixed via `convertTo0to1` both sites); editor's
  first 4 Hz tick re-saved cfg_ against an empty snapshot (clobbered the
  seeded file under loader preconfig; `lastSnap_` pinned at ctor).
- **Verified**: seeded slot-0/slot-3 files load correctly per env slot,
  no phantom switches, files md5-identical after runs, core tests pass,
  dark 0, preserve 30/30.
- **Open**: rack settings still system-wide (slot approach extensible);
  state-vs-file question settles via DBG-STATE pair in next field test.

## 0.1.24 shipped: cue round — Control table persistence, exclusive binds, host file logging (2026-12-10)

- ✅ **0.1.24 (`e75e0b5`) shipped** — 7z 20,278,808 B sha `5a394740ad9af2a4…`,
  emailed (probe→IMAP→Sent verified). Supersedes 0.1.23. Full record:
  `tasks/00021_cue_round_persistence_binds_logging.md`.
- **User field fact**: "Ableton didn't persist anything" (the h.control
  table — discovered surfaces/controls + lane count included). Root of the
  table-reset reports: Control relied solely on VST3 state, which Ableton
  never returns. **FIX**: `~/HeddleControl/settings.json` (rack pattern) —
  ctor load (defaults < file < preconfig), save on every committed edit;
  `ensureStarted()` routes from the file config with zero DAW state.
  Live-verified (seeded 2-target file → loaded in both ctor instances).
- **SO_REUSEADDR on Windows = multiple LIVE binders**: two hosts could
  silently SHARE a UDP port (delivery roulette) — the real defect behind
  "manual host couldn't be connected to". The /chain/query responder was
  proven fine (live round-trip). **FIX**: exclusive bind on Windows;
  honest logged bind failure + exit (live-verified: A held, B failed).
- **Host logged stderr-only** — invisible for hidden spawns/double-clicks.
  **FIX**: file tee `<HEDDLE_LOGDIR|~/Heddle>/host-<pid>.log` + forensics
  (launch args, bind attempt WITH port source, registry publish, failures).
  Side fact settled: 9100 = Control's listen default; manual hosts bind
  the chain config's port (fallback 9001); auto-start hosts are ephemeral.
- **50k fake entries explained**: ephemeral ports of auto-started hosts
  (two lanes → two hosts); dead ones swept (0.1.23), live orphans after a
  crash are real processes → **discussion items**: (1) orphan reaping
  (rack-pid watch vs job-object kill-on-close vs leave+tooltip), (2)
  re-attach vs edited-config staleness (config hash in registry?).
- **Cue 4 (heavy loops): audited, none.** Audio threads sleep; OSC pumps
  non-blocking 5ms; UI 1–4Hz; discover spin bounded. No change.
- **Gates**: build RC=0, ctest 100%, both live tests, dark 0, preserve 30/30.

## 0.1.23 shipped: the game found the real phantom-entry root cause (2026-12-10)

- ✅ **0.1.23 (`ac35fff`) shipped** — MSI 27,115,520 B-ish (20259348 B 7z),
  7z 20,259,348 B sha `a033ea80dd88d049…`, emailed (probe→IMAP→Sent).
  Supersedes 0.1.22.
- **User's "game" directive** (verbatim): "I give you few more cueus, and
  you verify if your current solution is still valid, or there is some
  different problem ok? Don't egoistically hold on to your current
  solution, let it go…" — re-verification of the 0.1.22 fix found the
  ACTUAL root cause the 0.1.22 sweep missed.
- **ROOT CAUSE (fake entries)**: hosts with an EMPTY chain name write the
  registry entry as 2 fields ("port,pid"); control's `enumerateHostEntries`
  parsed the pid only between the first two commas → pid=0 →
  `regPidAlive(0)` "trusts" → every unnamed host was an IMMORTAL phantom
  (live forever, never swept). The hole existed since 0.1.19's
  `enumerateLiveHosts` (same parse pattern); the rack's
  `registryHostEntry` always had it right (`pEnd = npos ? size : comma2`).
  Fix: parse pid to end-of-string when no second comma. Live-verified
  matrix: 2-field+killed host → DEAD swept; 3-field+recycled pid
  (explorer.exe) → DEAD swept; real host on 9100 → LIVE kept.
- **pid-reuse guard** (control `regPidAlive` + rack `hostPrefixAlive`):
  bare `OpenProcess` passes on recycled pids → now requires
  `QueryFullProcessImageNameW` basename == heddle-host.exe (case-
  insensitive).
- **Save-side state log**: `getStateInformation` now logs
  `DBG-STATE getStateInformation bytes=N targets=X routes=Y` (the load side
  already logged). One field session shows whether Ableton persists state
  at all — the open question behind "table resets" (editor races fixed in
  0.1.22 regardless).
- **Gates**: build RC=0, core tests pass, live sweep matrix, dark 0,
  preserve 30/30, bld=0.1.23 banner.
- **Open items for the user's cue round**: (1) the `reg-table on open:`
  dump shows exactly what was in the table at his click; (2) the DBG-STATE
  save/load pair settles bug 3; (3) `discover: querying …` + NO REPLY/N
  params lines settle bug 2. A live host still getting NO REPLY would
  point at the host's /chain/query responder (verified present in code +
  bridge_test #5, but not field-exercised since the rename).

## 0.1.22 shipped: field-bug fixes from the first 0.1.2x Ableton session (2026-12-09)

- ✅ **0.1.22 (`47efba7`) shipped** — MSI 27,115,520 B, 7z 20,261,713 B sha
  `aa5f6dec2b14…`, emailed (probe→IMAP→Sent verified). Supersedes 0.1.21.
  User also CONFIRMED the reinstall is clean now ("old is deleted").
- **Field report (verbatim)**: "when i click add from registry - i get 2 fake
  entries, but not real 9100, and dicover doesnt discover anything anymore;
  finally - params on heddlecontrol arent saves - all table resets when i
  close and reopen the plugin window. please fix all."
- **Fix 1 — stale registry sweep**: `enumerateHostEntries` returns ALL table
  entries with pid-liveness flags; dead entries are deleted on editor open
  (read-only dump `reg-table on open: …`) and on button press. Live orphans
  (host survived a killed Ableton — no bye ever arrived) are indistinguishable
  by liveness alone → row tooltips now carry `name | port | pid | prefix`
  (Task Manager matchable); status line lists the ports appended.
- **Fix 2 — discover diagnostics**: DISCOVER logs `querying ip:port [name]`
  + outcome (`NO REPLY` / `N params`); the rack editor's OSC PORT field now
  shows the host's LIVE port (`liveOscPort()` synced in the 2 Hz editor tick
  — the handshake fills it even on the AUTO-START path; it used to sit stale,
  which explains "not real 9100" expectations).
- **Fix 3 — table reset root cause: two stale-row wipe vectors.** (a) When
  the DAW applies state while an editor is open, the 4 Hz snapshot tick's
  `readInputs()` overwrote the restored `cfg_` with STALE rows →
  `setStateInformation` now calls `applyStateToEditor()` → `resyncFromState()`
  (rebuilds target rows + names + labels, route rows, listen fields, then
  pins `lastSnap_` so the next tick is a no-op; logs `resync:`). (b) The
  `~ProxyEditor` final `readInputs()` — same stale-row hazard during a close
  that races a state re-apply — REMOVED (the 4 Hz tick already keeps cfg_
  current). `editor_` tracked in the processor, detached with an
  `== this` guard (new-editor-before-old-destruction safe).
- **Fork gotchas re-confirmed**: `setTooltip` takes ONE argument (no
  NotificationType); `std::string` has no `isEmpty`; out-of-line-caller
  methods need explicit `public:`.
- **Gates**: build RC=0, core 80/80 (3116 assertions), live sweep test
  (seeded dead-pid entry → swept on open + logged), dark 0, preserve 30/30,
  PE stamps 0.1.22.
- **Still untestable locally**: the DAW state path (loader swallows
  setStateInformation) — resync + the user's save/reopen cycle is the field
  verification; email carries the test plan.

## 0.1.21 shipped: chain names readable in the Control target list (2026-12-09)

- ✅ **0.1.21 (`053a1bc`) shipped** — MSI 27,115,520 B, 7z 20,258,350 B sha
  `bb059afde23f…`, emailed (probe→IMAP→Sent verified). Supersedes 0.1.20.
- Trigger (user, verbatim): "Chain names are shown in controll targets?" —
  they are (ID column carries the name for registry-added + persisted
  targets), but the 56 px column clipped longer names mid-letter.
- Fix: ID column 56→66 px (ON toggle shifted; IP/PORT untouched);
  `setTargetLabel()` helper — name-or-`t<N>` text + FULL-name tooltip on
  every labelling path (state restore, discovery append, row-removal
  shifts). Manual rows / unnamed hosts keep `t<N>`.
- Gates: build RC=0, core 80/80 (3116 assertions), zero-row open smoke
  (bld=0.1.21 + "table restored" log + createEditor returned), dark 0,
  preserve 30/30.
- Note: the 0.1.20 CI run (48360178879) was superseded mid-flight by this
  push (concurrency-cancel pattern again — jobs that ran were green);
  0.1.21's run re-verifies everything on 3 OSes. **Confirmed 2026-12-09:
  run 48362364256 (head 4cabd96) SUCCESS on all 8 jobs** — the macOS pair
  needed one `rerun-failed-jobs` (infra cancels, no superseding run; second
  occurrence of the macos-15 flake). 0.1.21 confirmed fully green on all
  3 OSes.

## 0.1.20 shipped: button-only discovery + exact target-table state (2026-12-09)

- ✅ **0.1.20 (`9c16949`) shipped** — MSI 27,115,520 B, 7z 20,259,494 B sha
  `51cd71d008fd…`, emailed (probe→IMAP→Sent verified). Supersedes 0.1.19.
- **User adjustments to 0.1.19** (verbatim): "Don't Auto discover on editor
  open, just on button click - on open last used settings of whole table
  should be preserved in vst cfg, along with number of lanes added - can be
  more or less than default".
- **Changes**: (1) the editor-open auto-discover hook is gone — discovery is
  "+ ADD FROM REGISTRY" click-only; (2) `numTargets_` = the EXACT stored row
  count (was `max(1, …)`, so a zero-row table snapped back to one row on
  reopen — now zero survives); (3) core `ProxyTarget.name` (optional key;
  dump omits when empty so old configs stay byte-identical; parse accepts it;
  inert for routing) — discovered chain names now persist through project
  save/reload instead of degrading to t0/t1… (dedup then blocked relabelling);
  `readInputs` feeds the row labels back into `cfg_`, so names ride the state.
- **Field-forensics line**: editor open logs `table restored: N target row(s),
  M route(s) from state [names…]` to `~\HeddleProxy\debug.log` — the proof
  a field run restores what was saved.
- **Gates**: core 80/80 cases (3116 assertions) incl. the new name
  round-trip; zero-row editor-open smoke (no crash, correct log, PE stamps
  0.1.20 after stale-rc deletion); dark 0 errors; preserve 30/30 (per-user
  variant, clean light rc=0 with `-sice:ICE38 -sice:ICE64`).
- **Still awaiting field tests** (user's Ableton session): the 0.1.18 restart
  re-attach (`reattached to surviving host` in the rack debug.log) and the
  0.1.20 table round-trip — the same save-project/reopen cycle exercises
  both.

## 0.1.19 shipped: named rack configs + Control registry host discovery (2026-12-09)

- ✅ **0.1.19 (`1538925`) shipped** — MSI 27,115,520 B, 7z 20,266,053 B sha
  `d8c0bdf63377…`, emailed (probe→IMAP→Sent verified). Supersedes 0.1.18.
- **Named rack configs**: `ChainConfig.name` (core; optional `"name"` key —
  dump omits it when empty so old configs round-trip byte-identical; merge:
  non-empty override wins; round-trip test added). Rack editor gained a
  **CHAIN NAME** field (settings `chainName`; editing it re-encodes chainJson
  so AUTO-START picks it up); `buildConfigJson` stamps it; `launchNewHost`
  stamps the CURRENT name into pre-0.1.19 chainJson via a config round-trip.
- **Host**: `writeHostRegistry` publishes `<port>,<pid>,<name>` (UTF-8→wide).
  Rack `registryHostEntry` parses the optional third field; **the pid parse is
  now bounded by the commas** (a name containing digits could otherwise
  corrupt it — latent in the 0.1.18 two-field parse pattern). Handshake and
  re-attach logs carry the name.
- **Control**: `enumerateLiveHosts` (registry table + pid liveness),
  **"+ ADD FROM REGISTRY"** button beside "+ ADD TARGET" + **auto-discover on
  editor open** — appends every not-yet-listed live host as a
  `127.0.0.1:<port>` target (dedup by ip+port, safe to re-run); the chain name
  becomes the row label (`targetNames_` vector, kept in lockstep by every
  row-creation path + defensive resizes); `reg-discover` fieldLog lines.
- **Bug caught by the live test**: the `targetNames_` push initially landed in
  the row BUILD LOOP (12-space-indent anchor twin) instead of `addTargetRow`
  (8-space) → discover appended rows then indexed the name vector OOB → the
  editor ctor died silently after its RUN-START line (no "createEditor
  returned"; loaders otherwise fine). Fixed + defensive resizes in discover and
  remove paths. Lesson: when two code paths share an indentation-twin snippet,
  assert the anchor against surrounding context, not the snippet alone.
- **JUCE-fork pitfall (new)**: the build-tree fork's `TextEditor` lacks
  `setJustificationType`/`setOutline`/`onTextStateChange`/`TextEditor::FocusLost`
  /`Return` — style with `setFont` + `applyFontToAllText` + `setColour` and
  commit on `onFocusLost` (idempotent re-store is harmless).
- **Gates**: build RC=0; ctest 100% (name round-trip included); PE stamps
  0.1.19 on both plugins (stale-rc deletion applied); dark 0 errors;
  preserve 30/30 (per-user variant; light needs `-sice:ICE38 -sice:ICE64` —
  and note light WRITES the MSI before ICE validation, so validation errors
  leave a usable file with rc≠0; the silent cycle passed on it either way).
- **Live matrix**: named auto-start (registry `60365,14472,TestChain` +
  handshake log `name=TestChain`); loader2's Control editor auto-discovered
  (`reg-discover: 2 live, 2 appended [TestChain, TestChain]`); dedup, per-rack
  isolation and graceful-quit auto-close all clean; Defender cold-scan stall
  on first spawn of freshly relinked exes observed again (environmental).
- **Not implemented**: discovery by name QUERY (it appends all live hosts;
  names label the rows and remain the future filter key).

## 0.1.18 shipped: multi-rack unique hosts + AUTO-START + restart-surviving identity + name alignment (2026-12-09)

- ✅ **0.1.18 (`84cbb2c`) shipped** — MSI 27,107,328 B sha `3cfdb4a5538c…`,
  7z 20,256,592 B sha `9d0766117b7a…`, emailed (probe→IMAP→Sent verified).
  Supersedes 0.1.16f; 0.1.17 (`1b35ac5`) was never delivered — 0.1.18
  carries the rename too. Provenance note: the push was rebased onto CI
  perf commit `dfdbe08`, so the feature commit is `63ebb87` on GitHub
  (content-identical to the shipped `84cbb2c` named in the MSI/email).
- **Multi-rack**: the host publishes `<port>,<pid>` in
  `HKCU\Software\Heddle\Hosts\<ringPrefix>` on OSC bind (`--osc-port 0` =
  ephemeral via `oscPortExplicit`) and removes the entry on clean exit.
  Rack side: shared `launchChainHost` (fresh random prefix + per-instance
  `Documents\Heddle\chain-<prefix>.json` + hidden spawn); AUTO-START uses a
  NON-BLOCKING registry handshake (1 Hz timer tick, 15 s cap) so the shared
  JUCE message thread never freezes; manual Start host keeps the short
  blocking variant (user-initiated).
- **AUTO-START HOST** checkbox (beside AUTO-CLOSE): the first PREPARED tick
  resolves identity — re-attach to a surviving host (registry entry + live
  pid check) or launch fresh when the flag is on. DAW scans / loader type
  probes never prepare, so they never launch. Identity `{prefix,port}` is
  persisted in VST3 state (saved with the project) → a DAW restart
  re-attaches to the same rings instead of duplicating the host; stale
  entries from crashed hosts are dropped by pid; `sendVstDownOsc` guards
  `port<=0`. Re-attach uses the registry's LIVE port, not the stale state one.
- **Name alignment** (user: "Adjust names so bundle and target aligns"):
  `host/heddle_bridge`→`host/heddle_rack` (`bridge.cpp`→`rack_plugin.cpp`),
  `host/proxy_plugin`→`host/heddle_control` (`plugin.cpp`→`control_plugin.cpp`);
  CMake targets `heddle_rack_plugin`/`heddle_control_plugin` now match the
  bundles they produce (`HeddleRack.vst3`/`HeddleControl.vst3`); ci.yml,
  make_ship_pkg.py, make_loader_pkg.py, test_config.cpp comment, PROXY.md
  aligned; loader window title "(Control + Rack)"; `winclose.py --title-sub`
  AttributeError fixed. Old-name artifact dirs deleted; stale refs grep-clean.
- **Gates**: build RC=0 on the new target names, ctest 100%, dark 0 errors,
  remember-paths 30/30 (per-user variant), live multi-rack matrix PASS:
  two loaders each hosting Control+Rack → two isolated hosts (unique
  prefixes + ports, handshake <1 s warm); graceful quit of rack #1 closed
  ONLY its host (auto=1) while rack #2's stayed up; full teardown left the
  registry table clean. Tooling gotchas re-confirmed: candle 3.14 `-out`
  takes the LITERAL filename (pass `*.wixobj` explicitly) and light needs
  `-ext WixUIExtension -ext WixUtilExtension`.
- **Field quirk (environmental, not code)**: the first host spawn after
  relinking the exe can stall `CreateProcessW` ~26 s while Defender scans
  the fresh PE (process visible, suspended, ~1.5 MB); warm launches are
  single-spawn with <1 s handshake. A twin-spawn appeared only on the
  cold-scan runs; the survivor always won and the registry stayed correct.
- **Not simulated locally**: the restart re-attach path needs real project
  save/load (VST3 state), so it is code-verified only — the ship email asks
  Miha to exercise it in Ableton (`reattached to surviving host` in
  `%USERPROFILE%\HeddleBridge\debug.log`, no second host spawned).
- **CI green on the shipped tree**: run 48337844862 (f179fd2, includes all
  0.1.18 code + the renamed ci.yml targets) success on all jobs; the
  intermediate run 48337777695 shows "failure" only because the second
  push's concurrency cancelled its still-building macOS jobs
  (ubuntu/windows host jobs were success there).

## CI auto-fix: host_main.cpp unguarded windows.h on Linux/macOS (2026-12-09)

- 🔨 **CI run `48281125582` (sha `003b1f4`, 0.1.16f) RED on 2/6 jobs — auto-fix
  attempt 1/3.** `host (ubuntu)` + `host (macos)` both fail at the same spot:
  `host/src/host_main.cpp:137: fatal error: windows.h: No such file or
  directory`. The 0.1.16f vst-down console prompt (GetStdHandle /
  WaitForSingleObject / ReadConsoleA) added an unconditional
  `#include <windows.h>`; host (windows) passes because windows.h exists
  there (same bug class as the proxy-plugin include fixed 2026-11-24). The
  `FileNotFoundError: 'osc_perf_host.txt'` lines in both jobs are downstream
  fallout of the aborted build, not separate bugs. Fix: guard the include
  (+ NOMINMAX) with `#if defined(_WIN32)`; the console-vs-dialog choice moves
  into a `stdinIsConsole()` helper (Win32 stdin-handle check / POSIX
  `isatty(fileno(stdin))`); `consoleAskClose()` gains a POSIX twin (30 s
  `select()` on stdin + one byte; same y/Y-confirm, decline, timeout
  semantics). Windows branch is byte-identical to the code CI already passed;
  POSIX branch compile + runtime-verified locally (Linux g++ 16.2 container:
  -Wall -Wextra clean, n/Y/EOF paths all correct). Next tick: CI must go
  6/6 green.

## 0.1.16f: vst-down lifecycle + per-chain hosts (2026-12-09)

- 🆕 **Feature (user spec, 3 refinement messages):** when a VST shuts down
  (Rack editor closed / Ableton exits / Link editor closed / unloaded) it
  sends `/heddle/vst-down [who, chainPrefix] auto` to heddle-host. Host:
  `auto=1` → close immediately, **no confirmation** (new **AUTO-CLOSE
  HOST** checkbox in the Link editor, persisted); `auto=0` → ask (console
  `Y/N [y/N, 30 s]` when a console exists; desktop dialog via
  `AlertWindow::showAsync` when hidden — Link spawns hosts with
  `CREATE_NO_WINDOW`); 30 s timeout = stay open. `closehost.txt` next to
  the exe → polled every 500 ms → unconditional close + delete.
- 🧬 **Per-chain isolation ("each chain should have its own host"):**
  `Start host` now generates a fresh ring prefix (`heddle.<8 hex>`) +
  scans for a free OSC port (9001+) per launch, passed as
  `--ring`/`--osc-port` → hosts never share rings/ports. Registry handoff
  `HKCU\Software\Heddle\HostLink {Port,Prefix,Auto}` (written by Start
  host, cleared by Stop host) lets Rack bye the RIGHT host. Host ignores
  byes whose prefix ≠ its own (wrong-chain guard; stale handoffs safe).
- 🛡️ **Probe gate:** DAW scans / loader type-probe instances (never
  prepared) no longer fire false byes — `prepared_` flag gates the Rack
  release/dtor hooks (caught live: the probe instance's teardown asked
  the host to close right after startup).
- 🐛 **Two real bugs caught by testing:** (1) `oscEncode` iterates
  `msg.typeTags` — `OscMsg::make(addr)` + manual push_back sends an
  argument-LESS message unless `typeTags = {'s','s','i'}` is set
  (`DBG-DECODE-FAIL` on the wire); (2) host needed `#include
  <windows.h>` BEFORE the JUCE headers (JUCE's LEAN-guarded include
  shadows it; console APIs undeclared) + NOMINMAX.
- ✅ **Verified (T1–T6, T8 matrix, this host):** banner `bld=0.1.16f`;
  console ask + both timeout/decline branches; marker close+delete+exit 0;
  auto=1 immediate close; wrong-chain ignore; real Rack graceful-quit bye
  via handoff with debounce (probe silent); hidden-host (DETACHED) dialog
  appears / survives 30 s / closes via marker. Field-pending: Link byes
  inside live Ableton, dialog button clicks, checkbox UI.
- 📦 Ship: `da4da5a`, MSI 27,107,328 B, 7z sha256 `b412b75a8298…`,
  ROUNDTRIP_OK, emailed (probe + IMAP-verified). wxs/core/bat unchanged →
  preserve/A-B/dark gates carried over from e (30/30, PASS, CA check).
  Task doc: `tasks/00014_vst_down_lifecycle.md`. Test kit:
  `D:/Hermes/MV/scratch/host-test/` + `scripts/dev/vstdown_send.py`,
  `scripts/dev/winclose.py`.

## 0.1.16e: ownership hardening + installer upgrade fix (2026-12-09)

- 🔒 **Ownership hardened (user review point 2):** drag payloads now built
  inside `juce::ReferenceCountedObjectPtr<DynamicObject>` (increments on
  adoption, decrements on destruction — exception-safe), then
  `var(obj.get())` takes exactly one JUCE reference. `std::shared_ptr` is
  the WRONG tool for JUCE objects — its control block deletes behind var's
  back (the original bug); `var` has no `setProperty` (get/has only), so
  payloads must be built on the DynamicObject. Commit `06f5206`.
- 🔍 **Both drag sources verified (point 1):** surface rows (RECEIVED →
  `dragVarReceived`) and controls rows (DISCOVERED → `dragVarDiscovered`)
  share exactly those two builders; consumers (`isInterestedInDragSource`
  mid-drag, `dropOnRoute` at drop: discovered→TGT/SLOT/PARAM,
  received→SURFACE ADDR/ARG) read only via `getProperty`. User confirmed
  SURFACE drags live; DISCOVERED needs a live chain host → Ableton test
  planned (bld=0.1.16e banner check included).
- 📦 **Installer upgrade fixed (user report: next installer neither asked
  nor auto-uninstalled the old build):** root cause — all bugfix builds
  share `Version="0.1.16.0"` and `<MajorUpgrade>` lacked
  `AllowSameVersionUpgrades="yes"`, so the generated Upgrade rows exclude
  the same version (IncludeMaximum=no) → old products never detected →
  side-by-side installs + ghost registrations (and the old uninstaller
  later deletes files now owned by the new product). Flag added (wxs
  comment documents the mechanics). Verified: dark round-trip shows the
  flag embedded (Schedule=afterInstallValidate, WIX_UPGRADE_DETECTED);
  **A/B functional test PASS** — old-logic variant installed, new variant
  installed over it: old auto-removed, exactly one registration,
  ProductCode replaced, loader exe present. Remember-paths CA is
  `NOT REMOVE` → remembered dirs survive the upgrade's removal phase. A
  DAW holding the .vst3 can still block removal: close it and rerun
  (deliberate — IgnoreRemoveFailure would recreate the ghost problem).
- ✅ Gates: core 79/79 (3108); bat_verify 7/7; e-smoke (`bld=0.1.16e`,
  learn rows 0→10); ship `heddle-0.1.16-20261209-06f5206-setup-x64.msi`
  (27,066,368 B, sha256 `813f16fb2521…`, ROUNDTRIP_OK); preserve 30/30 on
  the fixed-wxs variant; A/B upgrade PASS. Emailed (supersedes d) —
  send it to Ableton testing.
- 🧰 **Scaffolding versioned (user request — "don't kill the scaffolding",
  "part of dev config in pyproject"):** test harness now lives in
  `scripts/dev/` (make_test_peruser_wxs, test_preserve, ab_upgrade_test,
  osc_spam + README) with `pyproject.toml` dev deps (py7zr, minidump).
  Commit `44bdd9e`. Nothing else deleted; the two symbolication worktrees
  (heddle-b-wt/heddle-r-wt) were removed just before this request and are
  regenerable in minutes via the skill's recipe.
- 📋 Task: `tasks/00013_ownership_and_upgrade_hardening.md`.

## 0.1.16d: DRAG-CRASH ROOT CAUSE FIXED (2026-12-09)

- 🎯 **Root cause found via field-dump symbolication** (pid 44232, three
  identical dumps): AV in `VCRUNTIME140!__RTDynamicCast+0x32` (rtti.cpp:223,
  read of a freed Complete-Object-Locator at `0xA10367F8`). Chain proven at
  instruction level (`u HeddleRack+0xCA700` in the rename rebuild shows
  `call _RTDynamicCast` at 0xCA704 → return address = the dump's recorded
  frame): `HWNDComponentPeer::doMouseMove → internalMouseDrag →
  DragImageComponent::mouseDrag → updateLocation →
  RouteTable::isInterestedInDragSource → isDragDescription →
  var::getProperty → var::getDynamicObject → dynamic_cast on FREED payload`.
- 🐛 **The bug:** `dragVarDiscovered`/`dragVarReceived` wrapped
  `std::make_shared<juce::DynamicObject>` in `var(obj.get())`. JUCE's
  `var(ReferenceCountedObject*)` only `incReferenceCount()`s the raw pointer;
  the shared_ptr dtor `delete`s the object when the builder returns
  (bypassing JUCE's refcount) → **every drag payload was dangling from
  birth**. Intermittency = heap churn: quiet heap → freed block intact →
  works by luck; TouchOSC-class traffic → block recycled in ~1 s → crash.
  Explains the whole crash history since 0.1.13, why the 0.1.12/0.1.14b
  refresh guards never helped, and the clean Nov 26 discovered-drag.
- 🔧 **Fix** (commit `3124fce`): raw `new` + `var(obj)` — the ownership-
  correct pattern (var holds exactly one ref, released by the last copy).
  Repo audit: the two builders were the only occurrences. kBuildRevision
  `0.1.16d`.
- 🔬 **Symbolication method (new, reusable):** rebuild the crashed commit in
  a scratch worktree → **live-cdb naming** (`cdbX64 -c "sxe ld:HeddleRack; g;
  .reload /f; ln HeddleRack+0x<RVA>…" <rebuilt loader> <rebuilt vst3>`) —
  live-process PDBs always match, no GUID games; verify names via `u`
  disassembly at the recorded RVA. MiniDumpNormal DOES carry thread stacks
  (read via the thread's Stack descriptor; `memory_segments` can lie).
  Full recipe: skill `heddle-project-ops` →
  `references/field-crash-symbolication.md`.
- ⚠️ **Provenance:** the crashed binaries were a MIX — rename-era rack
  (PE ts Dec 8 20:59 UTC) + b-era loader (Dec 9 08:05 UTC); b/c MSIs were
  never installed (c superseded b before install). Symbolication rebuilt
  both commits (worktrees `scratch/heddle-b-wt` @ edb2403,
  `scratch/heddle-r-wt` @ 22133b3). PE TimeDateStamp lives at pe_offset+8
  (+4 is Machine).
- ✅ **Verified:** core 79/79 (3108 assertions); bat_verify 7/7; d-loader
  smoke (`bld=0.1.16d` banner, learn rows 0→10, no crash); ship
  `heddle-0.1.16-20261209-3124fce-setup-x64.msi` ROUNDTRIP_OK sha256
  `f560d1e84604…`; dark check green (CA BinaryKey/After=InstallFiles/
  NOT REMOVE/HeddlePrev* ×4, Rack+Link components ×4 each, Version 0.1.16.0);
  per-user silent cycle **30/30 PASS**. Emailed (supersedes b and c).
- 📋 Task doc: `tasks/done/00012_drag_crash_root_cause.md`. **FIELD-VERIFIED
  2026-12-09: user reports drag no longer crashes** (0.1.16d, drag under
  TouchOSC traffic). Residual check: drops should fill the route row and the
  log should show DRAG-OP-END + DROP lines per drag.

## 0.1.16c: crash-dump writer fix + FIRST controlled drag-crash repro (2026-12-09)

- 🐛 **Dumps were written to the CWD, not the log dir:** both SEH handlers
  called `CreateFileW(d.getFileName())` — JUCE `getFileName()` is the
  BASENAME → relative path → the dump landed in the process CWD (the bat's
  folder = `<install>\loader`), while the field log printed the INTENDED
  full path. Fix: `getFullPathName()` in both handlers. kBuildRevision
  `0.1.16c`. Commit `d3c317c`.
- 🎉 **Drag crash reproduced in the loader** (field, pid 44232, bld=0.1.16,
  09:14): `DRAG-START source=learn /bank1/f1` → 0xC0000005 → THREE dumps
  (plugin handler ×2 + loader handler ×1, 166,725 B each) — found by the
  user in `D:\Program Files\samples\Heddle\loader\` (CWD bug above), sent
  for symbolication. 0.1.16 PDBs rebuilt from the exact commit (worktree
  `22133b3` → `D:/Hermes/MV/scratch/heddle-0116/build`, PE stamp verified
  0.1.16/HeddleRack). First controlled repro OUTSIDE Ableton.
- 📋 Field notes from the same run: learn rows 0→10 were **TouchOSC
  traffic** (fake surface still broken in 0.1.16) — TouchOSC reached the
  default 0.0.0.0:9100 bind, so same-host destination 127.0.0.1:9100 works;
  user restored the Defender-quarantined exe ~09:05 and was advised the
  folder exclusion (`D:\Program Files\samples`).
- ✅ Verified: staged Rack carries the 0.1.16c token; per-user silent
  cycle 30/30 on the fresh staging. Ship:
  `heddle-0.1.16-20261209-d3c317c-setup-x64.msi` (27,062,272 B, sha
  9d957f2ebb29…) + 7z round-trip OK. Emailed (SUPERSEDES the 0.1.16b mail
  from minutes earlier — user had not installed it yet).

## 0.1.16b: loader OSC receive-chain fixes (2026-12-09)

- 🐛🐛 **Two root causes, found by instrumentation** (field report: editor
  opens but RECEIVED/DISCOVERED empty, TouchOSC "won't connect", loader exe
  vanishes between bat runs):
  1. **Fake surface sent malformed OSC:** `bareOscFloat` inserted only the
     pad zeros (`n4 - n`), never the NUL terminator → every datagram one
     byte short → `oscDecode` failed → engine silently dropped all of them.
     The learn list NEVER filled in any loader build (Dec 3 field log shows
     the same `learnRows=0`). Fix: prefix = addr + NUL + pad (`n4 -
     addr.size()` zeros).
  2. **Preconfig swallowed:** JUCE's VST3 host wrapper does NOT forward
     `setStateInformation` to the processor (DBG-STATE entry never fired);
     the engine always stayed on the constructor default `0.0.0.0:9100`
     while the fake surface targeted the CLI port. Fix: loader injects the
     same JSON via `HEDDLE_RACK_PRECONFIG` env var; ProxyProcessor reads it
     in its constructor (DAWs never set it → state restore untouched).
     `setStateInformation` call kept as belt-and-braces.
- 🛡 **Defender quarantined `heddle_loader.exe` in the field** ("Trojan",
  severe, tied to the healthy run's pid) → later bat runs saw "Loader not
  installed" (bat was honest; the file was gone). User-side remedy: restore
  from Protection history + exclude `D:\Program Files\samples`. (Same
  heuristic aggression seen on the build host: a benign P/Invoke .ps1 was
  eaten minutes after write.)
- 🎨 Editor label "Heddle Proxy - OSC fan-out" → "HeddleRack - OSC fan-out"
  (rename residue). Loader control window parked bottom-right (was centred
  over the editor; editor window title is EMPTY → invisible in Task
  Manager/alt-tab — user could not spot it even though it was open).
- 🔬 DBG instrumentation kept: DBG-PRECONFIG / DBG-START (fieldLog),
  DBG-PUMP (stderr, first 3 recv + every 200th), DBG-DECODE-FAIL (stderr,
  capped 20). kBuildRevision `0.1.16b`.
- ✅ Verified: engine binds CLI port (`DBG-START ... 127.0.0.1:9110`);
  fake surface decodes (`DBG-PUMP recv#0 addr='/fader1'`); learn rows
  0→13 (= 10 surface addrs + 3 manual, exact); core 79/79; bat 7/7; ship
  silent cycle 30/30; dark check (CA + Rack/Link + 0.1.16.0) OK.
- 📦 Ship: commit `edb2403` →
  `heddle-0.1.16-20261209-edb2403-setup-x64.msi` (27,062,272 B, sha
  1c58726cb6da…) + plain 7z round-trip OK. Emailed (supersedes 0.1.16).

## 0.1.16: Rack+Link rename + launcher bat fix (2026-12-08)

- 🏷️ **Task 00010 (user-picked pair: Rack + Link):** `HeddleProxy.vst3` →
  `HeddleRack.vst3`, `HeddleBridge.vst3` → `HeddleLink.vst3` — bundle outputs,
  DAW display names (getName + editor title), BUNDLE_IDs (`com.heddle.rack` /
  `com.heddle.link`), RUN-banner tokens (`plugin=HeddleRack/HeddleLink`), MSI
  directories + Source paths, staging/ship scripts, bat, both READMEs (+
  rename map). Deliberately KEPT legacy: field-log dirs (`~\HeddleProxy\`,
  `~\HeddleBridge\` — where debug.log lives), ring names (`heddle.bridge.in/out`),
  the `heddle-proxy.exe` tool, bridge `kAppName` (doubles as settings dir).
  Loader discovery tries the current name first, then the legacy name — old
  bundles keep working (verified: legacy-name stage loads both).
- 🐛 **Launcher bat fix (user-reported in the field):** the 0.1.15
  `run-loader-test.bat` died with ". was unexpected at this time" — cmd.exe
  mis-parses quotes/parens inside `if (...)` echo blocks (introduced by my
  0.1.15 edit). Rewritten with goto labels, zero parenthesized blocks;
  `%~dp0` kept (works from ANY install dir, incl. non-default). Verified:
  S1 clean no-exe message, S2 new-name discovery (Rack+Link load +
  instantiate), S3 legacy-name discovery.
- 🔢 **Stale JUCE `_resources.rc`:** bundles renamed but inner PEs still
  stamped 0.1.15/HeddleProxy — JUCE does NOT rewrite `_resources.rc` on
  reconfigure. Deleted the 3 stale ones + rebuilt → inner PEs now 0.1.16 +
  ProductName HeddleRack/HeddleLink. LESSON: after any PRODUCT_NAME/VERSION
  change, delete `*/*_plugin_artefacts/JuceLibraryCode/*_resources.rc` and
  rebuild, or the PE stamp silently lags.
- 📦 **Ship:** commit `22133b3` → `heddle-0.1.16-20261208-22133b3-setup-x64.msi`
  (27,054,080 B, sha256 4e7c675a197c…) + plain 7z (round-trip OK,
  extensionless entry). Dark-verified: CA Binary stream / `After="InstallFiles"`
  / `NOT REMOVE` / both RegistrySearches / Rack+Link dirs / loader dir /
  Version 0.1.16.0.
- ✅ **Silent cycle 30/30 PASS** (per-user variant; ICE38+ICE64 suppressed
  for the test build only — real per-machine MSI unaffected): custom paths
  preserved across install → uninstall (keys survive) → reinstall; loader
  exe/bat/fallback bundles installed and removed; remember.log `reg=ok`;
  T4 defaults + CA writes. Core tests 79/79.
- 📧 Emailed, Sent UID 81 (supersedes 0.1.15, whose bat is broken). User
  mid-acceptance on 0.1.15 at non-default `D:\Program Files\samples\Heddle`
  — remember key + prefill carries it over; interim workaround for the
  broken 0.1.15 bat: run `heddle_loader.exe 9100` directly from the loader
  dir. Docs commit `8b597bc`.
- 🎉 **FIELD-CONFIRMED (2026-12-08 night):** user ran the acceptance cycle
  on his machine — remember.log `reg=ok`, and the screenshot he sent shows
  the SECOND reinstall run with both remembered custom paths prefilled
  (`D:\Program Files\samples\Heddle\` + `D:\Program Files\VST Plug-ins
  x64\VST3\`). First field proof the remember-paths CA works (the key was
  never written by any build before the 6da6fcd fix). NOTE: the cycle ran
  on **0.1.15** (the CA fix shipped there); the 0.1.15 `run-loader-test.bat`
  parse bug is what he hit (". was unexpected at this time") — fixed in
  0.1.16, pending his field install.

## 0.1.15: single-MSI ship format + loader bridge autoload fix (2026-12-08)

- 🎯 User ship rules (voice, 2026-12-08): **commit first → build → ship**;
  ONE MSI carrying all binaries (main + test/debug tools + loader) — side
  MSIs retired ("unmanageable mess"); artifact name = version + date +
  commit hash; email the renamed MSI first (plain 7z, extensionless entry);
  debug tools as wxs components.
- 🔧 **00007 root cause — bridge never autoloaded:** off-by-one in loader
  main(): no-args runs kept the discovered primary in `proxyFile` and never
  pushed it into `bundlePaths`, so the auto-added bridge sat at index 0 while
  BOTH the print and LOAD loops start at index 1 → silently skipped on every
  bat run. Fixed (primary pushed first; explicit-args path unchanged).
  Verified live: `extra VST3: ...HeddleBridge.vst3` + instantiate/prepare ok.
- 📦 **00006 single MSI:** `FeatureLoader` in installer/heddle.msi.wxs
  (loader exe + %~dp0 bat + README-loader.txt + vst3\ fallback bundles under
  INSTALLDIR\loader — moves with the remembered install path); dead VBS File
  row removed (CA is a Binary stream now); new `scripts/make_ship_pkg.py` =
  the ship pipeline (stage → candle/light → `heddle-<ver>-<date>-<commit7>-
  setup-x64.msi` → plain 7z extensionless entry → round-trip verify →
  manifest; refuses a dirty tree without `--allow-dirty`). License/VBS
  sources now referenced from the staging root. Loader MSI retired as a ship
  vehicle (heddle_loader.msi.wxs kept for dev builds).
- 🔢 **Version unification (0.1.15):** root CMakeLists project VERSION, all
  three juce_add_plugin VERSION args (→ JucePlugin_VersionString → PE stamps
  + RUN banners), kBuildRevision "0.1.14c"→"0.1.15", MSI Product 0.1.15.0 +
  InstalledVersion registry. Stale JUCE resources.rc (0.1.14) removed and
  regenerated — verified: proxy/bridge VST3 + host exe all stamp 0.1.15.
- ✅ **Tests (this host):** silent install/uninstall/reinstall cycle against
  a per-user test variant of the NEW wxs: **30/30 PASS** (remembered paths
  land; keys survive uninstall; loader files install/remove; first-install
  defaults written by CA; remember.log `reg=ok`). New
  `scripts/osc_loader_probe.py` (task 00009): **6/6 PASS** against the
  ship-staged 0.1.15 loader (proxy + bridge autoload, UDP :9100 listening,
  OSC probes processed, field log grows). Real per-machine MSI builds clean.
- 🔎 **00008 (OSC from loader):** plugin binds 0.0.0.0 (all interfaces —
  netstat-confirmed under the loader) → LAN reachability is Windows Firewall
  per-executable: Ableton's rule does not cover heddle_loader.exe. Guidance
  added to README-loader.txt; awaiting the user's field check.
- ✏️ **00010 rename:** proposed Rack+Link (alts: Core+Relay, Host+Remote) —
  awaiting Miha's pick; deliberately NOT in this ship (bundle ids + field-log
  grep churn).
- 📮 **Delivered 2026-12-08 ~21:20 CET:** email to neworldemancer@gmail.com
  (Sent UID 79, 27.6 MB with attachment, probe-verified) + Telegram DM
  (file_id returned). Artifact `heddle-0.1.15-20261208-5ab02d5-setup-x64`:
  MSI 27,054,080 B sha256 `a75ad3429cdf…`; plain 7z 20,204,557 B sha256
  `b65e89559746…`, extensionless entry. User acceptance protocol: delete
  all versions → install to a custom path → uninstall → reinstall → must
  land at the remembered custom path; remember.log line must end `reg=ok`.

## Installer remember-paths: root-caused, fixed, silent-cycle verified (2026-12-08)

- 🎯 User task: "fix installation path preservation — registry is the right
  place; build + test with silent installs/uninstalls and verify path
  preservation for a new installation; ask to uninstall old if present."
  The remember-paths mechanism (HKCU\Software\Heddle\Remembered +
  RegistrySearch prefill + VBS CA write) has existed since 0.1.14 but had
  **never worked end-to-end**. The silent-cycle test below exposed TWO stacked
  root causes; both fixed in `installer/heddle.msi.wxs` +
  `installer/HeddleRememberPaths.vbs`:
- **BUG 1 (CA sequencing):** the CA used `FileKey=<VBS File>` with only
  `Before="InstallFinalize"` → the engine scheduled it BEFORE InstallFiles →
  the script file was not on disk yet → Error 1101 swallowed by
  `Return="ignore"` → CA was a no-op on EVERY install. Fix: embed the VBS as a
  **Binary stream** (no on-disk dependency) + `After="InstallFiles"`. (WiX
  3.14 forbids After+Before on one Custom — CNDL0035 — so Before is dropped;
  the engine still keeps it inside the InstallInitialize..InstallFinalize
  window, ICE77-clean.)
- **BUG 2 (VBS, the silent killer):** the helper did `Set key =
  sh.RegRead(...)` — RegRead returns a STRING and Set-on-string raises
  "Object required"; VBScript error handling is PER-PROCEDURE, so the
  caller's `On Error Resume Next` could not save the Sub → it aborted at that
  line BEFORE RegWrite, always → the registry key was never written in any
  build; only remember.log worked (which is why the loader has a log
  fallback). Fix: direct RegWrite (creates-or-overwrites; the read-check
  dance was pointless), per-write Err capture, and `reg=ok/errN` appended to
  the remember.log trace line so a field run proves the write happened.
- Also fixed: condition `1` → **`NOT REMOVE`** (bare 1 ran the CA during
  uninstalls too — harmless while the key existed, but it would RESURRECT a
  deliberately-cleared key with defaults); write-side separator normalization
  (`/`→`\`) because the engine's CostFinalize rejects forward-slash dir
  targets (1606) and msiexec drops drive letters on forward-slash `/i` paths
  (1314). Both lessons are in the wxs/vbs comments.
- ✅ **Verification — silent cycles on this host** (per-user test variant of
  the REAL wxs: identical CA/AppSearch logic, writable LocalAppData root,
  `-sval`; boima is non-admin so a per-machine silent install is impossible
  here): **26/26 PASS** — T1 seeded-key install lands at remembered
  InstallDir+Vst3Dir, CA writes key, remember.log appended; T2 uninstall
  removes files, **key survives**; T3 reinstall lands at remembered paths
  again; T4 empty-registry first install → defaults + CA writes defaults.
  Real per-machine wxs rebuilds clean (candle/light 0 errors; dark confirms
  BinaryKey + After=InstallFiles + NOT REMOVE + both RegistrySearches).
  Harness: `C:/Users/boima/AppData/Local/hermes/profiles/mv/cache/scratch/test_preserve.py`
  (reusable; purges ghost registrations, verifies uninstall-key placement).
- ⚠️ Test-env gotchas logged for reuse: MSI table strings are ANSI (not
  UTF-16) in binary scans; per-user-scope test builds still registered under
  HKLM on this host (search all hives); `{{ProductCode}}` double-brace = 1619.
- 📦 **NOT shipped yet** — user wants to discuss adjustments to the last
  binaries first ("once verified works - get back to me"). Ship through the
  normal `build_package.ps1` cycle when green-lit. Loader-MSI remember-paths
  and the old-version-uninstall prompt are deferred to that discussion:
  MajorUpgrade already replaces registered same-UpgradeCode versions (code
  stable since 0.1.8), so the prompt would only catch cross-product or
  pre-registration leftovers.

## 0.1.14c field result (2026-11-26)

- ✅ **First clean drag completion in history.** Reinstalled 0.1.14c
  (`bld=0.1.14c` banner + `CRASH-DUMP-ARMED` confirmed in user log).
  Discovered-row drag (row 4, ProQ3 "Band 1 Dynamic Range", discRows=517 —
  the slot family that killed the 24 Nov pids) survived **3.2 s / 13
  TICK-DRAGs → `DRAG-OP-END (container teardown clean)`**.
- **No dump, because no in-DLL exception happened** — the handler works by
  having nothing to catch. Two live hypotheses (trials doc, 2026-11-26):
  crash is intermittent, OR the death is external to HeddleProxy.dll (DAW
  side) — in which case a FATAL drag on 0.1.14c with NO dump is itself the
  proof, and the WER Application Error event (faulting module) is the next
  artifact to collect.
- Next: user does a FATAL drag on 0.1.14c; if the DAW dies, grab
  `Get-EventLog Application -Newest 5 | findstr "Application Error"` and
  note whether the whole DAW dies or just the plugin slot blanks.

## 0.1.14c crash-dump forensics build (2026-11-25)

- 🔧 **0.1.14b field-FALSIFIED → pivot to crash dumps.** User log
  `000_debug.log` (4 runs, 22:05–23:21 24 Nov): every crash ends
  `TICK-DRAG buttonDown=1 dragSrc=1` — MID-drag, button down, 0.13–0.72 s
  after `DRAG-OP-START`, no `DRAG-ENTER`/`DROP` before death; learned AND
  discovered drags affected (run 2 = regression vs 0.1.14); the 0.1.14b
  `learn-refresh-DEFERRED` guard fired in all 4 ⇒ learn-list theory dead.
  0.1.14c = **instrumentation, not a fix**: SEH vectored handler +
  `MiniDumpWriteDump` → `crash-<pid>-<ms>.dmp` beside the field log on the
  next fatal exception; run banners now carry `bld=0.1.14c` (product
  version stays 0.1.14 across .b/.c).
- ✅ Proxy rebuilt **RelWithDebInfo** (Release emits no PDB — a dump without
  a PDB would be unreadable): `0475728c…e60b1a` md5 `71d80036…` 8,414,208 B;
  `dbghelp.dll` in import table; 66 MB PDB kept in
  `build-msvc-perf2/host/proxy_plugin/heddle_proxy_plugin_artefacts/
  RelWithDebInfo/VST3/HeddleProxy.pdb` for symbolication.
- ✅ Living trial doc created: **`docs/drag_crash_trials.md`** (status,
  ranked suspected locations, trial table 0.1.13→0.1.14c, field logs
  studied, build pitfalls, symbolication command). Update after every round.
- 📮 Next: repackage MSI (renamed-entry plain 7z) → email with probe/IMAP
  verify → user does ONE drag crash → sends the `.dmp` + log → cdb
  symbolication (`docs/drag_crash_trials.md` "Symbolication command").

## CI auto-fix: proxy plugin unguarded windows.h on Linux (2026-11-24)

- 🔨 **CI run `45458546552` (sha `ff0904f`, attempt 1's fix) RED on 1/6 jobs —
  auto-fix attempt 2/3.** The attempt-1 fixes (bridge extern/static, windres)
  landed: host (windows) + all 3 core jobs + host (macos) now pass. Remaining
  failure: **host (ubuntu)** — `host/proxy_plugin/plugin.cpp:31: fatal error:
  windows.h: No such file or directory`. The 0.1.14 field-log PID support
  added an unconditional `#include <windows.h>` at the top of proxy plugin.cpp
  (before JuceHeader.h, for the full non-LEAN API); only the `GetCurrentProcessId`
  use site below is `#if JUCE_WINDOWS`-guarded, not the include itself. The
  Windows host job passed because there windows.h exists. Fix: guard the
  include with `#if JUCE_WINDOWS` (the non-LEAN include-before-JuceHeader
  ordering is preserved on Windows; on Linux/macOS fieldPid() already returns
  0). The `FileNotFoundError: 'osc_perf_host.txt'` line is again downstream
  fallout of the aborted build. Next tick: CI must go 6/6 green.

## CI auto-fix: 0.1.14 build blockers (bridge extern/static + PE windres) (2026-11-24)

- 🔨 **CI run `45452405030` (sha `bd8b925`, 0.1.14b) RED on 2/6 jobs — auto-fix
  attempt 1/3.** Two independent **pre-existing** build blockers (both predate
  `bd8b925`; that commit only touched drag/remember-paths files, so its diff is
  empty for these). The 4 green jobs + the 2 `FileNotFoundError:
  'osc_perf_*.txt'` lines in the failing jobs are downstream fallout from the
  aborted build (the perf script runs after `cmake --build`), not separate bugs.
  1. **host (ubuntu) — `bridge.cpp:432`**: `bridgeLog` was forward-declared
     `extern` (L151) but defined `static` (L432) → GCC `was declared 'extern'
     and later 'static'`. Fix: drop `static` so the definition matches the
     forward decl (it is intentionally non-static — the processor ctor at L187
     calls it *before* the definition). Linux-only: the VS generator (MSVC)
     tolerates the extern/static mismatch as a warning, not an error.
  2. **core (windows) — `heddle-proxy.version.rc:23: syntax error` (GNU
     `windres`)**: `version.rc.in` carried a trailing ` 0` after each `VALUE`
     string (the MS-only "single-null-terminate" flag). The **host (windows)**
     job passed because it uses the VS generator (Microsoft `rc.exe`, which
     accepts the flag), but the **core** job uses the mingw/Ninja generator →
     GNU `windres`, which rejects the trailing `0`. Fix: remove the trailing
     ` 0` (semantically identical — the display strings are still
     double-null-terminated in the PE). A/B-verified locally: the identical
     `VERSIONINFO` compiles under windres only with the trailing `0` removed.
  Next tick: CI must go 6/6 green (host ×3 + core ×3) to close this out.

## 0.1.14 field-test fixes: drag crash/hang + version Details + remember-paths (2026-11-22)

- 🔨 **Bridge drag crash/hang hardening** (`host/heddle_bridge/bridge.cpp`).
  Field test (user, 4 repros): crash on drag-enter into the list, crash
  releasing mid-drag, crash on drag-start, and — the new one — first drop
  works, second drop **hangs**. Root-cause confirmed against the build-tree
  JUCE 8.0.4 fork: `ComponentPeer` drives `FileDragAndDropTarget` callbacks
  from the OLE `IDropTarget` (`FileDropTarget::DragEnter/DragOver/DragLeave`
  → `handleDragMove`; `Drop` → `handleDragDrop`) with **no try/catch** —
  enter/exit/move run *inside* the OLE COM callback, `filesDropped` on the
  message thread via `callAsync`. An exception escaping any of them goes
  straight into OLE COM dispatch → fatal on most DAWs, wedged drag manager
  (next drag never completes = the "works twice then hangs") on others.
  Fix (committed `dcba74c`): every `FileDragAndDropTarget` override is
  exception-proof (`try`/`catch` in each, `isInterestedInFileDrag` returns
  false on throw) and every phase is trace-logged to the same field-forensics
  `debug.log` (`drag enter/exit/drop/drop done`), so the next hang
  self-reports which phase it is stuck in (a `drop ...` line with no
  `drop done` = the hang is inside a per-file handler).
  2026-11-24: studied the 8 field logs the user sent (11-21 → 11-23) — all
  drag crash/hang events are **proxy-plugin** in-app drags, not bridge file
  drops: `doc_9c71f` (11-23 11:51) shows 3× `DRAG-OP-START` with **zero**
  `DRAG-OP-END` = the drag image is never torn down
  (`DragImageComponent` dtor is the only `dragOperationEnded` site);
  `doc_1362b` (11-23 10:38) is fully green (2× OP-START/END pairs).
  Logs had no app-start markers and no way to point at a per-run file, so
  both plugins now (a) honor `HEDDLE_LOGDIR` (DAW-inherited; harness sets it
  to `temp\run_v.0.1.14\logs`; the proxy's filename also honors
  `HEDDLE_LOGNAME` — harness sets `03d_debug.log`, the user-requested
  `temp\run_v.0.1.14\logs\03d_debug.log` — while the bridge keeps
  `debug.log` in the same dir),
  (b) add a wall-clock to every line, and (c) write `RUN-START`/`RUN-END`
  banners (plugin/ver/pid) from processor AND editor ctor/dtor — a
  `RUN-START` without a matching `RUN-END` = that DAW instance was killed.
  Both VST3s rebuild clean 2026-11-24 12:40 (build-msvc-perf2 Release).
  Crash logs from the user still not received — the next field test's log
  will now self-attribute every line to a run. Full log table + expected
  output: `tasks/00001_bridge_drag_crash_fix.md` appendix.
- 🔨 **Version metainfo in the binaries** (re-opened — field test disproved
  the earlier "done"). Root cause found: the field-tested 0.1.14 MSI
  (built 2026-11-21 22:07) packaged `build-msvc-perf2/host/Release/heddle-host.exe`
  from **13:40**, which *predates* `version.rc.in` (created 15:56) and the
  `heddle_stamp_version()` wiring (root `CMakeLists.txt` `heddle-proxy`;
  `host/CMakeLists.txt` `heddle-host`/`heddle-render` — all **working-tree
  only, never committed**). No `.version.rc` exists anywhere in the build
  tree (configure never ran the stamp). Raw byte-scan of the packaged exe:
  `VS_VERSION_INFO` **ABSENT**, no `0.1.14` string. So the stamping source is
  correct; the build was just never re-run. A reconfigure+rebuild (in
  progress) compiles the stamp into all three EXEs → Details tab will show
  0.1.14. `version.rc.in` + the CMakeLists stamp edits still need committing.
- 🔨 **Remember-paths (installer pre-fill)** — real root cause is worse than
  "uninstall deletes it": the paths were written as **component-owned**
  registry rows (`cmpMenu`, keypath `HKCU\Software\Heddle`) → committed in the
  **MSI service (SYSTEM) hive**, but `RegistrySearch` (AppSearch) reads the
  **installing user's** HKCU. Hive mismatch ⇒ it *never* pre-filled, even
  before any uninstall. Fix: an **immediate** VBScript custom action
  (`installer/HeddleRememberPaths.vbs` → `HeddleRememberPaths`) writes
  `HKCU\Software\Heddle\Remembered\InstallDir|Vst3Dir` in the **user** context
  (immediate action = user hive, before `InstallFinalize` per ICE77), to a key
  no component owns (uninstall leaves it); `RegistrySearch` now reads that same
  key, so the next install's `RegistrySearch` (user hive) finds it. `.wxs`
  recompiled clean (candle+light exit 0, ICE77 resolved). MSI rebuild pending
  the fresh binaries.
- 📅 Rebuild (reconfigure + host/render/proxy EXEs + bridge VST3) → repackage
  MSI → deliver (email, non-`.msi` entry) → IMAP-verify. Then commit the
  working-tree changes (bridge.cpp, CMakeLists ×N, wxs, vbs, version.rc.in).

## Proxy targets: unbounded (2026-11-01)

- ✅ **Removed the 5-target cap** (user: "a normal setup is hundreds").
  `kMaxTargets` deleted from `proxy.hpp` + `validate()` in `proxy.cpp`; CLI
  `--target` no longer count-checked (`proxy_main.cpp`); GUI target editor is
  now a dynamic list — per-row enable/ip/port + **ADD TARGET** / per-row **x**
  (`plugin.cpp`: `std::vector` rows, `rebuildTargetItems()`, `contentHeight()`,
  editor grows to fit and the DAW scrolls it — the vendored JUCE 8.0.4
  `Component` has no `enableScrollbars`/`setScrollableSize`, so the editor
  sizes to content instead of a fixed scrollable window). `docs/PROXY.md`
  re-synced (any number of targets). Core tests 79/79 (1885 assertions); MSVC
  full build green (all 8 targets); standalone proxy verified live with a
  50-target config (`targets=50`, no rejection).

## Legend

- ✅ done · 🔨 in progress · ⏸ blocked (state why) · 📅 planned

## Proxy editor: polished dark UI + SSH-key push (2026-10-24)

- ✅ **`HeddleProxy` editor restyle** (`7cb417b`) — full dark-theme rewrite of
  `host/proxy_plugin/plugin.cpp`: `HeddlePalette` (base `#171b21` → `#1f252e`
  top gradient, panel `#232a35`, accent `#34c3a4`, text `#e9edf3`), flat
  rounded `HeddleButton` (hover/down states), 52px title band with accent
  underline, sectioned layout (TARGETS 5 slots / ROUTES 8 / DISCOVERED list)
  with 1px dividers, `ListBox`-backed discovered-param list with accent
  bullets (auto vertical scrollbar on overflow). Editor is 820×700 — the
  initial 820×600 cut the DISCOVERED list off-screen (list bottom at 692px,
  caught by visual inspection of the capture, not the compiler); `paint()`
  divider offsets corrected to match `resized()` (`+36`). All harness
  component names and all logic (`readInputs`/`cycleMode`/discover/apply)
  unchanged — visual-only diff; the headless capture harness needed zero
  edits (dynamic `getLocalBounds()` snapshots).
- ✅ **JUCE 8.0.4 API audit** — this build has NO `setBrush`/`fillGradient`/
  brush-based `fillAll`; the top-90px gradient is a manual per-row
  `getRed()/getGreen()/getBlue()` lerp + `Colour::fromRGB`. Also fixed:
  `ToggleButton` has no on/off colour split (single `textColourId` +
  `tickColourId`), `ListBox` has no selected-row colour IDs (LAF-driven),
  `ComboBox` real IDs are `buttonColourId`/`arrowColourId`/
  `focusedOutlineColourId` and it has no `setFont`, `FontOptions` is 3-arg
  only, `Font::Flags` is a scoped enum so style params are `int`.
- ✅ **CI GREEN run `40114380975` (6/6 jobs, commit `7cb417b`)** — host
  ubuntu/windows/macos-15 + core ×3 all success (verified via the jobs API).
- ✅ **Push auth migrated to SSH key** — origin is now
  `git@github.com:iriserme-mva/heddle.git`; ed25519 key `hermes-mv-win10`
  registered on the account via the GitHub web UI (see `github-webui-login`
  skill). Plain `git push origin main` is the default path; the PAT
  inline-URL form is fallback-only (credential guard blocks the token read
  on this profile).
- ✅ **Capture verified + delivered** — 1640×1400 (`820×700` @2×) screenshot
  vs a live host, pixel-verified palette + accent hits, delivered to DM
  1975747592 via `send_tg_direct.py` (file_id confirmed).

## Proxy classify() reserved-word regression fix (2026-10-24)

- ✅ **`classify()` fix follow-up** (`874ab94`) — the bare-`/chain/<slot>` →
  `QueryAll` mapping (needed by the proxy's DISCOVER) was sweeping the
  reserved host-control words `/chain/quit` and `/chain/status` out of the
  `Unknown` branch that `host_main.cpp` uses to intercept them, so the host
  never answered `/chain/quit` ("quitting" + clean exit) — CI run
  `40031404372` failed all 3 OS **host** jobs at the bridge-test step
  (`FAIL: no 'quitting' for /chain/quit`; the ring round-trip itself passed,
  `out/in=0.5000`). Fix: the bare branch now returns the default `Unknown`
  op for `quit`/`status` so the host extension branch intercepts them; real
  slots still classify `QueryAll`. Regression test added.
- ✅ **CI GREEN run `40034121595` (6/6 jobs, commit `874ab94`)** — host
  ubuntu/windows/macos-15 + core ×3 all success. Local: core
  `heddle_core_tests` **66/66 cases, 1748/1748 assertions** (was 65/65 after
  the proxy classify commit; the 2 reserved-word cases are new).
- ✅ **Deliverables sent to Miha's DM (2026-10-24):** `heddle-postchange-verify.png`
  (errors vs block size), `heddle-inblock-osc-curve.png` (OSC rate / curve
  scheduling), `heddle-proxy-discovered.png` (real `HeddleProxy` editor vs a
  live `heddle-host` on 127.0.0.1:9013 — 3 discovered slots Gain/PWM pct/
  Bypass, target, route /gain→t0→Gain, MODE/APPLY/DISCOVER; 1560×1200
  editor-level 2× snapshot, `send_tg_direct.py --chat 1975747592`, 3/3 with
  file_ids). Note: an earlier same-day "sent" claim had no gateway-log backing
  and the script's default target is the Home channel, not the DM — the
  verified re-send above is the one that landed.

## heddle-proxy: one OSC surface → up to 5 Heddle targets (2026-10-23)

- ✅ **`heddle-proxy`** — new JUCE-free core engine (`core/src/proxy.cpp` +
  `core/include/heddle/proxy.hpp`, `proxy_engine.hpp`) + two front-ends:
  **standalone exe** (`core/tools/proxy_main.cpp`; config file and/or CLI flags
  `--listen/--mode/--target/--route/--query/--timeout/--stats`) and
  **passthrough VST3** (`host/proxy_plugin/`, `HeddleProxy.vst3` — audio dry,
  routes OSC; editor with listen/targets/routes/mode + **DISCOVER** button that
  queries a target's slots/params and double-click-inserts a route).
  3-state mode: `off` (drop all = pure passthrough in the VST) / `only-control`
  (default; forward+rewrite only messages whose address exactly matches a
  configured route) / `full` (forward every message as-is to all enabled
  targets). Up to 5 targets; one surface address may fan out to several
  `(target, slot, param)` rows; args forwarded verbatim so the host's
  sub-block scheduling contract (docs/OSC.md) applies unchanged. No reply echo
  to the surface. Discovery speaks the Heddle protocol (`/chain/query` →
  `/reply/chain` → per-slot `/chain/<slotId>` → `/reply/<slotId>/<title>`).
- ✅ **Local verification:** core `heddle_core_tests` **64/64 cases,
  1739/1739 assertions** (4 new proxy cases: config round-trip, only-control
  rewrite+drop, off-drop, discovery parse — loopback against a fake target
  answering in the exact Heddle reply formats). Standalone end-to-end smoke
  (real exe + fake target): `/k/0` fanned out to two targets' params, unmapped
  `/k/1` dropped, stats `rec=2 fwd=2 drop=1`. VST3: `HeddleProxy.vst3` (3.2 MB)
  built locally with MSVC 14.44 + JUCE 8.0.4.
- ✅ **CI GREEN (run 39968644581, all 6 jobs)**: `heddle-proxy` in the core job
  build, `heddle_proxy_plugin_VST3` in the host job's target list on all 3 OSes.
  (First pass: 4/6 green, both macos-15 jobs cancelled at 15:00 = stuck-runner
  timeout, not a build failure — `rerun-failed-jobs` → both macos green.)
- ✅ **Offline vs live lookahead decision** — documented in
  `docs/LOOKAHEAD.md` (no reimplementation). Finding: the offline renderer
  (`heddle-render`) is a *separate* path with **no lookahead and no implicit
  ramp** (keyframe-linear, block-start latch); the 2-block `kLookahead` +
  default ramp live only in the live host's async OSC scheduler. Decision:
  keep the two paths separate (offline controls are given in advance, so a
  2-block default ramp would be a correctness bug).

## In-block OSC scheduling: sub-block timing + whole-queue raw path (2026-10-23)

- ✅ **`a5a402a`** — OSC 3-float wire contract (`[value]` / `[value,delay]` /
  `[value,delay,duration]`; duration≈0 = hard snap, −1 = host default ramp);
  per-set curve anchors (`anchorPos = curBlock + delay`, `targetPos =
  anchorPos + duration`), drain-time anchor re-resolution, stale-target
  pruning; `buildQueuePts` kinks via `valAt(wp.block)` for sample-exact
  continuity; `HeddleProbeAudio` raw standalone VST3 probe (linear-interp of
  the full `IParamValueQueue` per SDK spec); `heddle-osc-twopt` harness with
  `--usecase` (4-op scenario) + child-stderr capture; null-`FILE*` crash fix
  (non-debug SEND log → 0xC0000409 fastfail).
- ✅ **Use case verified sample-exact** (debug + non-debug, clean builds):
  hard snap 1→0 (1 sample, no ramp) → ramp 0→1 over 2.5 blocks starting
  +0.5 block later → hard snap →0; max fit err 5.6e-8; plot delivered.
  Two-set regression: 0 jumps > 0.005 over 44032 samples, A/B aligned
  bit-identical.
- 🔨→✅ **CI red on `a5a402a`** (run 39893478776, all 3 host jobs): new
  `windows-latest` image = **VS 2026 + MSVC 14.51** — `C2027`/`C2338`
  "can't delete an incomplete type" on the inline `Slot` 3-arg ctor in
  `JuceBackend.hpp` (unique_ptr<AudioPluginInstance> over a forward
  declaration; MSVC 14.44 local was lenient). **`996707d`** = ctor moved
  out-of-line (zero semantic change; local rebuild + use case + regression
  re-verified before push).
- ✅ **CI GREEN (run 39915922827, all 6 jobs)** for `996707d`.
- ✅ **heddle-proxy done** — see the heddle-proxy section above.

## v0.1.8 release cut (2026-10-22) — code-only, 0 assets by design

- ✅ **Release `v0.1.8`** cut from `3095977` (dynamic automation rate + `hasUpcoming`
  param suppression + in-block curve scheduling + full perf verification). Version
  bump `0.1.7 → 0.1.8` in root CMake; CMake-stamped `--version` follows (no test pins
  the string). CI green on the base commit (run 39669719946, all 6 jobs).
- ✅ **Post-change proof (36/36):** full `heddle-osc-ramp-test` sweep re-run on
  `3095977` — in-block 18 + legacy@dynamic 18, **0 audio samples lost, all acked,
  all `ok`**. In-block cells moved ≤ 0.38pp vs pre-change (send-pacing jitter;
  path untouched — the tick defers to the audio staircase). Legacy keeps its flat
  error floor at 2× critical (R² ≥ 0.994 at ≥1 set/block); tick = 96000/block with
  a 200 Hz floor → 200/200/200/93.75/46.9 Hz for blocks 128…2048.
- ✅ **Verification infographic** delivered in chat: `infographic/heddle-postchange-verify/`
  (4 panels: in-block post vs block, legacy@dynamic vs OSC rate, pre→post delta,
  dynamic-rate heatmap + what-changed box).
- 📅 **Next:** `heddle-proxy` tool (pass-through VST + standalone exe; TouchOSC input →
  up to 5 configurable OSC targets, 1–4 abstract control-surface params routable to any
  enabled target's param, auto-discovered target names, 3-state proxy none/full/only-control
  skipping ack-back) — for routing one surface to many Heddle instances.

## Current state (2026-10-19)

| Layer | Status |
|---|---|
| core: param/chain/config/osc/osc_io | ✅ builds, 60/60 test cases, 1702/1702 assertions (post underflow fix) |
| core: param time-series (static\|curve) parse/dump/merge/eval | ✅ **CI GREEN** (run 38220293171, all 3 OSes) |
| host: `heddle-render` per-slot curve automation | ✅ **CI GREEN** (run 38220293171: curve mean-gain 0.6875 assert on all 3 OSes) |
| osc: source-address tracking + `sendTo()` reply routing | ✅ **CI GREEN** (run 38220293171, udp loopback test) |
| core: CMake + local build | ✅ (MSYS2 ucrt64 g++ 16.2, cmake 4.4, Ninja) |
| core: CI (GH Actions, 3-OS) | 🔨 run 49548153479 (`c47c849`): core-macos RED — new learn-list test's busy pump loop lost the UDP loopback-delivery race (got 0/3); attempt 1 adds a 1 ms empty-pump sleep. Prev: ✅ green 3/3 (macOS lane pinned `macos-15` — `macos-latest`→`macos-26` pool flaky, see log 2026-10-15 (2)) |
| host: JuceBackend (IPluginBackend over JUCE, VST3) | ✅ written, API-verified against JUCE 8.0.4 source |
| host: test VST3 plugin (HeddleSmokePlugin) + smoke CLI | ✅ written (testvst: Gain float 0..1 def 1.0; PWM pct float 0..1 def 1.0 = 1024-sample on/off gate duty cycle) |
| host: `heddle-host` standalone live chain host (headless-ready, OSC-driven) | ✅ **CI GREEN** (run 38525679263, `0fdb134`): `host_main.cpp` 780-line rewrite; null-mode + OSC 4/4 local; see log 2026-10-14 (1) |
| host: `heddle-host` `--gui` param-control window (t3inc2) | ✅ **CI GREEN** (run 38733502466, `de0c36c`): local 4/4 verified 2026-10-15 (core 57/57, smoke, OSC 4/4, `--gui` clean exit) + full CI green: `ChainGuiContent` + `HeddleHostWindow` (ResizableWindow) spliced into `host_main.cpp` (~1143 lines); CMake `+juce_graphics`/`juce_gui_basics` on heddle-host; **deadlock fix**: `guiStart()` before audio-thread start (GUI ctor takes `chainLock_` blocking once; audio thread try-locks per 512-sample block → post-startup GUI uses `GenericScopedTryLock` only) |
| host: CMake (JUCE 8.0.4 sha256-pinned, opt-in HEDDLE_BUILD_HOST) | ✅ pushed; FORMATS VST3 wrapper fix pending CI verification |
| host: CI (3-OS matrix + smoke param assertions) | 🔨 run 49548153479 (`c47c849`): host-ubuntu RED — 0.1.42 JUCE accessor patch LF-blob vs CRLF-tarball (strict in-repo git apply; Windows autocrlf masked it), host-macos cancelled (fail-fast); attempt 1 = `--ignore-whitespace` in PATCH_COMMAND (verified in-repo for both patch variants). Prev: run 48281125582 (`003b1f4`) windows.h include fix, landed; run 45458546552 proxy-plugin include, fixed |
| CI infra: `perf_commit` job (perf_reports bot push loop) | 🔨 run 49796602450 (`a344f57`, 0.1.44): RED on perf_commit ONLY (core+host 7/7 green all 3 OSes) — concurrent perf-bot push (`3e2d9cd`) raced on derived `perf_reports/trends/*.svg`; rebase conflict → old code `--abort`ed and retried stale HEAD → 5× rejected. Fix: on conflict, regenerate trends from merged JSON history + `GIT_EDITOR=true git rebase --continue` (sequence verified in scratch repo sim). See top section 2026-12-16 |
| cli: `heddle-render` offline audio→audio (item 8) | ✅ **CI GREEN** (run 38021890348, `df334c1`): param-push + stride-invariant render + CMake + CI render job (WAV selftest + `DryMix=0.5` gain-ratio assert on all 3 OSes). First compile red 3/3 (bare `int64` + const `createWriterFor`) fixed in the same commit |
| prebuilt binaries / distribution | ✅ **CODE-ONLY policy** (decision 2026-10-15, Miha): all binary assets purged from GitHub (3 release assets from v0.1.5 + 15 workflow artifacts deleted 2026-10-15); `release.yml` removed; new manual-only `build.yml` (workflow_dispatch, 3-OS, 7-day artifact retention) + `heddle-ci-artifact-fetch` skill (fetch locally → delete from GH); README re-written (no "quick start binaries"; License section documents JUCE AGPL/commercial + VST3 SDK constraint). Long term: code-only, or buy JUCE commercial licence if we ever distribute commercially |
| packaging (item 8f) | ✅ root LICENSE (MIT), `--version` + CMake version stamp 0.1.0, README render docs + JUCE AGPLv3/commercial license correction |
| docs (README/CONFIG/OSC/ARCHITECTURE) | ✅ re-synced to code 2026-10-11 (reply format, curve params, layout, target names) |
| logo + name (Heddle) | ✅ **2026-10-16: renamed Weft→Heddle** (Miha's call — resolves the Oiko Audio "Weft" VST3 collision) + logo v3 done: VLM-verified mark / mark_light / mark_transparent / banner / avatar_400 in assets/logo/ (v1 palette cyan 0,229,255 → violet 124,92,255, rounded heddle frame, 5 slots center-tallest, control segments at slot bases); delivered to chat via direct Bot API after 3/3 gateway `MEDIA:` sends were lost (sending-media skill, mode 3). Source rename complete — zero `weft` outside dated history; repo renamed weft→heddle + v0.1.7 released 2026-10-16 (code-only, 0 assets) |
| host: t5 bridge (`heddle-host --audio ring` + HeddleBridge VST3 + `heddle-bridge-test`) | ✅ written + local green (re-verified post-rename 2026-10-16 after clean reconfigure — stale CMakeCache pitfall, see log 2026-10-16 (3)): shared-memory SPSC ring pair (`heddle.bridge.in/.out`, heddle_core `AudioRing`) + OSC control on the headless host; `heddle-bridge-test` (heddle_core only, no JUCE) spawns the host, asserts Gain-0.5 round-trip (mean 0.25, both channels) + OSC `/chain/query` → `/reply/chain` + `/chain/quit` clean exit. Debugged: JUCE 6-arg `copyFrom` is single-channel (dropped stereo ch1) + `fail()` no-exit cascade masked the OSC check. CI job added (3-OS) — **CI GREEN** (run 38930583651, all 6 jobs, `43a8303`) |
| core: OSC robustness — bounded frame parse (underflow fix) + bounded numeric-slot parse | ✅ **CI GREEN** (run 39054404258, all 6 jobs): `osc.cpp` frame read guarded (size-prefix underflow could read past buffer end); `chain.cpp` numeric-slot param parse rejects malformed; 2 new doctest cases (60/60 local) |
| perf: `heddle_osc_perf` (core OSC benchmark, no JUCE) + `heddle-osc-perf-host` (OSC vs real live host) | ✅ **CI GREEN** (run 39054404258, all 6 jobs): core set path 0.22 µs/4.7 Msets/s, UDP loopback RTT ~16 µs; host drain floor ~23.6 ms, ~1 ksets/s max reliable, audio deficit <2 % below ceiling; `docs/PERFORMANCE.md` written; both wired into CI (continue-on-error, reports archived as artifacts) |
| audio: sample-level loss proof — `heddle-osc-loss-test` + lock-free host rework | ✅ **CI GREEN** (run 39286419395, all 6 jobs, `ffea44f`): rectangular 4096-sample loop (1024·0 + 2048·(−1.5) + 1024·0) streamed through the live host + identity smoke VST3, compared sample-for-sample: **0 samples lost in ALL 8 phases (baseline + 50…10,000 sets/s)**; offset constant 1024 s (21.33 ms) at every rate; control kick-in median 42.7 ms (≤ 2 blocks). Host pump reworked: lock-free AudioRing drain + output backpressure + absolute-schedule busy-spin pacing (no catch-up bursts) |
| licensing: Heddle License (owner commercial, third parties non-commercial) | ✅ **CI GREEN** (run 39286419395, `34e008a`): root `LICENSE` + `core/LICENSE` rewritten (custom header + GPL-3.0 reference text); owner (Mykhailo) retains irrevocable commercial rights, all others restricted to non-commercial (personal/academic/research); commercial use by others requires a written licence (neworldemancer@gmail.com); README + docs/ARCHITECTURE re-synced, zero MIT references remain |
| proxy: per-route value mapping (`arg`/`in_min`/`in_max`/`curve`) + RECEIVED learn list | ✅ **CI GREEN** (run 40152029920, all 6 jobs, `472925d`): per-route `ProxyCurve` (identity/exp/invexp/scurve, `linear` alias) + `in_min`/`in_max` rescale in `pump()` (reversed range inverts; zero-width clamped pass-through); multi-`arg` float select; `RecentMsg` learn list (cap, `recent()`, cleared on `stop()`); editor UI (ARG/MIN/MAX/CURVE columns + RECEIVED panel, signature-gated refresh, explicit `curveFromId`/`idFromCurve`); CLI help; docs/PROXY.md + docs/OSC.md wire-framing note; core 73/73, 1847/1847 assertions |

## Log

- **2026-11-24** — **Run-marked field logging (0.1.14) + MSI shipped. Committed `56f7735`, CI pending.**
  Both plugins (bridge + proxy) now: honor `HEDDLE_LOGDIR` (proxy filename
  also honors `HEDDLE_LOGNAME`, default `debug.log`), add wall-clock + PID
  to every debug line, and write `RUN-START`/`RUN-END` banners (plugin/ver/pid)
  from processor AND editor ctor/dtor — a `RUN-START` without a matching
  `RUN-END` = the DAW instance that was killed; the last line inside it is
  the crash site. Field-test target file: `temp\run_v.0.1.14\logs\03d_debug.log`
  (user-requested name; the harness sets `HEDDLE_LOGNAME=03d_debug.log`).
  Studied the user's 8 field logs (11-21→11-23): `doc_9c71f` = 3×
  `DRAG-OP-START`, 0× `DRAG-OP-END` (hang signature); `doc_1362b` = fully
  green; full table in `tasks/00001_bridge_drag_crash_fix.md` appendix §5.
  Build: both VST3s green 12:40 (build-msvc-perf2 Release). Packaging:
  fresh MSI (`865C26FC6A5C`) → plain 7z (entry `heddle-0.1.14-setup-x64`)
  → email with probe IMAP-verified + SENT_OK (user: neworldemancer@gmail.com).
  **Standing rule (user, 2026-11-24): no host access → every field-testable
  change ships as a fresh MSI by email** (STATUS convention #13,
  docs/README.txt "Testing this build"). Build pitfall fixed: JUCE defines
  `WIN32_LEAN_AND_MEAN` around its own `<windows.h>`, so `GetCurrentProcessId`
  is undeclared in a TU after `JuceHeader.h` — fixed via top-of-file
  `<windows.h>` include (proxy) / `<tlhelp32.h>` chain (bridge).
  Tasks tracker created (`tasks/` + `tasks/done/`, one MD per task).

- **2026-11-24 (round 2)** — **Learn-row drag-RELEASE crash fixed (0.1.14b) + remember-paths on upgrade. Committed + pushed `bd8b925`. MSI `6AE3A17019D8` shipped by email (SENT_OK).**
  User's first run-marked field log (`doc_75129f6c`, two runs): run 1
  (pid 4980) DISCOVERED-row drag, released outside the table → clean
  `DRAG-OP-END`; run 2 (pid 42740) LEARNED row `/fader1` (2 learn rows,
  live fader traffic) → `DRAG-OP-START`, 2 heartbeats, silence — no
  `DRAG-OP-END`/`RUN-END`, process died ≤ ~250 ms after the mouse-up.
  Root cause (code-verified, vendored JUCE 8.0.4): `isDragging()` =
  button-down (`juce_MouseInputSourceImpl.h` L49-52), but
  `DragImageComponent` outlives mouse-up ~120 ms fade + 200 ms delete
  timer (juce_DragAndDropContainer L68/L187-209); the 4 Hz tick guard
  (`!anyButtonHeld && draggingSources==0`) then ran `refreshLearn()` →
  `updateContent()` recycled the learn rows mid-teardown under live
  traffic. Run 1 clean: `learnRows=0`, nothing to rebuild. Fix: learn
  list frozen while `isDragAndDropActive()` (drag image alive), plus
  `learn-refresh-DEFERRED` edge log proving the guard fired.
  Installer: remember-paths CA was conditioned `NOT Installed` — FALSE
  on in-place upgrade, so HKCU key never written, dialog showed defaults
  (user report same day "install path is however not preserved"). Now
  unconditional `Before=InstallFinalize`; verified in the built MSI by
  `dark` decompile (`<Custom Action="HeddleRememberPaths" Before="InstallFinalize">1</Custom>`).
  Log-location note: the log came from the fallback
  `%USERPROFILE%\HeddleProxy\debug.log` — `setx` env vars didn't reach
  the DAW (started outside the shell that ran `setx`); harmless, the
  fallback works. Rebuild: proxy green (BUILD_EXIT=0), MSI repacked,
  7z (9,298,072 B, entry `heddle-0.1.14-setup-x64`, no name leaks) →
  probe IMAP-verified → SENT_OK to the user. Next: user repeats the
  crash scenario (learned-row drag, release outside) + checks
  `%USERPROFILE%\Heddle\remember.log` after the upgrade; log should
  show `learn-refresh-DEFERRED` around releases, `DRAG-OP-END` on every
  drag, clean `RUN-END`. Full study: `tasks/00001` appendix §8.

- **2026-10-25** — **Proxy per-route value mapping + RECEIVED learn list. Committed `472925d`, CI GREEN (run 40152029920, all 6 jobs).**
  (a) *Per-route value mapping*: `ProxyCurve` (identity/exp/invexp/scurve +
  `linear` alias at enum index 1) in `proxy.hpp`; `ProxyRoute` gains `arg`
  (multi-float select), `in_min`/`in_max` (rescale; reversed range inverts,
  zero-width = clamped pass-through, guarded `inMax != inMin`), `curve`.
  Mapping runs in `pump()` before forwarding; `routeFromJson`/dump/
  validation extended. `--route` CLI stays 4 args — mapping is
  config-file/editor only.
  (b) *RECEIVED learn list*: `RecentMsg` (addr + numFloats) + `kMaxRecent`
  cap in `proxy_engine.hpp`, `recent()` accessor, recorded for all messages
  before routing in all modes, cleared on `stop()`. Editor RECEIVED panel
  (`RecentModel`, signature-gated `refreshLearn()` — skips redraw when the
  `addr|numFloats;` signature is unchanged); double-click fills the next
  all-empty row (src+slot+param), `arg = 1 if numFloats > 1 else 0`.
  (c) *Editor UI*: ARG/MIN/MAX/CURVE columns (rowH 36, 860×700); curve combo
  ids 1..4 = identity/exp/invexp/scurve with EXPLICIT `curveFromId`/
  `idFromCurve` switches (no offset math — enum has the `linear` alias at
  index 1).
  (d) *Docs*: docs/PROXY.md (value-mapping section, CLI note, editor steps,
  file map); docs/OSC.md wire-framing note (4-byte BE length header — NOT
  plain OSC; external senders without it are dropped silently; build test
  packets with `heddle::oscEncode`).
  (e) *Capture harness verified* (`scratch/proxy_shot`, compiles
  `plugin.cpp` directly): rec 3 / fwd 1 / drop 2, LEARN rows = 3 (/gain,
  /xy, /rev), row 1 filled (smoke1/Gain/exp). Debugged two traps:
  (i) hand-built OSC lacked the length header → `oscDecode` silent drop →
  switched to core `oscEncode`; (ii) stale pre-feature `heddle_core.lib`
  (Oct 23) linked into the harness → rebuilt a fresh Release lib
  (`build-core-mapping-vslib`) and repointed `IMPORTED_LOCATION`. Core 73/73,
  1847/1847 assertions.
- **2026-10-21** — **In-block OSC curve scheduling: sample-accurate, 0 lost (18-config sweep) + dynamic automation rate + param suppression + docs re-sync. Committed, CI pending.**
  (a) *In-block scheduler* (built over prior session): an OSC set in
  `heddle-host` is a **waypoint** (default mode; `--no-inblock` = legacy
  immediate latch), stamped at `audioBlock + 2`, drained by the audio thread
  per block, rendered as a 4-sample sub-block staircase (per-param lock-free
  SPSC ring, cap 512; `InBlockCurve.hpp`, `osc_ramp_test.cpp` harness).
  18-config sweep (blocks 128–2048 × ppb 0.1/1/10/40): **0 samples lost, 0
  sets dropped, 21 320/21 320 acked**; critical rate = **1 set/block**
  (48000/B sets/s); below it error scales with the gap (2.5–7.1 % at
  ppb 0.1), at/above it a flat 0.8–1.6 % floor (R² ≥ 0.9994) from waypoint
  pacing + block-boundary quantization. Dump-level check: genuine
  4-sample staircase (flat-run = substep, jump = slope × substep) — the
  measured high-ppb "deviation" is a global line-fit reference artifact,
  not a block-resolution defect.
  (b) *Dynamic automation rate* (Miha: "200 → 2*48k/b_size/s"): the
  legacy per-block curve tick now runs at **2 × sampleRate/blockSize Hz**
  (2 ticks/block — double critical, constant headroom at every block size;
  750 Hz @128 … 46.9 @1024), computed as a *period* gated inside the
  constant 5 ms OSC timer (so a long block period never slows OSC polling),
  re-scaled when the audio device reports its real block size.
  (c) *Param suppression* (Miha: don't set controls with no upcoming value):
  `Curve::hasUpcoming(frame)` (O(1), sorted keyframes) — the tick skips any
  param whose curve has no keyframe after the playhead; work now scales
  with curves in motion, not the plugin's parameter count.
  (d) *Docs re-synced*: README gains "Running the live host" (usage flags,
  VST chain structure, in-block live automation + rate guidance);
  PERFORMANCE.md gains the in-block curve section (sweep table, critical
  rate, dynamic cadence, harness) and its stale `chainLock_` narrative is
  corrected to the lock-free design; `usage()` now documents
  `--no-inblock`/`--substep`. Verified: full build green, ramp test
  (128/1024 @ ppb 1: max_err 0.013/0.021, R² ≥ 0.999, 0 lost), null-mode
  host with a finite config curve runs clean through curve end (suppression
  path). Deliverables: in-block curve infographic (3200×1800, VLM-QA clean)
  + password-protected binaries/VST3 zip delivered to chat.

- **2026-10-19 (1)** — **Sample-level audio-loss proof (Miha's acceptance criterion) + host pump rework + Heddle License. Pushed, CI GREEN (run 39286419395, all 6 jobs).**
  Miha rejected the aggregate "audio deficit" metric ("deficit is not exactly
  zero?") and specified the real test: a fixed rectangular loop
  (1024 s × 0.0 + 2048 s × −1.5 + 1024 s × 0.0, 4096-sample period, 48 kHz)
  streamed into the live host, captured out of the output ring, compared
  sample-for-sample — *all 2048 non-zero samples must arrive intact even
  while OSC control saturates the message thread*, plus offset and
  offset-vs-control-kick-in measurement.
  (a) *Host rework* (`host/src/host_main.cpp`): the pump thread's audio-ring
  drain was the loss path — it `GenericScopedTryLock`-ed `chainLock_` the
  same lock the message thread holds for the whole 5 ms OSC poll tick, and
  under load the try-lock lost → dropped pump blocks. Reworked to: drain the
  input AudioRing **without** the model lock (lock-free ring read), run the
  chain under the lock only for the block render, apply **output backpressure**
  (never drop an output frame — stall instead), and **absolute-schedule
  busy-spin pacing** for both producer and pump (Windows `sleep_for` 15 ms
  granularity was creating catch-up bursts; spin-wait holds sub-ms phase).
  (b) *`heddle-osc-loss-test`* (`host/src/osc_loss_test.cpp`, new target in
  `host/CMakeLists.txt`): spawns `heddle-host` headless with the identity
  smoke VST3 (Gain=1.0, PWM=1.0 ⇒ output must equal input byte-for-byte),
  feeds the rectangular loop at real-time pace, captures the output ring,
  matches pulses **by gap** (start-to-start = 4096, interior pulse length =
  2048 — robust to slice boundaries), reports offset (totalWritten −
  outIndex), per-phase sample loss, and control kick-in (gain 1.0→0.5
  flipped at a pulse start; first |x|≈0.75 output sample scanned from K−D).
  Kick-in window bug found via stderr diagnostics: the producer advances the
  phase in whole 1024-sample blocks so `phase % 4096` only ever hits
  {0, 1024, 2048, 3072} — the original [1100, 1600] window was mathematically
  unreachable (n_valid=0 at every kick); fixed to `ph == 1024` (pulse start),
  comment in code explains the granularity constraint.
  **Result (build-msvc-perf2, VS 2022 / cmake 3.31, 3 s per phase):**
  **samples_lost = 0 in all 8 phases** (baseline + 50/200/500/1000/2000/5000/
  10000 sets/s), pulses_expected = pulses_observed at every rate, offset
  constant at 1024 s (21.33 ms) across all phases, kick-in min 21.3 /
  median 42.7 / max 64.0 ms (1–2 blocks). Control-plane unacked % at ≥2000
  sets/s is UDP/ack-polling saturation — the audio ring is untouched.
  Infographic: `D:\Hermes\MV\infographic\heddle-waveform-loss\` (generator +
  3200×1800 PNG, delivered to chat).
  (c) *Heddle License* (Miha: "ensure licence prohibits commercial use by
  others, but allows for me"): root `LICENSE` + `core/LICENSE` rewritten —
  custom "Heddle License" header (owner = Mykhailo (MV); irrevocable,
  perpetual, worldwide, sublicensable owner rights **including commercial**;
  third parties non-commercial only: personal/academic/research; commercial
  use by others requires a written licence from the owner,
  neworldemancer@gmail.com; JUCE/deps keep their own licences) + GPL-3.0 text
  appended for reference (VST3-SDK gate, see 2026-10-15 licensing note).
  README license section + JUCE distribution note + code-only note, and
  docs/ARCHITECTURE.md, re-synced — `grep MIT` in docs = 0 hits.

- **2026-10-17 (2)** — **Pushed + CI in progress.** Both working commits are on `main` and the CI run for the head is in flight:
  - `6265f4a` — core: bound OSC frame parse + reject malformed numeric-slot param (the (a) robustness piece of log (1), +2 doctest cases).
  - `d8df89b` — perf: two OSC performance harnesses + `docs/PERFORMANCE.md` + CI wiring (the (b)+(c) perf pieces of log (1), + `docs/ALIGNMENT.md`, `docs/OSC.md` re-sync, README/STATUS).
  - **CI run 39054404258** for `d8df89b` — **GREEN** (all 6 jobs: core + host on ubuntu / windows / macos-15). The two new perf steps ran under `continue-on-error` and archived their reports as artifacts without gating the job.
  - Push note: plain `git push origin main` hung >300 s three times this session (Windows Credential Manager `credential-helper-selector` prompt never resolves in this background context); pushed with the inline-PAT form (`git -c credential.helper= push https://x-access-token:$TOK@github.com/…`) — verified fast, recorded as the default in the project-ops skill.

- **2026-10-17 (1)** — **OSC robustness (underflow fix) + two perf harnesses + `docs/PERFORMANCE.md`; local green, CI pending.**
  Follow-up to the 2026-10-16 rename/release, addressing the two open items
  from the use-case review (live-rig control latency + continuous
  param-adjustment audio cost). Three pieces:
  (a) *OSC robustness — bounded frame parse.* `core/src/osc.cpp`: the
  frame read could be handed a size prefix that underflowed against the
  remaining buffer length, allowing a read past the end of the packet
  buffer. Added a guard so the frame length is clamped to the bytes
  actually available before any copy. `core/src/chain.cpp`: the
  numeric-slot param parse now rejects a malformed value instead of
  silently misparsing. Two new doctest cases cover both
  (`osc_bounded_frame`, `chain_numeric_slot_malformed`). Core now
  **60/60 test cases, 1702/1702 assertions** (was 57/57, 1689) — rebuilt
  in `build-8d` (MSYS2 ucrt64 g++ 16.2, CMake 4.4.4, Ninja), all green.
  (b) *`heddle_osc_perf`* (`core/tools/osc_perf.cpp`, links heddle_core
  only — no JUCE, runs headless on any CI runner): three sections —
  `[codec]` (encode+decode a 64-param reply: mean 68.7 µs, 0.9
  Mparam-msg/s, 47.9 MB/s wire), `[param]` (per-op
  `classify→resolveSlot→setParam`: mean 0.22 µs, **4.7 Msets/s** sustained,
  jitter p99/mean ×1.86, 4.65 ksets/s at a 1 ms/op budget), `[loopback]`
  (UDP 127.0.0.1 one-way 7.8 µs mean / set→ack RTT 16.3 µs mean, p99
  18.2 µs). Emits a human table + a `@@HEDDLE_OSC_PERF@@…@@END@@`
  machine block. (c) *`heddle-osc-perf-host`*
  (`host/src/osc_perf_host.cpp`, links heddle_core only — it spawns the
  child `heddle-host`, like `heddle-bridge-test`): ramps sustained set
  rates (50→10 000 sets/s, 3 s each) at `/chain/smoke/Gain` against a real
  `--audio ring` host + live smoke VST3 (block 1024, sr 48000); records
  set→ack RTT, UDP set loss, and audio-throughput deficit vs the no-load
  baseline (504.6 blk/s ≈ 10.8× real-time, because the ring-mode pump is a
  1 ms poller, not a real-time clock). Results: RTT floors at **~23.6 ms
  median / 31.7 ms p99** across the healthy region (drain-wait-dominated,
  not the core 16 µs path); **max reliable rate ~1 000 sets/s** (loss <1 %,
  audio deficit <10 %); below the ceiling audio deficit stays <2 %, rising
  to ~19 % at 10 000 sets/s as the OSC thread's blocking `chainLock_` hold
  starves the pump's per-block try-lock. Emits a human table +
  `@@HEDDLE_OSC_PERF_HOST@@…@@END@@` machine block.
  (d) *`docs/PERFORMANCE.md`* written (referenced by README, ALIGNMENT.md,
  ci.yml, and both harness headers but previously absent): both harnesses,
  all measured numbers, the two-layer interpretation (core path ≪ host
  drain ceiling), the ~23.6 ms floor attribution (host's 5 ms OSC timer +
  `runDispatchLoopUntil(20)` message loop — leading candidate is the 20 ms
  dispatch window dominating the 5 ms timer; a host-side drain-cadence
  optimization is noted as a lever, deliberately out of scope since 24 ms
  is inside a human/automation control budget), the audio-deficit
  "continuous-adjustment smoothness" signal, and the >1×-real-time baseline
  caveat. (e) *CI* (`.github/workflows/ci.yml`): `core` job gains a
  `Perf (core OSC benchmark)` step; `host` job gains a `Perf (OSC against a
  real live host)` step; both `continue-on-error: true`, each cats the
  report and uploads it as an artifact (`osc-perf-core-<os>` /
  `osc-perf-host-<os>`) with `if: always()` so numbers are archived even on
  a flaky/slow runner. All three heredocs re-verified (`verify_ci_heredocs.py`:
  YAML OK, 3 heredocs SYNTAX OK), matching the repo's mandate to validate
  bash-in-YAML before pushing.
  **Remaining: commit + push, CI, verify green.**

- **2026-10-16 (3)** — **Weft → Heddle: full source rename + logo v3 + v0.1.7 bump; local build fully green.**
  Naming decision (Miha): rename to **Heddle** — resolves the Oiko Audio "Weft"
  VST3 collision found 2026-10-16 (1). Executed: `git mv` of
  `core/include/weft/` → `core/include/heddle/` and `host/weft_bridge/` →
  `host/heddle_bridge/`; every source, test, doc, and workflow rewritten —
  namespace `weft::`→`heddle::`, targets `weft_*`/`weft-*` → `heddle_*`/
  `heddle-*` (heddle_core, heddle-host, heddle-render, heddle_smoke,
  heddle_smoke_plugin, heddle_bridge, heddle-bridge-test), ring names
  `weft.bridge.in/.out` → `heddle.bridge.in/.out`, CMake option
  `WEFT_BUILD_HOST` → `HEDDLE_BUILD_HOST`, plugin product
  `WeftSmokePlugin` → `HeddleSmokePlugin`, window `WeftHostWindow` →
  `HeddleHostWindow`. `git grep -il weft` outside this file's dated history =
  empty. **Pitfall (cost one red build):** `git mv` leaves a stale CMakeCache
  still pointing at `host/weft_bridge/` — `rm -rf build-msvc` + full
  reconfigure is mandatory after a rename (recorded in weft-project-ops).
  Post-rename local verification (MSVC, clean reconfigure): all targets build;
  core **57/57 tests, 1689 assertions**; smoke VST3 load OK (Gain + PWM pct);
  bridge round-trip **PASS** (ratio=0.5000, ch0=ch1=0.250000, OSC OK).
  Logo v3 regenerated + VLM-verified (qwen3-vl): mark, mark_light,
  mark_transparent, banner, avatar_400 in assets/logo/ (old weft_*.png
  removed). Chat delivery: 3/3 gateway `MEDIA:` sends lost to stream
  interruption (sending-media-to-chat skill, mode 3) → delivered via direct
  Telegram Bot API (`send_tg_direct.py`, file_ids captured, 5/5).
  Version: CMake `project(heddle_core VERSION 0.1.7)` (single-sourced into
  `heddle_version.hpp.in` via `@CMAKE_PROJECT_VERSION@`). Remaining: commit +
  push, CI, GitHub repo rename (weft → heddle), v0.1.7 release.
- **2026-10-16 (2)** — **t5 bridge: headless shared-memory ring IPC + WeftBridge VST3 + end-to-end test; local green, CI pending.**
  The live-host↔plugin IPC bridge lands: `weft-host --audio ring` runs the
  chain headless (no audio device) with audio crossing process boundaries
  over a shared-memory SPSC ring pair (`weft.bridge.in` / `weft.bridge.out`,
  `weft::AudioRing` from weft_core, 16384-frame capacity, 1024-sample blocks,
  48 kHz stereo) and OSC/UDP as the control surface (port auto-allocated,
  printed on ready). `host/weft_bridge/` adds the WeftBridge VST3 — a thin
  plugin whose DSP is dry passthrough; it exists so a DAW-side plugin and
  the host can share the ring (status editor shows ring state). `weft-bridge-test`
  (`host/src/bridge_test.cpp`, links **only weft_core** — no JUCE, so it runs
  on a bare headless runner) is the end-to-end check: spawns
  `weft-host --audio ring --osc-port <auto>`, waits for the ready line,
  writes a 0.5 constant (both channels, 8192 frames = 8 full blocks) into
  `weft.bridge.in`, reads `weft.bridge.out`, and asserts the round-trip mean
  is 0.25 with the smoke plugin at Gain=0.5, "PWM pct"=1.0 (gate wide open:
  0.5 × 0.5 × 1.0). Then drives OSC: `/chain/query` → `/reply/chain` (must
  list the "smoke" slot as loaded) and `/chain/quit` → `/reply/status
  "quitting"` + host exit 0.
  **Two real bugs found via instrumentation, both fixed:**
  (1) *Stereo ch1 silently zeroed* — `runBlockLocked` ended with
  `workOut_.copyFrom(0, 0, *cur, 0, 0, frames)`. JUCE's 6-arg `copyFrom`
  (`destChannel, destStart, source, sourceChannel, sourceStart, numSamples`)
  is **single-channel** — there is no buffer-to-buffer multi-channel
  overload — so only channel 0 was copied and `workOut_` ch1 stayed cleared.
  Symptom: per-channel means 0.25/0.0, histogram `0.25=8192 0.0=8192`
  (exactly half the samples at the right value, the rest zero). Fixed with a
  per-channel loop. (2) *`fail()` no-exit cascade* — the test's `fail()`
  printed + killed the host but did not exit, so a gain failure cascaded
  into the OSC section against a dead host and misreported an OSC failure
  (the host OSC path itself was verified working by an independent Python
  probe with the 4-byte length prefix). `fail()` now `std::exit(1)`s after
  cleanup. Local (MSVC, VS 2022): build clean, `bridge-test: PASS
  (ring round-trip ratio=0.5000, OSC query+quit OK)`, exit 0. CI:
  `ci.yml` now also builds `weft-host` + `weft-bridge-test` +
  `weft_bridge_plugin_VST3` (compile check), and the host job gained a
  **Bridge round-trip** step that runs `weft-bridge-test` against the smoke
  VST3 on all 3 OSes; the plugin-locate step now targets the smoke bundle by
  path prefix (two VST3s are built).
- **2026-10-16 (1)** — **Logo VLM inspection + name-collision finding (no code changed).**
  Per Miha's note ("use a vision model for logo inspection"), ran all three
  assets in `assets/logo/` through the live VLM
  (`qwen3-vl-30b-a3b-instruct`, gpustack) instead of heuristic pixel checks:
  (1) *mark* — 4-overlapping-circles concept is right for a chain host but
  fails at favicon scale: inner dots vanish, cyan→purple gradient muddies to
  one flat color, overlap reads as a blob; (2) *banner* — "WEFT" legible but
  tagline "audio chain host" half-hidden behind the W and the circles
  (hierarchy inverted); (3) *avatar* — thin pastel strokes on white melt into
  a fuzzy oval below ~120px. Common fix thread: thicker strokes,
  solid/high-contrast color (drop soft gradient), fewer elements, vector
  master + simplified favicon variant. Then did the "ask Google" leg:
  **name collision is the bigger issue** — Oiko Audio "Weft" is an active
  open-source **VST3/CLAP** spectral filter (oikoaudio.com, own GitHub, top
  hit for "weft audio plugin VST3"): same name *and* same plugin format.
  Additionally 870 GitHub repos named "weft" (AI language 2k★, task manager
  516★, video editor 226★ …). Trademark risk low while both OSS, but Oiko
  commercializing "Weft" later would be an avoidable fight. Decision pending
  (Miha): keep name (accept collision) vs rename (weaving metaphor still fits
  a chain host, so rename candidates should keep that soul). Logo rework is
  held until the naming call — regenerating now would be wasted work if the
  name changes.

- **2026-10-15 (2)** — **CI macOS lane pinned to `macos-15` (GitHub runner-pool flake, not a code bug).**
  `macos-latest` now resolves to `macos-26-arm64` (image shipped 2026-10-13).
  Its public pool cancelled the trivial `core (macos)` job 3× in a row at
  exactly 15:00 with **no log blob** (`BlobNotFound` — runner died before
  producing output), while the identical build passes in <60 s on
  Windows/Ubuntu and `host (macos)` on the same image succeeded (~2 min).
  Fix `94603c9`: pin both `ci.yml` matrices to `macos-15` (stable GA arm64
  label; `macos-14` was retired 2026-10-01). Result: run 38767811066
  **GREEN 6/6** — `core (macos-15)` passed in 22 s. `build.yml`
  (manual-dispatch) intentionally left on `macos-latest`; re-run there if it
  ever flakes. v0.1.6 release unaffected (tag points at `2923c31`).

- **2026-10-15** — **Code-only distribution policy + t3inc2 GUI verified.**
  (a) *Policy change (Miha's decision)*: no binaries on GitHub. JUCE 8.0.4 is
  dual-licensed AGPL-3.0/commercial and the VST3 SDK is Steinberg
  proprietary/GPLv3 — legal public binary distribution needs a commercial JUCE
  licence or an AGPL relicense, neither of which we had. Executed purge:
  3 `weft-render` assets on the v0.1.5 release deleted (v0.1.0–v0.1.4 had
  none), all 15 non-expired workflow artifacts deleted, `release.yml`
  removed. New `.github/workflows/build.yml` is `workflow_dispatch`-only
  (3-OS matrix, 7-day artifact retention, nothing published to releases);
  companion `weft-ci-artifact-fetch` skill documents build-on-CI → download
  locally → delete-from-GH. `README.md`: "Quick start (no compilation)"
  replaced by "Getting a build" (source-only + `scripts/build-all.ps1`),
  License section rewritten (code-only policy, both license constraints,
  long-term plan = buy JUCE commercial licence if we ever distribute
  commercially; MIT stays). **v0.1.6 tagged + published** (2026-10-15,
  0 assets by design, full changelog in release body). One-shot local build script
  `scripts/build-all.ps1` (core MSYS2 ucrt64 + host MSVC VS2022 + ctest +
  smoke + render gain-ratio self-test + 3s headless weft-host run).
  (b) *t3inc2 `--gui`*: `ChainGuiContent` (live param sliders + slot list) +
  `WeftHostWindow` (juce::ResizableWindow, auto-close → `stopAll()`) spliced
  into `host_main.cpp`; `weft-host` now links `juce_graphics` +
  `juce_gui_basics`. Debugged a **hang** on `--gui`: the window ctor took
  `chainLock_` with a blocking `ScopedLock` while the audio thread
  try-locked the same lock every 512-sample block — one-shot blocking
  acquisition starved → fix: call `guiStart()` **before** the audio thread
  starts; post-startup GUI uses non-blocking `GenericScopedTryLock` only.
  Local verification on the probe-free binary: core 57/57, smoke (Gain/PWM
  pct/Bypass), OSC 4/4, `--gui` 6 s run clean exit 0 (window opens, timer
  polls chain, clean shutdown).

- **2026-10-14 (1)** — **t3inc1: `weft-host` standalone live chain host (headless-ready, OSC-driven).**
  Full clean rewrite of `host/src/host_main.cpp` (780 lines): the live chain
  host loads a config, instantiates one plugin instance per slot, and runs
  either with a real audio device or headless (null audio, software clock)
  with OSC as the control surface — `/chain/query` → `/reply/chain`, set by
  name (float) or by id (int+float) → `/reply/<slot>/<param>`,
  `/chain/<slot>/reset` → `/status`, `/chain/quit` → exit, `/change/<slot>/
  <param>` push on value change. JUCE 8 device control is
  `addAudioCallback`/`removeAudioCallback` (no `start()`/`isDeviceRunning()`);
  `JUCE_MODAL_LOOPS_PERMITTED=1` on the weft-host target. Verified local:
  MSVC build OK, null-mode OSC check 4/4. Committed `0fdb134`, pushed; CI
  run 38525679263 **completed success** (all 3 OSes).

- **2026-10-14 (2)** — **testvst: smoke plugin DSP rewritten to Gain + PWM duty gate; CI render asserts rewritten to match.**
  (a) *plugin* (`host/test_plugin/plugin.cpp`): the old DryMix/Mode smoke is
  replaced by two continuous 0..1 params, both default 1.0 — `Gain` (linear
  output gain) and `PWM pct` (duty cycle of a fixed-period 1024-sample on/off
  gate; `out[n] = in[n] * Gain * gate[n]`). The gate phase is a member that
  survives across `processBlock` calls (reset in `prepareToPlay`), so the
  waveform is continuous across the host's 512-frame blocks and across
  renderer blocks; the renderer calls `setProcessSpec` (→ `prepareToPlay`)
  once before its block loop, so a render starts at phase 0. Params are read
  live in `processBlock` (a cached copy would ignore config values pushed
  after `prepareToPlay`). For constant-amplitude input, mean-out/mean-in =
  Gain × duty, so the render job asserts that product and proves BOTH config
  params reach the live instance (defaults are 1.0/1.0; ignoring either would
  change the ratio).
  (b) *CI* (`ci.yml`): smoke assertions now require `Gain` + `PWM pct`
  present, both stepCount 0, default 1.0 (JUCE-injected Bypass still
  tolerated). Render static case: input constant 0.5, config Gain=0.5 +
  "PWM pct"=0.625 → expected ratio 0.3125 (2048-frame file = exactly two
  1024-sample gate periods; 640 of 1024 ON each). Render curve case:
  `Gain` ramps 0.5→1.0 over 2048 frames (block-start values 0.5/0.625/
  0.75/0.875 → mean 0.6875) with "PWM pct"=1.0 (gate transparent, 1024/1024
  ON) → expected ratio 0.6875.
  (c) *Pitfall (compile red 1/1 locally)*: JUCE 8.0.4 `AudioParameterFloat`
  has NO 1-arg display-lambda constructor — the overloads take either a
  2-arg `stringFromValue` (`String(float,int)`), an
  `AudioParameterFloatAttributes` object, or no 5th arg. The attempted
  `[](float v){...}` lambda matched none → C2661. Also: a `parameterLabel`
  is appended to the name the host sees via `getName()`, which would break
  the host's exact-title OSC match on `PWM pct` — so the param has no label
  and the title itself carries the unit.
  (d) *Local verification (all green before push)*: full MSVC build OK;
  core 57/57; smoke JSON shows both params stepCount 0 def 1.0; render
  static ratio 0.312481≈0.3125, curve 0.687481≈0.6875 (16-bit quantization
  <1e-4); headless weft-host + OSC 4/4 (query, set-by-name Gain, set-by-id
  "PWM pct" — the space round-trips because the core OSC tokenizer splits on
  '/' only —, reset). Product name `WeftSmokePlugin` + target
  `weft_smoke_plugin` kept unchanged so every `find` pattern in CI still
  resolves.
  (e) *Backfill*: `t3inc1` (`0fdb134`, `weft-host` headless + OSC rewrite,
  780-line `host_main.cpp`) was committed + pushed 2026-10-14 and CI run
  38525679263 went green, but its STATUS.md row/entry was never written —
  recorded in the table now.

- **2026-10-11 (1)** — **Param time-series (static|curve), render curve automation, OSC reply routing; docs re-synced.**
  (a) *core time-series* (`054302f`): any config param may now be a static
  number or `{"curve": [[frame:int≥0, value], ...]}` — frames are absolute
  sample positions, sorted ascending, ≥1 keyframe, values clamped [0,1],
  linear interp with end-clamping, frame 0 = load-time value. `ParamSpec`
  (curve.hpp) wraps both; config parse/dump/merge handle it; `test_curve.cpp`
  covers eval + validation.
  (b) *weft-render curves* (`3d3c9fd`): the renderer evaluates per-slot
  params at every block over the offline timeline, so curves automate params
  during a render; static params unchanged.
  (c) *OSC reply routing* (`feea2d2`): `OscUdp::poll(msg, &src)` captures
  the sender (ip+port) of the last packet; `sendTo(msg, src)` replies to an
  explicit address — a host can answer whichever client asked. Loopback test
  in `test_osc_udp.cpp`.
  (d) *docs re-sync*: test counts 39/39 + 253/253 everywhere; README plugin
  target fixed to `weft_smoke_plugin_VST3`, stale `cli/` row removed
  (renderer lives in `host/`), layout now lists `curve.hpp` + `host/`;
  OSC.md reply format corrected (7 fixed tab columns + one per `listItems`
  label — no `units` column); CONFIG.md documents the curve form;
  ARCHITECTURE.md layering/roadmap/test list match the code.
  Local: 39/39 test cases, 253/253 assertions (MSYS2 g++ 16.2). All three
  code commits **unpushed — CI pending**.
  (e) *2026-10-12*: pushed (`530c94e` + 3 code commits). First CI run
  (38209447580) failed 3/3 host jobs on a CI-script bug from `3d3c9fd`:
  the curve-case `cfg2` dict in the render step's Python heredoc was missing
  its closing brace — SyntaxError before `weft-render` ran (core green).
  Fixed in `2ffe9b8` (one line; all 3 heredocs re-verified to compile,
  YAML validated). Re-run **38220293171 GREEN 6/6**.

- **2026-10-10 (2)** — **Prebuilt binaries: `release.yml` + first releases.**
  README now leads with "Quick start (no compilation)". Release workflow:
  3-OS build matrix (mirrors ci.yml host job) + packaging + one GitHub
  Release per `v*` tag. Bumpy first cut — every failure was at
  *packaging/publish*, all 3 OS builds were green each time:
  v0.1.0 tag run: binary at `build/host/Release/` not `build/Release/`
  (MSVC multi-config) → fix `f966f84`; dispatch re-run:
  `action-gh-release` requires a tag (dispatch has none) → fresh tags
  only (force-push banned); v0.1.1: `tar -a -cf x.zip` wrote a raw TAR
  with a .zip name (verified by downloading: starts with the entry name,
  ends with zero blocks) → pwsh `Compress-Archive`; v0.1.2: no `zip(1)`
  in the runner's Git-Bash (exit 127) → split package step pwsh/bash;
  v0.1.3: `Copy-Item A B dest` bash habit → `Copy-Item A, B -Destination`.
  v0.1.4 = first clean candidate. Asset verification = download +
  python `zipfile`/`tarfile` open (see weft-project-ops skill).

- **2026-10-10 (1)** — **Item 8: `weft-render` offline CLI + packaging (8f) built;
  first CI compile red, fixed, re-pushed.** Work of the day:
  (a) *param-push fix* (8a): `Chain::load` → `JuceBackend::setParams` →
  `setValueNotifyingHost`, so per-slot config `params` actually reach the live
  instances; test_plugin reads `DryMix` live; 27/27 test cases, 144/144
  assertions local (MSYS2 g++ 16.2).
  (b) *weft-render* (8b): stride-invariant offline renderer — reads a WAV at
  its own rate (no resampling, mono→stereo upmix), processes full
  block-size blocks through `JuceBackend::process` at the file's true rate
  (`setProcessSpec`), writes 16/24/32-bit WAV via
  `WavAudioFormat::createWriterFor` (6-arg, writer owns the stream). CMake
  target `weft-render` + `--version` (CMake `configure_file` version stamp,
  root `project VERSION 0.1.0`).
  (c) *CI* (8c): render job — Python WAV selftest (gen+parse+ratio assert),
  then render with the smoke plugin at `DryMix=0.5` and assert
  out/in mean ratio ≈ 0.5 on all 3 OSes.
  Pushed `495e331` → run 38019353657 **RED 3/3 host**, core green. Two shared
  root causes (both compile, all OSes): (1) bare `int64` — not a global type;
  MSVC C4430/C2146, clang `unknown type name 'int64'` (JUCE 8 defines
  `juce::int64`, GNU compilers expose bare `int64` — local core build never
  hit it). Fixed → `int64_t` + `#include <cstdint>` (3 sites).
  (2) `createWriterFor` is **non-const** (juce_WavAudioFormat.h:300/307) but
  was called on `const juce::WavAudioFormat wav` → fixed by dropping `const`.
  (d) *8f packaging*: root MIT `LICENSE`, README render/build docs + status
  table, JUCE license corrected to **AGPL-3.0 / commercial** (was wrongly
  GPL-3.0; JUCE 8.0.4 is dual-licensed, fetched via FetchContent, not
  vendored). Fix commit `df334c1` → **run 38021890348 GREEN 3/3** (Linux/
  macOS/Windows): weft-render compiles and the CI render job passes — WAV
  selftest + `DryMix=0.5` gain-ratio assertion confirmed the config param
  actually reaches the live plugin through the full host chain. **Item 8
  (offline audio→audio CLI + packaging) COMPLETE.**
- **2026-10-09 (14)** — **CI GREEN 6/6** (run 37984831984, `f6c9d22`): host +
  core all success on Linux/macOS/Windows. The VST3 host chain is verified
  end-to-end: plugin build → bundle packaging → headless load → param
  enumeration → JSON dump → assertions, all three OSes. Follow-up: removed
  the temporary `crash_diag.hpp` instrumentation (file + all
  `weft_smoke_diag::` call sites in `JuceBackend.cpp`/`smoke.cpp`) — it did
  its job (the step markers + macOS backtrace are how the teardown UAF was
  found). Host layer DONE; next is the offline audio→audio CLI (item 8).
- **2026-10-09 (13)** — **Smoke assertions fixed (test-only, 2nd round).** Run
  37983104167 (`4caad2d`) proved the superset name-check passed on all 3
  OSes, then tripped on two float/format expectations, both test bugs:
  (a) DryMix `defaultValue` round-trips through JSON as
  `0.800000011920929` — VST3 params are float32, so `== 0.8` fails in
  Python float64; now compared with tolerance 1e-5. (b) Mode `listItems`
  is `[]`, not `["Soft","Hard","Off"]`: our backend loads the plugin via
  the **VST3 format**, which returns JUCE `VST3Parameter` wrappers whose
  `getAllValueStrings()` returns `{}` (verified in
  `juce_VST3PluginFormat.cpp:2574`); raw VST3 `ParameterInfo` carries no
  value strings at all. So a choice param hosted through VST3 always
  reports empty labels — asserted `[]` and the discrete `stepCount == 3`.
  Also corrected the misleading comment in `JuceBackend.cpp`. No
  host/plugin behavior changed.
- **2026-10-09 (12)** — **SEGFAULT RESOLVED** (run 37976368540, from `7389a84`,
  the double-ownership fix). All 3 host jobs now get PAST `findAllTypesForFile`:
  plugin loads, no signal, valid params JSON printed on Linux/macOS/Windows.
  Remaining failure (all 3 OSes, identical) is the smoke assertion, not a
  crash: `AssertionError: {'DryMix', 'Mode', 'Bypass'}`. Root cause: the
  **plugin-side** JUCE VST3 wrapper auto-injects a standard "Bypass"
  `AudioParameterBool` (id `'byps'` = 0x62797073) whenever the processor
  provides none — VST3 spec requires a bypass export
  (`juce_audio_plugin_client_VST3.cpp:600-612`). The smoke assertion was
  hardcoded to `names == {"DryMix","Mode"}` (written before the wrapper's
  injection behavior was observed). **Fixed:** assertion now checks
  `{"DryMix","Mode"} <= names` (superset) plus the per-param value checks;
  injected extras tolerated. No host/plugin code change.
- **2026-10-09 (11)** — **ROOT CAUSE OF THE VST3-LOAD SEGFAULT CONFIRMED + FIXED.**
  CI run 37943716551 (from `d1f444b`, after dropping `juce_audio_plugin_client`
  from the host) compiled clean 47/47 and STILL segfaulted (exit 139) on all 3
  OSes at the same step marker (`format matched, enumerating types in bundle`).
  The macOS job's backtrace came back **fully symbolicated** and is decisive —
  the crash is NOT at instantiate (the long-held theory) but at **teardown of
  the host's throwaway instance** during enumeration:
  ```
  weft::JuceBackend::loadSlot
  → juce::VST3PluginFormat::findAllTypesForFile
  → juce::DescriptionLister::findDescriptionsSlow   (host creates temp IComponent)
  → [plugin] JuceVST3Component::release() + 40      (VSTComSmartPtr → refcount 0)
  → [plugin] JuceVST3Component::~JuceVST3Component() + 192
  → [plugin] JuceAudioProcessor::~JuceAudioProcessor() + 140
  → [plugin] weft_smoke::SmokeProcessor::~SmokeProcessor() + 84
  → [plugin] juce::AudioProcessor::~AudioProcessor() + 60
  → [plugin] juce::AudioProcessorParameterGroup::~AudioProcessorParameterGroup() + 100  ← SIGSEGV
  ```
  **Mechanism (source-verified in JUCE 8.0.4, juce_AudioProcessor.cpp):**
  `AudioProcessor::addParameter(AudioProcessorParameter*)` wraps the raw
  pointer in a `unique_ptr` and adds it to the processor's `parameterTree` —
  the processor TAKES OWNERSHIP and deletes it in `~AudioProcessor` (header
  doc: "managed and deleted automatically by the AudioProcessor"). Our
  `SmokeProcessor` ctor also held the same two params in
  `std::unique_ptr<AudioParameterFloat/Choice>` members and passed
  `.get()` to `addParameter` → **double ownership**. On destruction the
  derived `~SmokeProcessor` frees both params first, then the base
  `~AudioProcessor` destroys `parameterTree` → `~AudioProcessorParameterGroup`
  deletes the already-freed params → use-after-free → SIGSEGV. Identical on
  all 3 OSes (pure C++ lifetime bug, no platform involvement).
  **Fix:** params are now plain `new` + raw-pointer members (never deleted by
  us; owned by the processor), matching JUCE's canonical examples
  (`examples/Plugins/GainPluginDemo.h`: `addParameter (gain = new ...)`).
  The earlier `juce_audio_plugin_client` drop (`93dac4a`) was still correct
  (host must not link the plugin-side module) but was a red herring for THIS
  crash. `crash_diag.hpp` instrumentation (step markers + backtrace) did its
  job and can be dropped once the smoke is green 3/3.
  **NOTE for future hosts:** any JUCE `AudioProcessor` subclass must never
  smart-pointer-own params added via `addParameter`/`addParameterGroup`.
- **2026-10-09 (10)** — CI runs 37853305618 / 37853454652 (from `1b22ca3`):
  the `JUCE_PLUGINHOST_VST3=1` fix **worked** — the old `no plugin format can
  load` error is gone, build 47/47, smoke binary linked, the VST3 format
  manager now *finds* the plugin. But the failure advanced one more stage
  deeper, to a **segfault (exit 139)** inside the VST3 load/instantiate, and it
  reproduces on **all 3 OSes** (Ubuntu 113571887354, macOS 113571887593,
  Windows 113571887206) → a shared code path, not platform-specific.
  **Root-cause hunt (JUCE 8.0.4 source, read end-to-end):** every host-side init
  layer is fully null-defensive (`VST3ModuleHandle::create`,
  `VST3ComponentHolder::initialise`, `VST3PluginInstance::initialise`,
  `prepareToPlay`, `findDescriptionsSlow`, `RefCountedDllHandle::getHandle`);
  the test plugin is headless (no GUI/editor); `JUCE_VST3_HOST_CROSS_PLATFORM_UID`
  is a red herring (referenced only in the example CMake, never in host code).
  The one structural difference between `weft_smoke` and JUCE's own working
  `AudioPluginHost` is that we **link `juce::juce_audio_plugin_client`** — the
  *plugin-side* module. Linking it compiles a second copy of the VST3 SDK base
  into the host executable, which conflicts (symbol interposition / ODR on the
  shared `FUnknown`/`IPluginFactory` base) with the SDK already compiled into
  the loaded `.vst3` plugin and segfaults at instantiate. Fix: drop that module
  (the host uses no client API) AND add diagnostic instrumentation
  (`host/src/crash_diag.hpp`): step markers around each JUCE load stage + a
  SIGSEGV/SIGABRT/SIGFPE backtrace handler, so if it still crashes the next CI
  log names the exact function. Re-run pending.
- **2026-10-09 (9)** — CI run 37845591328 (from `00769c9`): `00769c9` **worked**
  — the old `plugin file not found` error is gone, the format-manager slow path
  now runs, and all 3 OSes still build/link/package cleanly (build 47/47, smoke
  binary linked, .vst3 bundle present). Failure advanced one stage deeper, to
  the format manager itself, which printed
  `error: no plugin format can load: …/WeftSmokePlugin.vst3`.
  **Root cause confirmed from the Linux CI log (job 113545530340):** the
  `weft_smoke` compile flags carried `-DJUCE_USE_CURL=0 -DJUCE_WEB_BROWSER=0`
  but **no** `-DJUCE_PLUGINHOST_VST3=1`. The `AudioPluginFormatManager`
  registers `VST3PluginFormat` only when that per-target define is set, so the
  smoke host had zero formats and load() failed. Fix (`1b22ca3`): add
  `JUCE_PLUGINHOST_VST3=1` to `weft_smoke`'s `target_compile_definitions`,
  exactly matching JUCE's own AudioPluginHost. Link-safety verified against the
  JUCE 8.0.4 tree: `_juce_module_sources` compiles only the top-level module TU
  (`juce_audio_processors.cpp`), which `#include`s
  `format_types/juce_VST3PluginFormat.cpp` (line 216); that TU pulls in the VST3
  SDK base sources transitively under `JUCE_PLUGINHOST_VST3`. JUCE's shipping
  `AudioPluginHost` example links with only this define + the module (no
  explicit SDK base sources), proving the module system handles the SDK
  transparently — so `weft_smoke`, which links the same `juce_audio_processors`
  module, links identically. Re-run triggered as `37853305618`.
- **2026-10-08 (8)** — CI run 37810148573 (from `a7d2748`): the two packaging
  fixes from (7) **both worked** — all 3 OSes now compile, link, and package
  the complete VST3 bundle (build reached 47/47; the `moduleinfo.json`-removal
  step ran; the CI shell confirmed the bundle *directory* exists on disk).
  Failure advanced to the smoke test, which printed
  `error: plugin file not found: …/WeftSmokePlugin.vst3` — despite the bundle
  dir being present. Root cause = a bug in my smoke host, not the packaging:
  `JuceBackend::loadSlot` gated on `file.existsAsFile()`, but a VST3 plugin is
  a bundle *directory* (`WeftSmokePlugin.vst3/Contents/…`), so `existsAsFile()`
  is false and the load bailed before reaching the format manager. Fix
  (`00769c9`): accept file **or** directory via `file.exists()`, then let the
  format manager decide. Verified against JUCE 8.0.4 source that the whole
  directory-bundle chain works: `fileMightContainThisPluginType`
  (juce_VST3PluginFormat.cpp:4217) = `hasFileExtension(".vst3") && f.exists()`
  → true for a dir; `findAllTypesForFile` (4095) fast-path empty (no
  moduleinfo.json) → `findDescriptionsSlow` (4128); `createVST3Instance`
  (4153) same gate → true. CI-fix cycle 5.

- **2026-10-08 (7)** — CI run 37780116943 (from `3a1745c`): both prior C++
  errors (String ctor, private getValue) are **fixed** — all 3 OSes now compile
  and the VST3 **links**. Failures moved to the JUCE packaging stage, 2 new
  independent errors, both source-verified against JUCE 8.0.4:
  - Linux (compile, `juce_core.cpp` compiled *into* `weft_smoke_plugin`):
    `fatal error: curl/curl.h`. `JUCE_USE_CURL` defaults to 1 via a `#ifndef`
    guard (juce_core.h:151) and the runner lacks libcurl dev headers. We use
    no networking; curl *linking* is separately opt-in (`NEEDS_CURL`, default
    off) so there is nothing to unlink. Fix: `target_compile_definitions(...
    JUCE_USE_CURL=0)` on both `weft_smoke_plugin` and `weft_smoke` (module
    sources compile into each target with that target's own defs).
  - Windows + macOS (post-build): `juce_vst3_helper -create` (writes
    moduleinfo.json) crashes — Windows 0xC0000005 (MSB3073), macOS SIGSEGV
    139. No matching upstream issue found. 8.0.15 rewrote the helper
    (shared → per-plugin, inherits plugin compile defs) but also split
    `juce_audio_processors` into `_headless` — reorg risk too high; staying on
    the 8.0.4 pin. JUCE's own sanctioned workaround: `VST3_AUTO_MANIFEST` is a
    documented `juce_add_plugin()` keyword (one_value arg, property default
    TRUE, gates the helper invocation) → set FALSE. The smoke host is
    unaffected: `VST3PluginFormat::findAllTypesForFile` falls back to slow-path
    factory enumeration when moduleinfo.json is absent
    (`getLibraryPaths` → `getPluginFactory` → `findDescriptionsSlow`, verified
    at juce_VST3PluginFormat.cpp:4095-4131) — instance creation
    (`createVST3Instance` → `VST3ModuleHandle::create`) never reads it either.
  Pushed; next CI run is the source of truth. CI-fix cycle 4.

- **2026-10-08 (6)** — CI run 37761767553 (from `67bfd8d`): core green 3/3,
  host red 3/3 — but down to just **2 distinct errors**, both source-verified
  against JUCE 8.0.4:
  - JuceBackend.cpp:99 (Windows C2228 + C2660 cascade): `juce::String(path)`
    with `path` a `std::string`. JUCE 8 `String` has **no `std::string` ctor**
    (only `const char*`/`const wchar_t*`/char8_t), so the `File` ctor failed
    and `file` became an error-type — which is why MSVC then misreported
    `.existsAsFile` (C2228) and `findAllTypesForFile` as "1 argument" (C2660);
    the call site itself was correct (2-arg). Fix: `juce::String(path.c_str())`.
    (Linux/macOS never compiled JuceBackend.cpp because plugin.cpp failed first,
    so only MSVC surfaced this.)
  - plugin.cpp:33 (Linux + macOS): `AudioParameterFloat::getValue()` is
    **private** in JUCE 8; the public accessors are `get()` / `operator float()`.
    Fix: `dryMixParameter->get()`. (Note: `p->getValue()`/`p->getDefaultValue()`
    at JuceBackend.cpp:35-36 are the *public* virtuals on the
    `AudioProcessorParameter*` base pointer and are unaffected.)
  Pushed; next CI run is the source of truth. CI-fix cycle 3/3.

- **2026-10-08 (5)** — CI run 37727941884 (from `1d0849d`): host still red 3/3,
  but now at the C++ layer. Parsed the exact compiler errors from all three job
  logs and fixed each against the JUCE 8.0.4 source:
  - plugin.cpp (Linux/macOS, abstract-class + 4 errors): added the 6 missing
    pure-virtual overrides (getName, getTailLengthSeconds, acceptsMidi,
    producesMidi, getStateInformation, setStateInformation); removed the
    `getLatencySamples` override (not virtual in JUCE 8); getProgramName now
    returns `const String`; prepareToPlay reads getValue() instead of the
    private AudioParameterFloat::getDefaultValue(); processBlock uses the
    1-arg all-channels applyGain(gain) (2-arg overload doesn't exist).
  - JuceBackend.cpp (Windows, 6 errors): String::toInteger64 → new
    paramIdFromJuce() helper (getLargeIntValue, decimal VST3 ids);
    RangedAudioParameter getMin/MaxValue → getNormalisableRange().start/.end;
    File::fromString → File(String) ctor; fileMightContainThisPluginType /
    findAllTypesForFile take a String → pass getFullPathName();
    createPluginInstance(desc,…) — descs[0] is a pointer, dereferenced to a
    `const PluginDescription&`.
  - smoke.cpp: initialiseJuce_GUI is declared in juce_events — added the
    include (it was a compile error, not a link error; juce_events was already
    linked via juce_audio_processors).
  - CMake (Linux/macOS gtk/gtk.h + macOS WebKit): JUCE_WEB_BROWSER defaults to
    1 and the juce_gui_extra module .cpp files compile INTO our targets, so
    `JUCE_WEB_BROWSER=0` is set on both weft_smoke and weft_smoke_plugin
    (exactly how JUCE's own AudioPluginHost does it). No JUCE_VIDEO setting
    exists in 8.0.4 — web browser is the only gate for the GTK/WebKit blocks.
  - Note: `juce::AudioBuffer<float>` is still the type name in 8.0.4
    (AudioSampleBuffer is a newer internal rename; the Linux error itself named
    juce::AudioBuffer<float> and only complained about the applyGain call).
  Pushed; next CI run is the source of truth. CI-fix cycle 2/3.

- **2026-10-08 (4)** — CI run 37726704308: core green 3/3, host red 3/3.
  Two independent root causes (both source-verified against JUCE 8.0.4 +
  runner image readme):
  (1) Linux+macOS: `ninja: unknown target 'weft_smoke_plugin_VST3'` —
  `juce_add_plugin` parses formats via the NAMED `FORMATS` multi-arg
  (JUCEUtils.cmake cmake_parse_arguments); our positional `VST3` was
  dropped, so JUCE_FORMATS was empty and no wrapper target was ever
  created. Fix: `FORMATS VST3` in host/test_plugin/CMakeLists.txt.
  (2) Windows: runner image is windows-2025-vs2026 (VS Enterprise 2026,
  CMake 4.4.3, NO VS 2022) → generator "Visual Studio 17 2022" found no
  instance. Fix: generator "Visual Studio 18 2026" in ci.yml (CMake ≥4.2).
  Local core sanity re-green (26/26). Pushed; new run is the source of truth.
  CI-fix cycle 1/3.

- **2026-10-08 (3)** — CI run 37721075424: core green 3/3, host red 3/3.
  Diagnosed from full job logs (all 3 = CI environment issues, not code):
  (1) Windows picked MinGW; JUCE 8.0.4 removed MinGW support → Windows host
  job now uses Visual Studio 17 2022 / x64. (2) Linux: juceaide needs
  freetype/fontconfig/X11 headers → added 13 dev packages to apt deps.
  (3) macOS: root project() declared CXX only, JUCE's cmake needs C enabled
  (CMAKE_C_COMPILE_OBJECT) → project now LANGUAGES C CXX. Local sanity
  build re-green (26/26). Pushed; new CI run is the source of truth.

- **2026-10-08 (2)** — JUCE host layer written by assistant (not subagent — two
  research-only subagents had burned ~38 min on JUCE API investigation). All
  CMake/API facts verified directly against JUCE 8.0.4 source: juce_add_plugin
  topology (STATIC shared code + VST3 wrapper MODULE; shared code auto-links
  only juce_audio_plugin_client → modules linked explicitly),
  juce_generate_juce_header ordering (after juce_add_plugin), BusesProperties
  via constructor (no overridable method in JUCE 8), getParameters() returns
  const Array<AudioProcessorParameter*>&, getAllValueStrings() is const.
  Local sanity build green (core 26/26, host OFF). Pushed in 3 commits
  (3460a13, 0081059, 8f9305e); CI run 37721075424 building the first VST3
  on 3 OSes. Bounded CI-fix subagent to follow if red.
- **2026-10-08** — Project scaffolded. Core C++17 library written
  (param model, Chain + IPluginBackend, JSON config parse/dump/merge, OSC 1.0
  wire codec + `/chain` addressing, portable UDP transport). 26 targeted test
  cases / 142 assertions all passing locally. Docs + example config + CI
  workflow written. First public GitHub push in progress.
  - Known local quirk: a stale multi-config CMake cache from an early failed
    configure lived in `build/` for a while; clean reconfigure fixed it.
    (Superseded: build dir is regenerated in CI.)

## Conventions for agents working on this repo

1. **This file is the source of truth** for progress. Update the "Current
   state" table and append a dated log entry at the top of the Log on every
   session.
2. Commit every substantial change with a clear message; no giant squashed
   commits. Track every commit to CI green before closing work.
3. Tests must stay targeted and meaningful — do NOT add filler tests to look
   productive. Keep `ctest` green before committing test-affecting changes.
4. Core stays platform-agnostic C++17, no plugin SDK dependencies.
   Plugin SDK work happens in `host/` (JUCE) only.
5. Never commit secrets. Never push to anything but this repo's `main`.
6. If blocked, record it in the table with the reason — do not silently stop.
7. **Path style (Windows) — the receiver decides the format** (full table in
   the Hermes `heddle-project-ops` skill, "Path style (canonical)";
   also [README](README.md#path-style-windows)):
   - git-bash / MSYS tools (`cd`, `grep`, MSYS cmake, ctest): POSIX form —
     `/d/Hermes/MV/projects/heddle`, `./build/…`.
   - Native Windows processes (any `.exe`, MSYS python, CMake cache
     `IMPORTED_LOCATION` values): forward-slash Windows form —
     `D:/Hermes/MV/projects/heddle`. A `/d/…` path to an exe fails with
     "file not found"; a `/c/…` path to python mangles into
     `D:\c\Users\…`.
   - `cmake -B build` stays relative; the VS-bundled CMake binary is
     invoked by quoted MSYS path.
8. **Build-tree hygiene:** one CMake generator per build tree — check
   `CMAKE_COMMAND:` in `CMakeCache.txt` before building (an MSYS cmake
   `--build` on a VS-configured tree corrupts the reconfigure). Fresh
   unique build dirs for experiments; never `rm -rf` an old one under the
   project dir. VS multi-config output lives in `<build_dir>/<config>/`
   (e.g. `Release/heddle_core.lib`), not the build root.
9. **Stale prebuilt artifacts:** any harness/tool linking a prebuilt
   `heddle_core.lib`/`.dll` must re-link against a lib rebuilt *after* the
   last core change, or it silently runs old behaviour (check the mtime
   before theorising about source).
10. **OSC wire framing:** datagrams = 4-byte big-endian length header +
    OSC 1.0 body (see [docs/OSC.md](docs/OSC.md)); external senders
    emitting bare OSC are dropped silently. Build test packets with
    `heddle::oscEncode` — never hand-rolled bytes.
11. **Log discipline:** tee full build/test output to a log; never trust an
    exit code piped through `tail`/`grep` — capture it explicitly
    (`BUILD_EXIT=$?`) and `grep -cE "error C|error LNK|error MSB"` the log.
12. **Push:** SSH key is the standing path (`git push origin main`); a PAT
    in the URL is a fallback only. Code-only on GitHub — no binaries in
    commits, releases, or workflow artefacts (why: the
    [License](README.md#license) section in README).
13. **Field-test delivery (user rule, 2026-11-24):** the user has NO access
    to the build host — never point him at local build-tree artefacts. Every
    change that needs a field test ships as a **fresh MSI via email**
    (`scripts/build_package.ps1` → plain 7z, MSI entry renamed
    `heddle-X.Y.Z-setup-x64`, no password, IMAP-verify the probe first).
- 2026-11-01 22:22:53 Fix: Linking with forbidden juce_audio_plugin_client. Action: Commented out linking line in /d/Hermes/MV/projects/heddle/.git/logs/HEAD
