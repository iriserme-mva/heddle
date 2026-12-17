# 00040 — /morph/ passthrough from the control surface (ONLY-CONTROL mode)

Status: **GO — implement with sensible defaults** (Miha, voice 2026-12-16:
"I have no idea what you're talking about, so implement with sensible
default"). SCOPE EXPANDED by the same message — the discovery gap is the
real item: host-level commands (/morph/*, /chain/match/*) are NOT in the
control plugin's discovery list, so they cannot be dragged onto buttons.
Requirements from his voice:
1. Discovery exposes host commands as BUTTON/command entries (no param, or
   on-off param), PARALLEL to VST params (not exclusive - "in parallel to
   controlling" confirmed as the design).
2. Buttons needed: morph capture (per state), /chain/match/run (one-shot
   capture->fit->apply), /chain/match/apply, match/capture, morph/set
   trigger, etc. - draggable/routable in the control UI + TouchOSC.
3. /chain/match/run one-shot + status visible in the controller (no extra
   visualizer needed - "I don't need something more visual").
4. Morph states evolve A/B/C -> COLLECTIONS (add-to-collection / select
   from collection / interpolate) - feeds 00036 manifold surface.
Mode semantics (verified in code 2026-12-16): click cycles
off -> only-control -> raw; "full" = legacy alias of "raw" (full
passthrough to host, replies to packet source); only-control = control's
own traffic only; off = inert.

## The question that spawned it

Miha (email #178, 2026-12-16 15:22, thread "Re: Heddle 0.1.44"): wants
to drive the 0.1.44 morph engine from his TouchOSC surface and asked
whether /morph/ is exposed by discovery on control.

## Verified facts (code-read 2026-12-16, tree at 0.1.44 / c18faaf)

1. **DISCOVER lists plugin params only.** The control's DISCOVER issues
   `/chain/query` + bare `/chain/<slot>` (QueryAll) per target and lists
   slots/params (`proxy_engine.hpp` discover(); `control_plugin.cpp`
   header L16-17). `/morph/*` is a HOST extension namespace
   (`host_main.cpp` L1873, deliberately outside core `classify()`), not
   a param — it can never appear in a discover list. Answer to the
   question: NO, by design.
2. **ONLY-CONTROL mode cannot carry /morph/*.** pump() rewrites every
   route hit into `/chain/<slot>/<param>` with exactly one mapped float
   (`proxy.cpp` L385-388); the `/chain/` prefix is hardcoded. A route
   typed as `/morph/set` would arrive at the host as `/chain/...` and
   fail slot resolution.
3. **FULL (raw) mode carries it, but breaks routed controls.** Raw mode
   forwards every address as-is to every enabled target (`proxy.cpp`
   L407-415) and ignores routes — his /xy1-style surface addresses would
   hit "unknown address" on the host. Not a drop-in.
4. **Replies never echo to the surface** (by design, `proxy_engine.hpp`
   L23-27); `/reply/morph` only lands in the control's reply log
   (0.1.34 visibility). So even in raw mode, /morph/status is a log line,
   not a surface readback.
5. **Zero-code path works today:** TouchOSC can send `/morph/*` straight
   to the host's UDP port. The decoder auto-detects bare OSC 1.0
   (`osc.cpp` L113-135 — TouchOSC's native framing), the host handles
   /morph/ from ANY sender and replies to the packet source
   (`lastSrc_`, `host_main.cpp` L2315+), so /morph/status returns
   directly to TouchOSC.

## Proposal (if Miha wants morph inside the existing control topology)

A passthrough prefix rule in ONLY-CONTROL mode:

- Config: a small list of verbatim prefixes (start with `/morph/` only;
  keep it closed, not a general "forward anything" escape hatch).
- pump(): if `m.addr` starts with a passthrough prefix, forward the
  message AS-IS to the route's target (which target? the first enabled
  target, or a per-prefix target field — decide with Miha; his topology
  is currently one host, so "first enabled target" is probably enough).
- Replies: unchanged (drained into the control reply log). Surface
  readback of /morph/status would need the engine to echo replies to the
  surface — bigger change, explicitly NOT in scope unless asked.
- Editor UI: one line in the mode/learn panel area; persisted in plugin
  state like the rest of the config.
- Wire framing: host<->control internal traffic is length-prefixed; the
  host decoder accepts both framings, so as-is forwarding is safe.

## Out of scope / rejected alternatives

- Switching him to FULL mode wholesale (breaks existing routes).
- Echoing target replies back to the surface (loop risk; separate design).

## Decision needed from Miha

- Does he want the passthrough feature, or is direct TouchOSC->host for
  the 5 morph commands enough?
- If yes: one target or per-prefix target?
