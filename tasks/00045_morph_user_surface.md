# 00045 — Morph user-facing surface (unblock field-test steps 3–4)

Status: **v1 IMPLEMENTED (2026-12-18, `53fa16a`) — shipping in 0.1.45**.
Originally PROPOSAL (2026-12-18, post field-test feedback). First task
after the holidays per the email reply of the same date.

**v1 as built:** HeddleControl **MORPH PRESETS** button (no separate
widgets) — seeds six command-route rows via the 00040(a) mechanism:
`/morph/captureA|B|C` (fixed string arg), `/morph/set` (float 0..1
passthrough — proxy command routes with EMPTY cmdArg pass surface args
through, proxy.cpp:384-403, so the slider IS the morph position),
`/morph/stop`, `/morph/status`. Idempotent + lock-aware; `cfg_.routes`
store + ctor-loop rows (APPLY round-trips). Strings verified in the
built `heddle_control_plugin_VST3` binary. E2E (task item 3) runs
against the shipped build in the field test (steps 3-4 of the 0.1.44
plan); headless E2E harness = optional follow-up.

## Problem (user feedback, msg/email #29, 2026-12-18)

0.1.44 field test: steps 1, 2, 5 **perfect**; steps 3–4 (morph operations)
**could not be tested - "no UI exposed for the morph interface"**. True by
design-so-far: morph is host-side only (host holds A/B/C states, interpolates
on the audio thread; plugins know nothing; HeddleControl can ROUTE /morph/*
via route rows but exposes no dedicated widgets). The capability shipped
(00034 M1/M2, 00040(c) collections) but has no user surface - the classic
"built the engine, forgot the steering wheel" gap.

## Command surface (already live, from host_main.cpp)

- `/morph/capture <A|B|C>` - snapshot live normalized param values (auto-save
  to <chain>.morph.json)
- `/morph/set <p 0..1>` - morph position (atomic double; audio thread reads
  per block; morphLerp3 across A/B/C; collections piecewise when selected)
- `/morph/status` - captured states, active collection, coll=<n>
- `/morph/stop` - freeze engine
- `/morph/load` - restore persisted states
- `/morph/collections/{add,list,select,interp,delete}` - named collections
  (caps 64 states / 32 collections)

## Options

- **A. HeddleControl morph widgets (RECOMMENDED)** - capture A/B/C buttons,
  position slider -> /morph/set, status + stop buttons; collections select
  row if space. Native, ships in the next MSI, no extra app for the user.
  Cost: JUCE UI work + control-plugin rebuild + MSI re-ship (~attended
  sessions).
- **B. TouchOSC layout file** - fastest (no build), but depends on the user
  running TouchOSC and the host's OSC port reachable from his phone; format
  fragility risk. Interim-friendly, not the product answer.
- **C. OSC commands from any tool (interim, shipped via email 2026-12-18)** -
  the exact five addresses above; works tonight with any OSC sender.

## v1 scope (option A)

1. Control plugin: morph section - 3 capture buttons (string arg), 1 slider
   (float 0..1, sends /morph/set on move), status button (renders /reply
   fields), stop button.
2. Wire via the existing 00040(a) command-route mechanism (no new protocol).
3. E2E: control -> host -> morph state change verified headless (capture A,
   capture B at different knobs, set 0.5, status reports both).
4. MSI component update + ship.

## Decision

A after the holidays; C already given as the immediate unblock; B only if
the user asks for phone control.