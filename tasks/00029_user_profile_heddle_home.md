# 00029 — One home for everything: %USERPROFILE%\Heddle (paths refactor)

Status: **PLANNED — layout proposed by user 2026-12-12, refinements agreed
in thread; build after/with 00028 (independent: 00028's sidecar derives its
path from argv, so it follows the move for free).**

## Current scatter (user's inventory, verified)
| what | where today |
|---|---|
| chain configs (host params, rack-written) | `~/Documents/Heddle/chain-<prefix>.json` |
| rack settings (key=value!) | `~/HeddleBridge/settings.json` |
| control settings (JSON) + slot files | `~/HeddleControl/settings.json`, `slot-<N>.json` |
| control log + crash dumps | `~/HeddleProxy/debug.log` default; user env-forced to `C:\HeddleTest\logs\000_debug.log` |
| rack log | `~/HeddleBridge/debug.log` |
| host log | `%HEDDLE_LOGDIR%\host-<pid>.log` (user env: `C:\HeddleTest\logs`) |
| loader/dump dirs | per-app + env-forced (`C:\HeddleTest\logs`) |
| loader VST3 copies | `D:\Program Files\samples\Heddle\loader\vst3` (INSTALL tree — stays) |

## Target layout (user's proposal + refinements)
```
%USERPROFILE%\Heddle\            (override: HEDDLE_HOME env)
  logs\        control.log  rack.log  host-<pid>.log
  dumps\       crash-<pid>-<ts>.dmp   (all components write here)
  configs\
    settings_rack.json           (was ~/HeddleBridge/settings.json)
    settings_control.json        (was ~/HeddleControl/settings.json)
    settings_control_slot-<N>.json  (was ~/HeddleControl/slot-<N>.json)
    host\        chain-<prefix>.json (+ .values.json sidecar from 00028)
```
Refinements agreed in thread:
1. **Per-component log names** — control and rack both wrote `debug.log`
   (the collision the user patched with HEDDLE_LOGNAME=000_debug.log);
   control.log/rack.log/host-<pid>.log removes the need.
2. **Env overrides stay**: `HEDDLE_HOME` (root), existing `HEDDLE_LOGDIR`/
   `HEDDLE_LOGNAME`/dump-dir vars still win over the defaults (test
   isolation for the silent harness + migration kill-switch).
3. **Gentle migration**: read new-path-first, fall back to the OLD path,
   and on first successful read copy forward to the new path + log it.
   Writes always go to the new path. Non-destructive; worst case both
   exist and new wins.
4. **Loader VST3 copies stay in the install tree** (program data ≠ user
   data; MSI components unchanged).
5. **One shared helper**: new `core/include/heddle/paths.hpp` (+ .cpp) —
   `root()`, `logsDir()`, `dumpsDir()`, `configsDir()`, `rackSettings()`,
   `controlSettings(slot)`, `chainConfigsDir()`, `ensureDir()`; every
   component resolves through it (single source, testable).

## Notes / decisions
- Rack settings FORMAT stays key=value in 00029 (moving the file ≠ changing
  the parser; a format unification to JSON is a separate, riskier step —
  backlog idea, not now).
- Registry Remembered (InstallDir/Vst3Dir) untouched — install tree.
- `~/Documents/Heddle` chain files: rack WRITES them (it knows the path);
  after the refactor the rack writes into `configs\host\`. Old files stay
  put (harmless); new chains land in the new dir. Optional one-time sweep
  of old chain files: NOT included (hosts may reference them by argv).
- User env vars on his box (HEDDLE_LOGDIR/HEDDLE_LOGNAME) keep working;
  once he removes them, logs/dumps follow the new home automatically.

## Tasks
- [ ] T1 core: paths.hpp/.cpp (root resolution + env overrides + ensureDir)
      + unit tests (env override, default, subdir creation).
- [ ] T2 host: log file + dump dir via paths helper (HEDDLE_LOGDIR etc.
      still override).
- [ ] T3 control: settings + slot files + log + dumps via helper, with
      read-fallback migration from ~/HeddleControl (copy-forward, logged).
- [ ] T4 rack: settings + log + dumps via helper + migration from
      ~/HeddleBridge; chain-config write dir -> configs\host\.
- [ ] T5 loader: dump dir via helper (its VST3 tree untouched).
- [ ] T6 docs: PACKAGING/STATUS env+path table; task/STATUS updates;
      version bump; ship + email; silent-test matrix re-run (preserve
      30/30 + the new paths under test isolation).

## Acceptance
- Fresh machine (no old dirs): everything appears under %USERPROFILE%\Heddle.
- Upgraded machine with old dirs: first run copies forward, logs the
  migration, old files untouched, behavior identical.
- Env overrides still redirect everything (test harness depends on it).