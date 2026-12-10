# 00023 — Embedded CPU logging; two measured CPU bugs fixed (0.1.26)

User ask (verbatim, 2026-12-10): "As always... can you embedd logging of
CPU usage for each module and tool" — follow-up to the cue-4 "pointless
heavy loops?" audit whose code-reading answer was "none". Measurement
immediately contradicted the audit: TWO real bugs.

## What shipped
- `core/include/heddle/cpustats.hpp`: header-only work-interval
  accumulator — `CpSlot` (relaxed atomics: ns + call count, `take()`
  swaps to zero) + RAII `CpScope` (~50 ns/section, audio-thread safe).
  Per-SECTION attribution is the only honest measure in the DAW-hosted
  plugins (shared message thread); the standalone host adds process
  totals via GetProcessTimes (arg order: creation, exit, KERNEL, USER —
  first cut had them swapped).
- Slots + `CPU-STATS` flush lines (format `name=X.XXms/s(Y.YY%,n=CALLS)`):
  - control (fieldLog): timer, pump, start, readInputs, save, discover,
    uiTick — flushed from the 200 Hz processor tick (runs editor-closed).
  - rack (bridgeLog): procTimer, uiTick, launch — flushed from the 1 Hz
    processor tick.
  - host (logInfo → file tee): oscTimer, oscHandle, pace, audio,
    automation, model + process user/kern totals — flushed from the 5 ms
    OSC timer.
- Env knobs: `HEDDLE_CPULOG=0` disables; `HEDDLE_CPULOG_SEC=<1..3600>`
  interval (default 10).

## BUG 1 — idle host spun a full core (host_main.cpp RingPump::run)
The non-busy path re-anchored `target = now`, then the inner sleep loop
saw `now >= target` and broke INSTANTLY — pure spin while the ring was
empty (the "Sleep until the target — no busy-spin" comment described the
PRE-re-anchor version). Measured: one thread ~100% user since process
start (per-thread PowerShell sampling: +9.5 s CPU per 8 s wall), all
instrumented sections <0.5%. Every idle/orphaned host burned a core —
plausibly the machine heat when orphans accumulated after Ableton
crashes. FIX: idle path re-anchors to `now + 2 ms` (restart latency
stays sub-block; ~500 wakeups/s at µs scale). Verified: idle host
`process=0.00ms/s`, per-thread zero growth over 5 s windows.

## BUG 2 — rack blocked the DAW message thread 200 ms/s (rack_plugin.cpp)
Lazy ring attach called `AudioRing::open(..., 100)` per ring UNCONDITIONALLY
every 1 Hz tick; with no host present = 2×100 ms blocking of the SHARED
message thread. Measured: `procTimer=217.51ms/s (21.75%)` — a 200 ms
Ableton freeze every second while "waiting for heddle-host" (candidate
contributor to Ableton jank/crash reports). FIX: gate open attempts on
`heddleHostRunning()` (process-snapshot scan, ~2 ms/s at 1 Hz); retry
next tick when a host just launched. Verified: `procTimer=4.10ms/s
(0.41%)` — 53× reduction.

## Measured baselines (4 s windows, idle-ish)
control: timer 1.50ms/s(0.15%) pump 1.29(0.13%) uiTick 0.60(0.06%) —
the 200 Hz pump confirmed negligible WITH DATA. host: oscTimer
2.48(0.25%) model 0.91(0.09%) process 0.00 idle. rack: procTimer
4.10(0.41%).

## Lesson (recorded for future audits)
Code-reading audits miss timing bugs hidden behind honest-looking
comments; per-section measurement found both in one session. The
CPU-STATS lines make every future "is X heavy?" question self-answering.

## Ship + provenance
Build-time hash `889b957` (ship dir + MSI token) = amended commit
`12959df` (cpustats.hpp was missed by `git add -u`, amended before
push; content identical, header was already in the built tree).
7z 20,271,559 B sha `493fe8cd92288640…`; emailed (probe→IMAP→Sent
verified). Gates: build green, core tests pass, dark 0, preserve 30/30,
all three modules live-verified (incl. per-thread external sampling).
