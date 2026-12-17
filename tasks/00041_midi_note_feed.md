# 00041 — MIDI note feed: optimization-time injection + runtime DAW passthrough

Status: **IN PROGRESS (design recorded 2026-12-17, attended directive)**.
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