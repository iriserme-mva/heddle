---
name: heddle-ops
description: Operate a Heddle install - OSC surface, morph collections, match pipeline, silent MSI.
---

# Heddle ops skill

Agent-facing operating guide for Heddle (Windows VST3 chain host + control
surface). Ships inside the MSI at `<INSTALLDIR>\skills\heddle-ops\`.

## Pieces

- `heddle-host.exe <chain.json> [--audio null|wasapi] [--osc-port N]
  [--duration S]` - runs a plugin chain, drives it over OSC/UDP, replies go
  back to the sender's port. `--audio null` = headless (CI/E2E).
- Chain json: `{"slots": [{"id": "smoke", "plugin": "<abs path .vst3>",
  "enabled": true, "params": {"Gain": 1.0}}, ...]}` - params keyed by TITLE.
- `HeddleControl.vst3` - control-surface plugin (TouchOSC etc.): routes OSC
  to chains; `only-control` mode + discovery.
- `heddle-match.exe` / `heddle-render.exe` - offline optimizer + renderer.
- Logs + match captures: `%USERPROFILE%\Heddle\`.

## Discovery (start here)

`/chain/commands` -> the full command catalog (one TAB-separated line per
command: address, args, description). 15 commands as of 0.1.45: chain param
sets, `/morph/*`, `/morph/collections/*`, `/chain/match/*`. In the control
plugin, discovered commands become draggable BUTTON entries - drag once,
works forever; no raw-mode config needed for day-to-day use.

## Chain control

- Set a param: `/chain/<slot-id>/<Param Title>` with a float arg.
  Ack: `/reply/<slot-id>/<Param Title>`.
- Param values are plugin-normalized (0..1) unless stated otherwise.

## Morph (A/B/C + engine)

- `/morph/capture/<A|B|C>` - snapshot live values (sidecar
  `<chain>.morph.json`, v2 format; v1 files load as empty).
- `/morph/load/<A|B|C>` - apply a captured state.
- `/morph/set <0..1>` - live engine position (float arg, OSC string, or
  address-encoded all work). `/morph/stop` halts. `/morph/status` reports
  `pos=`, interpolated `vals=`, `managed=`, `coll=`.

## Morph collections (N-state)

- `/morph/collections/add <name>[/<state>]` - snapshot live values into a
  named ordered collection (auto state names s1..sN; explicit name replaces).
  Caps: 64 states / 32 collections.
- `/morph/collections/list` - name, count, selected idx, state names.
- `/morph/collections/select <name>[/<idx>]` - jump-apply a state (idx is
  1-based; a state NAME also works); marks it selected.
- `/morph/collections/interp <name> <0..1>` - piecewise-linear over the
  ordered states with per-param domain rules (log params interpolate in log
  space, gains linear, categoricals snap). Reports up to 24 evaluated
  values (`vals=slot|id:Title=v;...`) - this is the manifold-surface output.
  N=3 reproduces `/morph/set` exactly (p=0.5 lands on the second anchor).
- `/morph/collections/delete <name>`.

## Sound matching

- One-shot: `/chain/match/run <secs>` - captures a window, auto-fits an EQ
  correction and applies it. Status: `/chain/match/status`. Manual pieces:
  `/chain/match/capture`, `/chain/match/ref <path>`, `/chain/match/apply
  [metaPath]`. Captures + meta land in `%USERPROFILE%\Heddle\match\`.
- Offline: `heddle-match.exe` - optimizer over a family of reference wavs
  (`--features v0|v2|v3`, `--folder DIR`, `--explore`, `--fit dry.wav
  wet.wav ref.wav`). PITFALL: default `--params` manages only the 6
  always-on static flags; pass the full param list explicitly or the search
  "converges" in ~70 evals on noise.
- Batch: `scripts/batch_render.py --chain chain.json --in DIR [--out DIR]`
  renders every wav in a folder through a match-exported chain.

## Install / service notes

- Silent MSI: `msiexec /i heddle.msi /qn` - BACKSLASH paths only.
- Install path is remembered (registry `HKCU\Software\Heddle\Remembered`);
  upgrades preserve user-chosen dirs.
- Test silently: per-user variants only; verify paths after install.

## Troubleshooting

- No ack: wrong UDP port (host listens on `--osc-port`; replies to sender).
- `coll: no such collection` - sidecar not written yet (no add since the
  v2 sidecar existed) or chain file changed (sidecar is per-chain).
- Match says "no band-EQ slot" - the chain needs a plugin exposing
  `Band N Frequency` params (the fit applies bells there).
- Host dies on malformed morph input is a bug - `/morph/*` inputs are
  type-guarded; report with the log tail from `%USERPROFILE%\Heddle\`.