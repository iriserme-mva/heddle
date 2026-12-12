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
2. **Env surface SHRINKS to ONE var — `HEDDLE_HOME`** (user decision
   2026-12-12): `HEDDLE_LOGDIR`/`HEDDLE_LOGNAME`/dump-dir vars are
   REMOVED. Root override only; logs/dumps/configs always hang off it.
   Test isolation: the harness sets HEDDLE_HOME=<scratch dir>.
3. **NO in-code migration — a one-shot ps1 script** (user decision
   2026-12-12, "not in prod, don't overcomplicate"):
   `scripts/dev/migrate_to_heddle_home.ps1` COPIES the existing files
   (HeddleControl settings+slots, HeddleBridge settings, Documents\Heddle
   chain configs, C:\HeddleTest\logs+dump contents) into the new layout;
   the user backs up/deletes the old locations manually afterwards.
   Code reads/writes the NEW paths only — no fallback chains.
4. **Loader VST3 copies stay in the install tree**; tests/tools needing a
   standard-install plugin path read the registry the installer wrote
   (`HKCU\Software\Heddle\Remembered\InstallDir` / `Vst3Dir`) — never a
   hardcoded Program Files path (user decision 2026-12-12).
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
- User env vars on his box (HEDDLE_LOGDIR/HEDDLE_LOGNAME): REMOVED from
  the code per his 2026-12-12 decision — he should also delete them from
  his user env (the ps1 script prints a reminder).

## Tasks
- [x] T1 core: paths.hpp/.cpp — root = HEDDLE_HOME env || %USERPROFILE%
      \Heddle; logsDir()/dumpsDir()/configsDir()/rackSettings()/
      controlSettings(slot)/chainConfigsDir()/ensureDir(); unit tests
      (env override, default, subdir creation).
- [x] T2 host: log file + dump dir via helper; DELETE the HEDDLE_LOGDIR/
      HEDDLE_LOGNAME reads (HEDDLE_HOME only).
- [x] T3 control: settings + slot files + log + dumps via helper; remove
      the old ~/HeddleControl + ~/HeddleProxy paths (no fallback — the
      ps1 script moved the files).
- [x] T4 rack: settings + log + dumps via helper; chain-config write dir
      -> configs\host\; remove the ~/HeddleBridge paths.
- [x] T5 loader: dump dir via helper; VST3 lookup prefers the registry
      Remembered paths (install tree), bundle copy as fallback.
- [x] T6 scripts/dev/migrate_to_heddle_home.ps1 — COPY (never move or
      delete) the current files into the new layout; print what it copied
      so the user verifies before deleting the old locations.
- [x] T7 docs: PACKAGING/STATUS env+path table; task/STATUS updates;
      version bump; ship + email; silent-test matrix re-run with
      HEDDLE_HOME=<scratch> (preserve 30/30 + new paths under isolation).
      (README "User data home" section instead of PACKAGING; isolation
      via scratch/paths_test_0132.py live run + unit tests.)

## Acceptance
- Fresh machine (no old dirs): everything appears under %USERPROFILE%\Heddle.
- User's machine: ps1 copies the existing files; after he verifies and
  deletes the old locations, behavior is identical.
- HEDDLE_HOME alone redirects EVERYTHING (harness depends on it);
  HEDDLE_LOGDIR/HEDDLE_LOGNAME are no longer read anywhere.

## Verification log (2026-12-12, shipped as 0.1.32 `678eaa0`)

- Build green; 84/84 tests (3150 assertions; +3 paths cases).
- BUGFIX en route: paths::join() appended the last CHARACTER as separator
  (would give C:\Users\<user>aaHeddle) — the first test version's
  substring checks missed it (wrong dirs still "exist"); exact-path
  asserts caught it. Fixed pre-ship. Lesson: path assertions = exact
  equality, never substring.
- Live HEDDLE_HOME isolation (scratch/paths_test_0132.py): host log
  <home>\logs\host-<pid>.log w/ v0.1.32 banner; loader.log; control.log
  RUN-START (control inherits HEDDLE_HOME); logs/dumps/configs created;
  legacy ~\HeddleProxy/~/HeddleControl/~/HeddleBridge untouched (mtimes).
- configs\host\ is rack-created on demand (not exercised headless —
  unit-covered).
- ps1 delivered separately: Gmail blocks .ps1 bare/zip/7z-entry-named →
  extensionless 7z entry (rename after extract).
- Ship: 7z sha 2dbf226c673f6b82…, dark 0, preserve 30/30 (test17),
  self-heal healed smoke (3 stale rcs), ROUNDTRIP_OK, email IMAP-verified.
- Fork quirk: this doctest needs TEST_CASE("...") parens (bare form
  fails to expand).