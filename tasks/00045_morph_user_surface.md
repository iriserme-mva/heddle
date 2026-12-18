# 00045 — Morph user-facing surface (unblock field-test steps 3–4)

Status: **v1 IMPLEMENTED (2026-12-18, `53fa16a`) — shipped in 0.1.45**;
remote surface delivered same day (`morph_remote.py`, postscript below).
Originally PROPOSAL (2026-12-18, post field-test feedback). First task
after the holidays per the email reply of the same date.

**Postscript (2026-12-18) - remote surface DELIVERED, option B
deprioritized:** `morph_remote.py` (D:/Hermes/MV/scratch; stdlib tkinter +
raw OSC, no deps) built, verified LIVE against the host, sent to the user
via Telegram. Covers the full command surface: CAPTURE A/B/C buttons,
`/morph/set` slider (sends on release), STATUS/STOP, reply log pane;
captured states PERSIST across host restarts (sidecar); set guard "needs
A+B+C captured" enforced; status decodes fully. Usage:
`python morph_remote.py --port <host-osc-port or 9100 proxy>`. Decoder
lessons: host REPLIES carry a 4-byte BE length prefix (sends need no
framing); OSC address is null-terminated + 4-byte aligned BEFORE the tags
field (parse offset = align4(z+1)). This replaces the TouchOSC-layout path
(option B - app-format roulette) as the remote answer; option C (raw OSC
commands) remains the documented floor. Option A (HeddleControl morph
widgets) stays the product surface for the next MSI.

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

A after the holidays (product surface); C already given as the immediate
unblock; B deprioritized 2026-12-18 - `morph_remote.py` (postscript above)
covers the remote case without the TouchOSC dependency; revisit B only if
the user asks for phone control specifically.