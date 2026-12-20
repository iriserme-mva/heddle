# 00046 — HeddleInstrument: the instrument plugin form

Status: **IMPLEMENTED 2026-12-18 - build clean** (`host/heddle_instrument/`,
target `heddle_instrument_plugin_VST3`, VERSION 0.1.46). Clone of the rack
with the three instrument-form deltas: output-only bus layout (no audio
input -> DAWs list it under instruments), `acceptsMidi()=true` (DAW notes
relay via the 00041 broadcast-OSC path), ringIn fed with silence (no input
bus; FX-first chains get silence, never output-buffer garbage). Binary
identity verified (HeddleInstrument + com.heddle.instrument strings).
Runtime instrument-classification + playability = user DAW field test
(0.1.46 ship). Design below stands as built.
Design rooted in the 00044 plugin-forms section (user co-designed: audio
processor / instrument / host — same chain engine, different front door,
both host arbitrary further VSTs) and the user's runtime ask (msg 28504:
"at runtime we use the optimized settings, and feed notes from the DAW"
as ONE artifact).

## Problem

HeddleRack is an audio processor: audio in -> chain -> audio out, with the
DAW's midiBuffer relayed to inner slots (00041). It works for the runtime
case, but a DAW loads it as an EFFECT — no instrument slotting, no MIDI
track affordances, and the "optimized settings + notes from the DAW"
workflow lives inside an effect track instead of an instrument track.

## Design (v1, minimal)

- **New target `heddle_instrument_plugin`** — clone of heddle_rack with:
  - Bus layout: MIDI input + stereo audio output, **no audio input**
    (JUCE BusProperties instrument class -> DAWs list it under instruments,
    MIDI-track insert).
  - Chain loading identical to the rack (same config mechanism; chain json
    with typed slots — source slots first-class per 00044).
  - Note path: DAW midiBuffer -> existing per-slot note state (00041
    mechanism, proven by the rack relay). Source slots consume notes
    natively; processors just pass audio through.
  - `note_key`/`note_vel`/`note_dur_ms` chain keys keep working (render-
    side feed unchanged); runtime notes OVERRIDE the static key when the
    DAW sends them (relay semantics, same as rack).
- **Program change = theta/chain recall (v2, specced not built):** PC maps
  to a preset list (named chain jsons in a presets dir next to the plugin
  config); v1 ships a single-chain instrument (load one chain, play it).
- **Polyphony:** v1 inherits the 00041 per-slot monophonic latch/trig
  state; poly limits + per-note voice mgmt = follow-up task (the rack has
  the same limitation today — not a regression).

## Verification plan

1. Build clean (MSVC, full cmake path — pitfall list).
2. Load smoke: instrument-class VST3 loads in the test/rack harness.
3. MIDI->audio E2E: DAW-shaped midiBuffer relay through a source-slot
   chain renders non-silent (mirror synth_note_e2e's trig checks against
   the instrument binary).
4. User DAW field test: instrument slotting + playable from a MIDI track.

## Risks

- JUCE instrument-class bus layout differs from effect class (low: rack
  relay code is bus-agnostic for the MIDI path).
- DAW caching after MSI ship (the 0.1.45 rescan lesson) — field-test
  instructions must say "rescan plugins".
- Preset/PC recall deferred — no risk taken in v1.

## Out of scope (v1)

Program changes, multi-chain banks, poly management, sidechain, host-form
changes (heddle-host/HeddleControl untouched).