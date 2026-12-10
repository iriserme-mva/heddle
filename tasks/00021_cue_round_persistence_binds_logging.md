# 00021 — Cue round: persistence, binds, logging, loops (0.1.24)

User cue round (2026-12-10, verbatim):
1. "The spurious 2 connection from reg had unreasonably high port like 50k, suggestion either some connecting side auto port is logged to reg ... Or misinterpreting missing values as wrong random port due to sort of overflow."
2. "Even more l, when I manually started the host, I still couldn't connect to it from heddle control, to fetch the functions."
3. "Imaging I have two lanes with 1 instance of handle rack, Autostart and autoclose, ableton crashes ... Then I restart. Will it open new host? Will ports conflict? Autoclose second? Not clear errors in logs? Is this desired behaviour?"
4. "does control, rack, or host do any pointless heavy loops that could be replaced with event based synchronisation?"
Follow-ups: "In the last Version I tested (yesterday evening, 1.19?) Ableton didn't persist anything" + "I mean in table of h.control" + "And neither discovered surfaces or controls, or number of lanes in general on table"

## Findings + fixes (commit e75e0b5, shipped 0.1.24)
- **Persistence (cue 1.5, the big one)**: Ableton returns NO VST3 state for
  HeddleControl (user field-confirmed) -> the whole table (targets incl.
  names/count, routes to discovered params, listen fields, mode) reset on
  every reopen. FIX: ~/HeddleControl/settings.json (rack-pattern): ctor
  load (defaults < file < preconfig env), save on every committed edit
  (readInputs tail / commitConfig / resyncFromState). ensureStarted() then
  routes from the file config with zero DAW state. Verified: seeded
  2-target file -> "settings file: loaded 2 target(s)" in both ctor
  instances (factory enumeration + real).
- **SO_REUSEADDR on Windows = multiple LIVE binders** (cue 2's real
  defect): a stale holder + a new host silently SHARE a UDP port ->
  delivery roulette ("couldn't connect to fetch the functions"). The
  responder itself was proven fine (live python /chain/query round-trip
  on 9100 -> full slot list). FIX: exclusive bind on Windows (POSIX
  keeps the flag); clash now fails honestly + logged. Verified live:
  A held 9101, B failed with the ERROR line, nothing registered.
- **Host logging was stderr-only** (cue 3 "not clear errors"): hidden
  spawns (CREATE_NO_WINDOW) and double-clicks discard it. FIX: file tee
  to <HEDDLE_LOGDIR or ~/Heddle>/host-<pid>.log + forensics lines
  (launch args, bind attempt WITH port SOURCE, registry publish, detailed
  bind failure). Verified: full sequence in file, both success and
  failure paths.
- **50k ports (cue 1)**: ephemeral ports of auto-started hosts
  (--osc-port 0 -> Windows dynamic range). Two lanes -> two hosts -> two
  entries. Dead ones swept (0.1.23: 2-field pid parse + image-name pid
  reuse guard); LIVE ORPHANS after a crash are real processes --
  "not clear errors" + orphan accumulation = discussion items 1-2 below.
  The overflow hypothesis was disproven (parser reads digits before the
  first comma; pid0-trust hole fixed in 0.1.23, not a port artifact).
- **Cue 3 matrix (from resolveIdentity, code-verified)**: crash -> no
  vst-down -> hosts survive; restart -> state prefix + registry entry +
  live pid -> RE-ATTACH (log "reattached to surviving host"), no new
  host, no port conflict; dead pid -> entry swept -> fresh launch
  (unique ephemeral port, no conflict); autoclose fires on the next
  CLEAN shutdown (vst-down auto=1).
- **Cue 4 audit: no pointless heavy loops.** Audio threads sleep (no
  spin); OSC pumps = non-blocking 5ms probes (200Hz wakeups, us-scale);
  UI timers 1-4Hz; discover spin bounded 1.5s click-only; closehost
  500ms single-file stat. Nothing worth rewriting; event-driven
  alternatives (WSAAsyncSelect, ReadDirectoryChangesW) rejected as
  complexity without measurable gain at this scale.

## Verification
build RC=0; ctest 100%; exclusive-bind live test; file-persistence live
test; DBG-STATE save-side pair observed working; dark 0; preserve 30/30;
bld=0.1.24 banners. Ship: MSI + 7z 20,278,808 B sha `5a394740ad9af2a4…`,
emailed (probe->IMAP->Sent verified).

## Discussion items (user decision)
1. Orphan hosts after CRASH: (a) leave + tooltip/manual kill, (b) host
   watches rack pid, exits when it dies, (c) job-object
   KILL_ON_JOB_CLOSE (race-free kernel equivalent of b). Re-attach
   WITHIN a live session unaffected by (b)/(c). Leaning (b)/(c).
2. Re-attach keeps the host's RUNNING chain even if the rack config was
   edited while Ableton was down. Option: config hash stamped in the
   registry; mismatch -> warn / re-launch.

## Test-environment note
git-bash `( native.exe & )` launches leave a small pre-main ghost
process per launch (MSYS fork artifact; no logs, dies with the session).
Not a product defect -- real spawns (rack via JUCE ChildProcess) don't
go through MSYS. Also: reg.exe takes SINGLE-slash flags (/v /f) in this
shell; `//v` = "Invalid syntax".

## Addendum (CI fix): portable pid in host logging

The 0.1.24 log lines called `::GetCurrentProcessId()` (Win32-only)
unguarded in `hostLogPath` and the launch log -> both POSIX host jobs
(ubuntu, macos) failed "Build (Linux / macOS)". Fixed with a
`currentPid()` helper (getpid on POSIX); Windows branch of
writeHostRegistry keeps the direct call (already guarded). Windows
artifacts unaffected (the shipped 0.1.24 MSI built fine); CI-only fix,
no version bump.
