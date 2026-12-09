# 00014 — vst-down lifecycle: host asks / auto-closes when a VST shuts down

**Status:** BUILT + LOCALLY VERIFIED (T1–T6, T8 matrix green), shipped 0.1.16f (`da4da5a`), emailed. Ableton field test pending (Miha).
**Requested:** 2026-12-09 (Telegram, spec refined across three messages: triggers, auto-close-no-confirmation, per-chain hosts).

## Spec (as delivered)
- **Trigger**: Rack editor closed / Ableton exits (Rack sends), Link editor closed / unloaded (Link sends) → OSC `/heddle/vst-down [who, chainPrefix] auto` to the chain's host.
- **Host reaction**:
  - `auto=1` (Link editor's new **AUTO-CLOSE HOST** checkbox, persisted): close immediately, **no confirmation**.
  - `auto=0`: ask — console `Y/N [y/N, 30 s]` when a console exists; desktop dialog (`AlertWindow::showAsync`, "Close host"/"Keep running") when hidden (Link spawns hosts with `CREATE_NO_WINDOW`). Timeout = stay open (safe default).
  - `closehost.txt` next to the host exe: polled every 500 ms → unconditional close + file deleted (no-console escape hatch / automation hook).
- **Per-chain isolation** ("each chain should have its own host"): `Start host` now generates a fresh ring prefix (`heddle.<8 hex>`) + picks a free OSC port (9001+ scan) per launch, passed as `--ring`/`--osc-port`; Link records `{Port, Prefix, Auto}` in `HKCU\Software\Heddle\HostLink` (registry handoff, cleared by `Stop host`); Rack reads it on editor-close/release/dtor. Host ignores byes whose prefix ≠ its own `--ring` prefix (wrong-chain guard — also makes stale handoffs safe).

## Key implementation facts
- **`oscEncode` iterates `msg.typeTags`** — `OscMsg::make(addr)` + manual `strs/ints.push_back` sends an argument-LESS message unless `m.typeTags = {'s','s','i'}` is set. Caught by live decode-fail (`DBG-DECODE-FAIL`); both senders fixed.
- **Probe instances must not bye**: DAW scans / loader type-probe create instances that are never `prepareToPlay`'d; their teardown fired a false ask (seen live in T6 first run). Gate: `prepared_` flag set in `prepareToPlay`, checked in release/dtor byes.
- **Host binary needs `#include <windows.h>` BEFORE the JUCE headers** (JUCE's guarded LEAN include would shadow it; console APIs undeclared otherwise) + `NOMINMAX` guard.
- Link editor grew an `AUTO-CLOSE HOST` button row (window 620×470 → 620×510); byes fire from Link editor dtor, Link releaseResources, Link processor dtor, Rack editor dtor, Rack releaseResources, Rack processor dtor — host debounces bursts ("repeat while the prompt is pending").
- JUCE plain desktop editors do NOT self-delete on WM_CLOSE (harness note: graceful loader quit is the reliable editor-teardown trigger in tests).

## Verification (2026-12-09, this host)
- T1 banner `ready, v0.1.16 bld=0.1.16f` ✓; T2 console ask + `[y/N, 30 s]` + timeout-branch "staying open" ✓; T3 `closehost.txt` → close + delete + exit 0 ✓; T4 `auto=1` → immediate close, no ask ✓; T5 wrong prefix → "ignored", host alive ✓.
- T6 real Rack: loader graceful quit (`LOADER_EXIT_CLEAN`) → prepared instance bye via registry handoff → host asked ✓; dtor/editor byes debounced ✓; probe instance silent (gate) ✓.
- T8 hidden host (`DETACHED_PROCESS`, NULL std handles): vst-down auto=0 → **desktop dialog appeared** (EnumWindows-verified), survived 30 s, `closehost.txt` closed it (exit 0, dialog gone) ✓.
- Untested here (field): Link-side byes inside a live DAW; dialog button clicks (dialog presence/timeout verified, click handler = same callback shape as console yes-path); AUTO-CLOSE button UI rendering.

## Files
`host/src/host_main.cpp` (dispatch + onVstDown/consoleAskClose/guiAskClose/startCloseMarkerWatch + kBuildTag + docs header), `host/heddle_bridge/bridge.cpp` (settings keys, per-chain identity, checkbox, byes, handoff write/clear), `host/proxy_plugin/plugin.cpp` (sendHostBye + prepared_ gate + 3 bye hooks + `0.1.16f`), `scripts/dev/vstdown_send.py`, `scripts/dev/winclose.py`. Test kit: `D:/Hermes/MV/scratch/host-test/` (chain-test.json, run_matrix.sh, test_dialog.py, TESTPLAN.md).