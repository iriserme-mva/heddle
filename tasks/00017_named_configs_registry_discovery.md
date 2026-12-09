# 00017 — Named rack configs + registry host discovery in Control (0.1.19)

Spec (user, 2026-12-09, verbatim):
- "Let's add names to rack configs, so that from reg and query name the controll can discover and append all not yet listed targets"

## Design
- Name lives in the chain config (`ChainConfig.name`, optional JSON key; dump
  omits when empty; merge keeps base unless override non-empty).
- Rack editor CHAIN NAME field -> settings `chainName` -> config JSON (manual
  + persisted chainJson) -> host publishes `<port>,<pid>,<name>` in
  `HKCU\Software\Heddle\Hosts\<prefix>` (third field optional; readers parse
  the first two comma-separated fields, so 0.1.18 entries stay compatible).
- Control enumerates the table, filters by pid liveness, appends every
  not-yet-listed host as `127.0.0.1:<port>` (dedup by ip+port). Name = row
  label. Trigger: "+ ADD FROM REGISTRY" button + auto-discover on editor open.
  Rows append only; APPLY commits (existing pattern).

## Implementation (commit 1538925)
- core: chain.hpp `name` field; config.cpp parse/dump/merge; test_config.cpp
  round-trip + omitted-when-empty checks.
- host_main.cpp: `writeHostRegistry(..., name)` (UTF-8->wide via
  MultiByteToWideChar); setupOsc passes `cfg_.name`.
- rack_plugin.cpp: settings chainName (load/store); buildConfigJson name param;
  generateConfig/persistSlots pass it; parseConfigText name out-param; restore
  + loadConfigFromFile apply it; editor field (fork-safe TextEditor styling,
  onFocusLost commit + persistSlots); launchNewHost re-stamps stale chainJson
  via config round-trip; registryHostEntry third field + comma-bounded pid;
  logs carry the name.
- control_plugin.cpp: RegHost/enumerateLiveHosts/regPidAlive; targetNames_
  vector (pushed by BOTH row-creation paths; defensive resizes in discover +
  removeTargetRow); discoverFromRegistry; regBtn_; auto-discover at ctor end;
  name-aware relabeling in removeTargetRow.
- Version 0.1.19: root CMake, both plugin CMakeLists, kBuildTag,
  kBuildRevision, MSI Version + InstalledVersion.

## Verification
- Live: loader1 rack auto-start -> registry `60365,14472,TestChain` +
  handshake log `name=TestChain`; loader2 Control editor -> `createEditor
  returned` + `reg-discover: 2 live, 2 appended [TestChain, TestChain]`;
  graceful teardown closed both hosts and cleaned the table.
- Gates: ctest 100%, dark 0, preserve 30/30, PE stamps 0.1.19.
- Mid-test bug + fix: targetNames_ push missing from addTargetRow (anchor twin
  trap) -> OOB index killed the editor ctor silently; see STATUS entry.
- Open: name-based query/filter of discovery (names label rows; filter key
  reserved); restart re-attach with names still pending the user's Ableton
  field test (0.1.18 ask stands).

## Ship
MSI 27,115,520 B; 7z 20,266,053 B sha `d8c0bdf63377…`; email probe->IMAP->Sent
verified (send_0119_ship.py).
