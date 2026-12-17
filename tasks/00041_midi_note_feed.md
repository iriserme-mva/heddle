# 00041 — MIDI note feed: optimization-time injection + runtime DAW passthrough

Status: **IMPLEMENTED + E2E-VERIFIED 2026-12-17 (watchdog resume); REMAINING =
user DAW field test of the rack + the drum-mapping run** (see record below).
**Render-side feed added same day (attended):** chain-json slot keys
`note_key`/`note_vel`/`note_dur_ms` (absent = legacy byte-identical) ->
heddle-render triggers one note per render (latch or trig) and heddle-match
triggers per theta evaluation (released after the measured render). A/B
proof: Surge chain with note_key 36 renders **−20.3 dBFS** (peak 0.768),
without renders **−180 dBFS**; core suite 100%. This unblocks synth chains
in the optimizer (drum-mapping run).
User directive (msg 28504): *"For optimisation we need to feed notes, at
runtime we use the optimized settings, and feed notes from the DAW."*
This supersedes the generator-side-only reading of decision (a): the CLI
route cannot feed the optimization loop, and runtime note feed requires the
DAW-hosted chain plugin to pass MIDI through to inner plugins.

## Problem

Surge XT (any MIDI synth) renders **silence** in heddle's audio-only chain:
`host/src/JuceBackend.cpp:372-373` passes an **empty MidiBuffer** to
`plugin->process()`. Verified 2026-12-17 (watchdog session): synth-only
probe −91.0 dB vs FX-only −19.8 dB on the same material. No MIDI path
exists anywhere in host or rack today (grep: no MidiBuffer/noteOn outside
this call site).

## Target architecture (two note sources, one injection point)

1. **Optimization / offline render (host-side):** OSC note commands feed
   the synth inside heddle-host / heddle-render:
   - `/chain/<slot>/note <key> [vel]` — latch note-on (held until notoff)
   - `/chain/<slot>/notoff [key]` — note-off (all if key omitted)
   - `/chain/<slot>/trig <key> <vel> <dur_ms>` — one-shot (auto note-off),
     the percussion/one-shot mode the drum-mapping optimizer needs
   Per-slot atomic note state written on the OSC thread; the render path
   consumes it per block.
2. **Runtime (DAW-side):** the DAW-hosted chain plugin (HeddleRack — verify
   its processBlock) **forwards the DAW's midiBuffer** to inner plugins.
   User recalls the optimized settings (chain json / matched theta), plays
   notes from the DAW; no heddle-side note logic involved.

## Implementation sketch

- `JuceBackend`: per-slot note state (atomic key/vel/active + trig deadline
  in samples); at the `process()` call site build the MidiBuffer for the
  block (noteOn once at block start for latched notes; trig = noteOn +
  noteOff at +dur). **No allocations in the block path** — reuse a
  member MidiBuffer; MidiMessage on the stack. No notes = empty buffer =
  **byte-identical behavior for every existing chain** (hard requirement:
  M2 morph E2E + match E2Es must stay green untouched).
- `host_main.cpp`: OSC handlers for the three commands (catalog + status
  updates; commands appear via `/chain/commands` → control UI buttons for
  free, per 00040(a) routes).
- `heddle_rack`: passthrough — check current processBlock; if it already
  forwards `midiBuffer` to inner process() calls, nothing to do; if empty,
  wire it (same no-alloc discipline).
- Channel/voice: single channel 0 per slot initially (multi-slot = each
  slot gets its own channel offset or per-slot channel arg — keep v1
  minimal: channel 0, note per slot state).

## Acceptance

- E2E `scratch/synth_note_e2e.py`: host with chain_surge_only.json +
  `/chain/surge/trig 36 100 400` → rendered wav **non-silent** (> −60 dBFS
  RMS, expect ≈ −20..−6 dBFS); latch mode sustains (tail energy present
  after trigger window); notoff stops it; no-notes render unchanged
  (regression: existing chain renders byte-identical).
- Catalog shows the three commands; control-route E2E forwards them
  verbatim (00040(a) machinery).
- Rack passthrough: code-level check + user DAW test (Reaper/any VST3
  host) documented in the task record.
- Core suite 176/176 + morph/match E2E green (no legacy behavior change).

## Out of scope (v1)

MPE, per-slot MIDI channels, MIDI CC feed (parameter morphing via CC),
plugin-side clock sync, DAW-side preset recall tooling (theta → chain json
conversion is manual/scripted for now).

## Lineage

Depends on: 00035 (match pipeline this feeds), 00040(a) (command routes
that will carry the note commands), synthfx_groundwork NOTES.md (silence
proof, param subset proposal). Feeds: the drum-mapping experiment (99Sounds
kicks vs Surge param space) and the augmentation cloud (notes × params ×
FX renders).

## Implementation record (2026-12-17, watchdog resume of the dropped turn)

The dropped turn had committed only this task doc (`655bab8`); the resume
implemented the whole feed and verified it.

**What shipped**

- `host/src/JuceBackend.{hpp,cpp}`: per-slot note state — `Slot::NoteFeed`
  (message-thread atomics: latchKey/latchVel; trigSeq + payload with
  trigSeq as the release flag) + `Slot::NotePlay` (audio-thread bookkeeping:
  clock, latch-sounding flag, pending trig + deadline frame). Public
  `noteOn/noteOff/noteTrig` (message thread); `consumeNoteFeed()` appends
  the block's events inside `processChannels()` right before
  `inst.processBlock` (the old empty-`MidiBuffer` call site). Latched notes
  transition at block boundaries; trig one-shots carry the note-off deadline
  across blocks; a re-trigger cuts the previous one-shot. `setProcessSpec`
  records the rate for dur_ms → samples. Slot move ctor/assign transfer the
  note state value-wise.
- `host/src/host_main.cpp`: `/chain/<slot>/{note,notoff,trig}` +
  chain-level broadcast `/chain/{note,notoff,trig}` (the rack's feed form),
  routed in `handleOsc` BEFORE `classify()` (reserved words, like
  quit/status — a param literally named "note"/"trig" is shadowed; accepted
  v1 trade-off). Int args (floats accepted, rounded); key 0..127,
  dur_ms 0..60000 validated; reply `/reply/note` with `ok=N/M`. Six catalog
  lines added to `/chain/commands`. Header protocol doc updated.
- `host/heddle_rack/rack_plugin.cpp`: processBlock now takes the DAW's
  `midiBuffer` and forwards note-on/off edges to the host as broadcast OSC
  (`sendNoteOsc`, fire-and-forget UDP, same pattern as `sendVstDownOsc`).
  DESIGN NOTE: the task doc's "forwards to inner plugins" premise did not
  hold — HeddleRack hosts no inner plugins; it is a ring-buffer bridge to
  the separate heddle-host process. The runtime feed therefore relays via
  the host's broadcast OSC surface (all enabled slots; FX slots ignore note
  events). Bypassed/disconnected → no feed (consistent with the dry path).
- v1 limits (documented, intentional): raw in-block VST3 path
  (`rawProcess`) carries no notes — note feeding targets the JUCE
  processBlock path (host fast path + heddle-render/smoke CLIs); one latched
  note + one pending trig per slot; channel 0; notoff clears the latch
  regardless of key; mid-block notoff lands at the next block boundary.

**Verification (all green)**

- Core suite: 176/176 cases, 4528/4528 assertions (MSYS2 build-mo; core
  untouched — regression floor).
- MSVC build-msvc-perf2 Release: `heddle-host` + `heddle_rack_plugin_VST3`
  BUILD_EXIT=0, artifact mtimes verified.
- E2E `D:/Hermes/MV/scratch/synth_note_e2e.py` (null-audio host +
  chain_surge_only.json, audio proof via the 00035 capture machinery):
  trig 36/100/400 → wet −11.8 dBFS; latch sustains (tail quarter
  −7.8 dBFS); notoff → floor; broadcast note → −9.7 dBFS; idle no-notes
  capture → floor (byte-identical legacy path); catalog lists the commands;
  error surfaces (unknown slot, bad key) reply correctly. ALL PASS.
- Regressions: morph E2E (00034 M2) PASS on the rebuilt host; match-run E2E
  (00040a) PASS — `apply=4 bells` on a TDR Nova chain (the smoke chain has
  no band-EQ slot; the E2E needs one — use `nova_chain_00041.json`).
- Harness pitfall found + fixed in the E2E template's framing: the OSC
  type-tag string is NUL-TERMINATED; without it a ≥3-tag section bleeds into
  the payload (host `DBG-DECODE-FAIL`). 2-tag messages only "worked" by
  accident. Also: the capture ack is "match: capturing …" (waiting on the
  log wording desyncs the phase — the note then lands after the window).

**Remaining**

- User DAW field test: load HeddleRack in a VST3 host with the chain, play
  notes, confirm the synth sounds with the optimized settings recalled.
- Drum-mapping run: 99Sounds kicks vs Surge subset
  (`match_assets/synth_subset_proposal.txt`), v3 CMA 4500 seed 101, FULL
  param list (`--params` pitfall) + 4-section compare MP3s. The optimizer
  now drives notes via `/chain/<slot>/trig` (or the broadcast form).
- The old "NOTES.md fold into tasks/00035" item is moot: no NOTES.md exists
  anywhere; its content (silence proof, param subset) lives in
  `match_assets/synth_subset_proposal.txt` + this doc, and 00035's header
  was already updated (`b35c8ca`).