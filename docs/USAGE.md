# Heddle usage guide (0.1.46) — with examples

Everything below runs on the installed product (`C:\Program Files\Heddle\`
by default, VST3s wherever the installer pointed them — rescannable in any
DAW afterwards).

## 1. The host (chain runner + optimizer)

Start a host process over a chain json (any chain — synth, FX, or hybrid):

```
heddle-host.exe "C:\path\to\chain.json" --audio null --osc-port 9073 --duration 3600
```

- `--duration N` = auto-close after N seconds (omit for run-forever;
  close manually with Ctrl+C or `/chain/quit` on the OSC port).
- `--audio null` = headless software clock; `--audio system` (default) =
  real audio device.
- OSC commands: `/chain/query`, `/chain/commands` (catalog), `/morph/*`,
  `/chain/<slot>/{note,notoff,trig}` + broadcast forms.

## 2. Sound matching (the core loop)

Point the optimizer at a target sound and a family of reference sounds:

```
heddle-match.exe --source target.wav --folder C:\path\to\family\ ^
  --chain chain.json --params "slot:Param A,slot:Param B" ^
  --features v3 --optimizer cma --max-evals 2500 --rng-seed 101 ^
  --warmup-sec 0.5 --eval-gap-sec 2.0 ^
  --out best.wav --json best.json --report best.md
```

- `--params` is MANDATORY in practice: omitting it manages only the 6
  always-on static flags and "converges" in ~73 evals (false result).
- `--eval-gap-sec 2.0` for any chain with synth (source) slots — release
  tails otherwise poison later evaluations (see tasks/00043).
- Deterministic synths: pin key-sync params in the chain (e.g. Dexed
  `Lfo Key Sync` / `Osc Key Sync` = 1) — runs become bit-identical.
- The report's percentile line calibrates the result against the family's
  own pairwise spread: near/below the median = inside the family's
  variation; far above = missed.

Worked example (the riser mapping, 0.1.45-era): target = a 3 s riser,
family = 14 riser WAVs, chain = Dexed FM with 36 managed dims →
initial 24.69 (99.5th pct) → final 12.86 (12.46th pct).

## 3. Morph (three-state interpolation)

Capture up to three knob states, then slide between them live:

```
/morph/capture "A"     ; snapshot current params
; ...change some knobs in the plugin UI...
/morph/capture "B"
; ...change again...
/morph/capture "C"
/morph/set 0.5         ; position between A/B/C (0..1)
/morph/status          ; what's captured, active collection, position
/morph/stop            ; freeze
```

States persist in `<chain>.morph.json` next to the chain. `/morph/set`
refuses until A+B+C are all captured (by design).

### 3a. Morph remote (easiest path)

`bin\morph_remote.py` (installed with the MSI; stdlib-only tkinter):

```
python "C:\Program Files\Heddle\bin\morph_remote.py" --port 9073
```

UI: CAPTURE A/B/C buttons, position slider (sends `/morph/set` on
release), STATUS/STOP, live reply log. `--port` = the host's OSC port
(direct), or 9100 for the proxy when using seeded routes.

### 3b. HeddleControl MORPH PRESETS (proxy-routed path)

In the HeddleControl plugin: press **MORPH PRESETS** (next to + ADD
ROUTE) → six command routes appear (`/morph/captureA|B|C`, `/morph/set`,
`/morph/stop`, `/morph/status`, amber rows) → **APPLY**. A surface
(TouchOSC or any OSC tool) then sends those six addresses to the proxy
(port 9100) and the proxy forwards them to the host verbatim.

## 4. Plugin forms (same engine, different front doors)

- **HeddleRack** (audio processor): load on an audio track; DAW audio
  flows through the chain; DAW MIDI on the track is relayed to inner
  synth slots.
- **HeddleInstrument** (0.1.46, instrument form): appears under
  INSTRUMENTS in the DAW; no audio input — the track's MIDI plays the
  chain's source slots directly (notes relay to the host as broadcast OSC
  note commands). Use it as "the matched synth patch, playable from the
  DAW". FX-first chains get silence into their input (instrument form is
  for source-slot chains; use the Rack for FX chains).
- **HeddleControl**: the proxy configuration surface (routes table,
  discovery list, command catalog, MORPH PRESETS).
- After ANY install/upgrade: **rescan plugins in your DAW** — overwritten
  .vst3 files don't update a DAW's cached binary otherwise.

## 5. Field-test checklist (what a release verification looks like)

1. Install MSI (per-machine, UAC prompt normal) → DAW rescan.
2. HeddleRack on a track with a chain → audio flows.
3. HeddleInstrument on a MIDI track with a source-slot chain → notes play.
4. HeddleControl: MORPH PRESETS → APPLY → rows appear (amber).
5. morph_remote.py against the host port → capture A/B/C, slide, hear it.
6. heddle-match on a small family → report + percentile + best.wav.

## 6. Where things live

- Repo: `D:\Hermes\MV\projects\heddle` (code only — no binaries in git).
- Task docs: `tasks\000NN_*.md` (design + evidence per feature).
- STATUS.md: release ledger (what shipped, when, hashes).
- Assets/chains/reports: `D:\Hermes\MV\scratch\match_assets\`
  (LICENSES.md governs every third-party binary there).